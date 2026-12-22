#!/usr/bin/env python3
"""Narrow Metal-only precision repair for Speed Fold and Coherent Motion.

CPU Vec components are float32, but their normalization, scalar responses and
local sums are evaluated in binary64. The generic Metal lowering loses those
boundaries. A two-float expansion keeps about 48 significant bits locally and
rounds only at the existing Vec storage boundaries. It does not replace the
CPU or OpenGL implementations, change global rounding, or alter scheduling.

This is an explicitly scoped precision profile, not a binary64 emulator. Inputs
arrive through the existing float32 Metal uniform ABI. The focused regression
compares integer exports to the original shader and CPU arithmetic.
"""
from __future__ import annotations
import re

PAIR_HELPERS = r'''
// Only native Speed Fold / Coherent Motion use these private expansions.
vec2 iso_qp_value(float a){return vec2(a,0.0);}
vec2 iso_qp_sum(float a,float b){
    precise float s=a+b;
    precise float v=s-a;
    precise float e=(a-(s-v))+(b-v);
    return vec2(s,e);
}
vec2 iso_qp_add(vec2 a,vec2 b){
    vec2 s=iso_qp_sum(a.x,b.x);
    precise float e=(a.y+b.y)+s.y;
    return iso_qp_sum(s.x,e);
}
vec2 iso_qp_sub(vec2 a,vec2 b){return iso_qp_add(a,-b);}
vec2 iso_qp_mul(vec2 a,vec2 b){
    precise float p=a.x*b.x;
    // Dekker's split reconstructs the product residual with ordinary FP32
    // operations. Do not rely on driver-specific contraction of GLSL fma.
    // These two Mods keep operands far inside the finite split domain.
    precise float ax=4097.0*a.x,bx=4097.0*b.x;
    precise float ah=ax-(ax-a.x),bh=bx-(bx-b.x);
    precise float al=a.x-ah,bl=b.x-bh;
    precise float e=ah*bh-p;
    e=e+ah*bl;
    e=e+al*bh;
    e=e+al*bl;
    precise float cross=a.x*b.y+a.y*b.x;
    e=e+cross;
    e=e+a.y*b.y;
    return iso_qp_sum(p,e);
}
vec2 iso_qp_div(vec2 a,vec2 b){
    precise float q=a.x/b.x;
    vec2 r=iso_qp_sub(a,iso_qp_mul(b,iso_qp_value(q)));
    precise float tail=(r.x+r.y)/b.x;
    vec2 result=iso_qp_sum(q,tail);
    r=iso_qp_sub(a,iso_qp_mul(b,result));
    precise float correction=(r.x+r.y)/b.x;
    return iso_qp_add(result,iso_qp_value(correction));
}
float iso_qp_float(vec2 a){precise float result=a.x+a.y;return result;}
bool iso_qp_less(vec2 a,vec2 b){return a.x<b.x||(a.x==b.x&&a.y<b.y);}
vec2 iso_qp_sqrt(vec2 a){
    if(a.x<=0.0)return vec2(0.0);
    precise float root=sqrt(a.x);
    vec2 r=iso_qp_sub(a,iso_qp_mul(iso_qp_value(root),iso_qp_value(root)));
    vec2 result=iso_qp_add(iso_qp_value(root),iso_qp_div(r,iso_qp_value(2.0*root)));
    r=iso_qp_sub(a,iso_qp_mul(result,result));
    return iso_qp_add(result,iso_qp_div(r,iso_qp_mul(iso_qp_value(2.0),result)));
}
vec2 iso_qp_length(vec2 a){
    return iso_qp_sqrt(iso_qp_add(iso_qp_mul(iso_qp_value(a.x),iso_qp_value(a.x)),iso_qp_mul(iso_qp_value(a.y),iso_qp_value(a.y))));
}
vec2 iso_qp_scale(vec2 a,vec2 b){
    return vec2(iso_qp_float(iso_qp_mul(iso_qp_value(a.x),b)),iso_qp_float(iso_qp_mul(iso_qp_value(a.y),b)));
}
vec2 iso_qp_unit(vec2 a){
    vec2 length=iso_qp_length(a);
    if(!iso_qp_less(iso_qp_value(1e-8),length))return vec2(0.0);
    return iso_qp_scale(a,iso_qp_div(iso_qp_value(1.0),length));
}
vec2 iso_qp_floor(vec2 a){
    // Above 2^23 the high float is already integral. Retain the low part's
    // integer contribution for large fields entering from a legacy Mod bay.
    if(abs(a.x)>=8388608.0)return iso_qp_add(iso_qp_value(a.x),iso_qp_value(floor(a.y)));
    float whole=floor(a.x);
    if(a.x==whole&&a.y<0.0)whole-=1.0;
    return iso_qp_value(whole);
}
vec2 iso_qp_abs(vec2 a){return iso_qp_less(a,vec2(0.0))?-a:a;}
vec2 iso_qp_percent(float value){
    // Splits of the existing binary64 literals, generated with round-to-nearest.
    return iso_qp_mul(iso_qp_value(value),vec2(0.00999999977648258209228515625,2.23517412911711277390149277e-10));
}
vec2 iso_qp_speed_fold(vec2 a,float period,float depth,float phase){
    vec2 q=iso_qp_add(iso_qp_div(iso_qp_length(a),iso_qp_value(period)),iso_qp_percent(phase));
    q=iso_qp_sub(q,iso_qp_floor(q));
    vec2 triangle=iso_qp_sub(iso_qp_value(1.0),iso_qp_abs(iso_qp_sub(iso_qp_mul(iso_qp_value(2.0),q),iso_qp_value(1.0))));
    vec2 target=iso_qp_mul(iso_qp_value(depth),triangle);
    // Preserve the CPU normalization cache's float32 boundary before scaling.
    return iso_qp_scale(iso_qp_unit(a),target);
}
vec2 iso_qp_coherent(vec2 a,vec2 mean,float threshold,bool invert){
    vec2 center=iso_qp_percent(threshold);
    vec2 tenth=vec2(0.100000001490116119384765625,-1.49011611383365050387217465e-9);
    vec2 low=iso_qp_sub(center,tenth),high=iso_qp_add(center,tenth);
    vec2 t=iso_qp_div(iso_qp_sub(iso_qp_length(mean),low),iso_qp_sub(high,low));
    if(iso_qp_less(t,vec2(0.0)))t=vec2(0.0);
    if(iso_qp_less(iso_qp_value(1.0),t))t=iso_qp_value(1.0);
    vec2 gate=iso_qp_mul(iso_qp_mul(t,t),iso_qp_sub(iso_qp_value(3.0),iso_qp_mul(iso_qp_value(2.0),t)));
    if(invert)gate=iso_qp_sub(iso_qp_value(1.0),gate);
    return iso_qp_scale(a,gate);
}
'''

FOLD_BODY = 'case 13:{double q=fractd(lengthv(a)/controls[0]+percent(controls[2])),target=controls[1]*(1.0LF-abs(2.0LF*q-1.0LF));edited=mulv(unitv(a),target);break;}'
FOLD_FIXED = 'case 13:{edited=iso_qp_speed_fold(a,float(controls[0]),float(controls[1]),float(controls[2]));break;}'
COHERENT_BODY = 'case 54:{int radius=int(controls[0]),x0=max(0,x-radius),y0=max(0,y-radius),x1=min(shape.x,x+radius+1),y1=min(shape.y,y+radius+1);vec2 mean=integralMean(x0,y0,x1,y1);double gate=smoothd(percent(controls[1])-.1LF,percent(controls[1])+.1LF,lengthv(mean));if(controls[2]==1.0LF)gate=1.0LF-gate;edited=mulv(a,gate);break;}'
COHERENT_FIXED = 'case 54:{int radius=int(controls[0]),x0=max(0,x-radius),y0=max(0,y-radius),x1=min(shape.x,x+radius+1),y1=min(shape.y,y+radius+1);vec2 mean=integralMean(x0,y0,x1,y1);edited=iso_qp_coherent(a,mean,float(controls[1]),controls[2]==1.0LF);break;}'
CACHE_BODY = 'if(i<n)state[4*n+i]=unitv(readIndex(i));'
CACHE_FIXED = 'if(i<n)state[4*n+i]=iso_qp_unit(readIndex(i));'
MEAN_BODY = '''precise dvec2 sum=dvec2(0);int count=shape.x*shape.y;
        for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x)sum+=dvec2(state[4*count+y*shape.x+x]);
        return vec2(sum/n);'''
MEAN_FIXED = '''vec2 sx=vec2(0.0),sy=vec2(0.0);int count=shape.x*shape.y;
        for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x){
            vec2 heading=state[4*count+y*shape.x+x];
            sx=iso_qp_add(sx,iso_qp_value(heading.x));
            sy=iso_qp_add(sy,iso_qp_value(heading.y));
        }
        return vec2(iso_qp_float(iso_qp_div(sx,iso_qp_value(float(n)))),iso_qp_float(iso_qp_div(sy,iso_qp_value(float(n)))));'''


# These native helpers define the storage/scalar contract implemented above.
# Fail closed if a later CPU/OpenGL revision changes that contract.
CONTRACT_HELPERS = (
    'vec2 mulv(vec2 a,double b){precise dvec2 r=dvec2(a)*b;precise vec2 result=vec2(r);return result;}',
    'double lengthv(vec2 a){precise double q=double(a.x)*double(a.x)+double(a.y)*double(a.y);return sqrt(q);}',
    'vec2 unitv(vec2 a){double len=lengthv(a);return len>1e-8LF?mulv(a,double(1)/len):vec2(0);}',
    'double percent(double x){return x*.01LF;}',
    'double fractd(double x){return x-floor(x);}',
    'double smoothd(double a,double b,double x){if(b<=a)return x>=b?double(1):double(0);double t=clamp((x-a)/(b-a),double(0),double(1));return t*t*(double(3)-double(2)*t);}',
)


def _replace(source: str, before: str, after: str, name: str) -> str:
    if source.count(before) != 1:
        raise ValueError('Metal quantization lowering no longer recognizes '+name)
    return source.replace(before,after,1)


def lower_mod_quantization(source: str) -> str:
    """Called before blanket precision lowering, after uniform preparation."""
    match=re.search(r'^#define ISO_NATIVE_ID (\d+)\s*$',source,re.M)
    if not match or int(match[1]) not in (13,54):
        return source
    for helper in CONTRACT_HELPERS:
        if source.count(helper)!=1:
            raise ValueError('Metal quantization native helper contract changed: '+helper.split('(')[0])
    if 'iso_qp_speed_fold' in source:

        raise ValueError('Metal quantization lowering applied twice')
    if int(match[1])==13:
        source=_replace(source,FOLD_BODY,FOLD_FIXED,'Speed Fold response')
    else:
        source=_replace(source,COHERENT_BODY,COHERENT_FIXED,'Coherent Motion response')
        source=_replace(source,CACHE_BODY,CACHE_FIXED,'Coherent Motion normalization cache')
        source=_replace(source,MEAN_BODY,MEAN_FIXED,'Coherent Motion cached local mean')
    version=re.search(r'^#version[^\n]*\n',source,re.M)
    if not version:
        raise ValueError('Missing GLSL version for Metal quantization lowering')
    return source[:version.end()]+PAIR_HELPERS+source[version.end():]
