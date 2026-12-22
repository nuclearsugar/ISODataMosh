#!/usr/bin/env python3
"""Assemble Windows kernels from the pinned arithmetic and independent mappings.
Fail on a changed splice point. Leave canonical/Metal registries untouched.
"""
from pathlib import Path
import argparse
ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'src/gpu/windows/KernelCandidates.hpp'
def shader(name):
    return (ROOT/'shaders'/name).read_text()
def sub(s,a,b):
    if s.count(a)!=1: raise ValueError(a)
    return s.replace(a,b)
def span(s,a,b):
    i=s.index(a)
    return s[i:s.index(b,i)]

def inverse(edit):
    s=shader('mpeg2/'+('edit' if edit else 'encoder')+'_dequant.comp')
    # Directly reuse edits, reset ownership, matrix selection and int16 narrowing.
    pre=s[:s.index('void main()')].replace('local_size_x=64','local_size_x=ISO_LANES')
    setup=span(s,'    int code=' if edit else '    int scale=', '    int parity=')
    arithmetic=span(s,'        int q=qcoeff','        values[k]=')
    gain=span(s,'    float residual=', '    for(int k=0;k<64;k++)') if edit else ''
    native=shader('common/idct_simd.comp')
    transform=span(native,'shared int values','void main()')
    passes=native[native.index('    barrier();'):]
    return pre+'''
shared int parityParts[ISO_LANES];
#ifdef ISO_FUSE
// The shared tile becomes the IDCT input only after the correction and gains.
// Slot 7 is free here, after the forward quantizer and before reconstruction.
layout(std430,binding=7) writeonly buffer Spatial { int residuals[]; };
'''+transform+'''#endif
void main() {
    int block=int(gl_WorkGroupID.y*gl_NumWorkGroups.x+gl_WorkGroupID.x);
    if(block>=block_count)return;
    int lane=int(gl_LocalInvocationIndex),base=block*64;
    ivec4 meta=block_meta[block];
    if(meta.y==0){
        for(int k=lane;k<64;k+=ISO_LANES){
            dequant[base+k]=0;
#ifdef ISO_FUSE
            residuals[base+k]=0;
#endif
'''+('''#ifndef ISO_LEAN_PRODUCTION
            edited[base+k]=qcoeff[base+k];
#endif
''' if edit else '')+'''        }
        return;
    }
'''+setup+'''
    int localValues[64/ISO_LANES];
    int bits=0;
    for(int k=lane;k<64;k+=ISO_LANES){
'''+arithmetic+'''        localValues[k/ISO_LANES]=v;
        bits^=v;
    }
    parityParts[lane]=bits;
    barrier();
    if(lane<8){
        int folded=parityParts[lane];
        for(int j=lane+8;j<ISO_LANES;j+=8)folded^=parityParts[j];
        parityParts[lane]=folded;
    }
    barrier();
    if(lane==ISO_LANES-1'''+('' if edit else ' && meta.x==0')+'''){
        int mismatch=1;
        for(int j=0;j<8;++j)mismatch^=parityParts[j];
        localValues[63/ISO_LANES]^=mismatch&1;
    }
'''+gain+'''    for(int k=lane;k<64;k+=ISO_LANES){
        int finalValue=localValues[k/ISO_LANES];
'''+('''        if(modify)finalValue=iso_coefficient(finalValue,k,residual);
''' if edit else '')+'''        dequant[base+k]=finalValue;
#ifdef ISO_FUSE
        values[k]=narrow16(finalValue);
#endif
    }
#ifdef ISO_FUSE
    int x=lane%8,y=lane/8,i=lane;
'''+passes.rsplit('}',1)[0].replace('    residuals[block*64+i]=values[i];','    for(;i<64;i+=ISO_LANES)residuals[block*64+i]=values[i];').replace('if(x==0)', 'if(lane<8)').replace('r[j]=values[y*8+j]','r[j]=values[lane*8+j]').replace('values[y*8+j]=o[j]','values[lane*8+j]=o[j]')+'''#endif
}
'''

def residual():
    s=shader('mpeg2/residual.comp')
    s=sub(s,'void main()', '''layout(std430,binding=5) readonly buffer Blocks { ivec4 block_meta[]; };
layout(std430,binding=6) readonly buffer Variance { int fullpel_variance[]; };
shared int terms[64];
shared int suppress;
void main()''')
    return sub(s,'    residual[index]=value;', '''    // One uniform 64-sample block. Only reduce when skip is possible.
    ivec4 meta=block_meta[block_index];
    if(meta.x==0 && fullpel_variance[mb]<2*meta.z*meta.z){
        int lane=int(gl_LocalInvocationIndex);
        terms[lane]=abs(value);
        barrier();
        if(lane<8)for(int j=8;j<64;j+=8)terms[lane]+=terms[lane+j];
        barrier();
        if(lane==0){
            int sad=0;
            for(int j=0;j<8;j++)sad+=terms[j];
            suppress=sad<20*meta.z?1:0;
        }
        barrier();
        if(suppress!=0)value=0;
    }
    residual[index]=value;''')

def reconstruct(m4):
    s=shader('mpeg4/reconstruct.comp' if m4 else 'mpeg2/reconstruct.comp')
    s=s.replace('local_size_x=256','local_size_x=64')
    # Map to one 8x8 block. One motion descriptor per group. Preserve all four
    # MPEG-4 luma vectors for chroma. Original edge sampling handles the border.
    if m4:
        a=s.index('void main()')
        b=s.index('    int r=resid',a)
        s=s[:a]+'''shared ivec2 tileMotion[4];
shared ivec3 flags;
void main() {
    int group=int(gl_WorkGroupID.y*gl_NumWorkGroups.x+gl_WorkGroupID.x);
    int yn=coded_width*coded_height,cn=yn/4;
    if(group>=yn/256*6)return;
    int mb=group/6,b=group%6,base=mb*416;
    int lane=int(gl_LocalInvocationIndex);
    int plane=b<4?0:b-3;
    ivec2 mbpos=ivec2(mb%mb_width,mb/mb_width);
    ivec2 inblock=ivec2(lane%8,lane/8);
    ivec2 inmb=inblock+(b<4?ivec2(b%2,b/2)*8:ivec2(0));
    ivec2 pos=mbpos*(b<4?16:8)+inmb;
    int index=(plane==0?0:yn+(plane-1)*cn)+pos.y*(plane==0?coded_width:coded_width/2)+pos.x;
    if(lane==0)flags=ivec3(rec[base+6],rec[base+8],rec[base+9]);
    if(lane<4)tileMotion[lane]=getmv(mb,lane);
    barrier();
'''+s[b:].replace('rec[base+6]','flags.x').replace('rec[base+8]','flags.y').replace('rec[base+9]','flags.z')
        for j in ['0','1','2','3','b']:s=s.replace('getmv(mb,'+j+')','tileMotion['+j+']')
        s=sub(s,'    return reference_pixels[base+clamp','    if(x>=0 && y>=0 && x<w && y<h)return reference_pixels[base+y*w+x];\n    return reference_pixels[base+clamp')
    else:
        s=s[:s.index('void main()')]+'''shared ivec4 tileMeta,tileVector;
void main(){
    int block_index=int(gl_WorkGroupID.y*gl_NumWorkGroups.x+gl_WorkGroupID.x);
    if(block_index>=pixel_count/64)return;
    int lane=int(gl_LocalInvocationIndex),mb=block_index/6,block=block_index%6;
    int ysize=frame_shape.x*frame_shape.y;
    int plane=block<4?0:block-3;
    int offset=plane==0?0:(plane==1?ysize:ysize+ysize/4);
    int stride=plane==0?frame_shape.x:frame_shape.x/2;
    int scale=plane==0?16:8;
    int x=(mb%mb_width)*scale+(plane==0?(block%2)*8:0)+lane%8;
    int y=(mb/mb_width)*scale+(plane==0?(block/2)*8:0)+lane/8;
    int i=offset+y*stride+x;
    if(lane==0){tileMeta=mb_meta[mb];tileVector=vectors[mb];}
    barrier();
'''+s[s.index('    int r=residual'):].replace('=mb_meta[mb]','=tileMeta').replace('=vectors[mb]','=tileVector')
        s=sub(s,'    return sample_ref(direction,offset+clamp','    if(x>=0 && y>=0 && x<stride && y<height)return sample_ref(direction,offset+y*stride+x);\n    return sample_ref(direction,offset+clamp')
    return s

def stale():
    s=shader('common/stale_refresh.glsl.inc').split('R"GLSL(')[1].split(')GLSL"')[0]
    s=sub(s,'    uvec3 change=', '    int samplesNow[6];\n    uvec3 change=')
    s=sub(s,'        if(resetBaseline==0 && visible)', '        samplesNow[item/64]=stalePicture[index];\n        if(resetBaseline==0 && visible)')
    s=s.replace('abs(stalePicture[index]-previous)','abs(samplesNow[item/64]-previous)').replace('float(stalePicture[index])','float(samplesNow[item/64])').replace('double(stalePicture[index])','double(samplesNow[item/64])')
    old=span(s,'    for(int step=32;', '    if(lane==0)')
    return sub(s,old,'''#ifdef ISO_SHORT
    if(lane<8)for(int j=8;j<64;j+=8)differences[lane]+=differences[lane+j];
    barrier();
    if(lane==0)for(int j=1;j<8;++j)differences[0]+=differences[j];
#else
'''+old+'''#endif
''')
def ordered():
    s=shader('windows/refresh_analysis_parallel.glsl.inc').split('R"GLSL(')[1].split(')GLSL"')[0]
    return sub(s,'    if(!baseline)for(int i=0;i<count;++i)difference+=changes[i];','''    if(!baseline){
        int i=0;
        for(;i+3<count;i+=4){
            dvec4 nextFour=dvec4(changes[i],changes[i+1],changes[i+2],changes[i+3]);
            difference+=nextFour.x; difference+=nextFour.y;
            difference+=nextFour.z; difference+=nextFour.w;
        }
        for(;i<count;++i)difference+=changes[i];
    }''')

def reuse():
    s=shader('mpeg4/live_idct.comp')
    return sub(sub(s,'uniform int apply_mods;', '''uniform int apply_mods;
uniform int reuse_clean;
#ifdef ISO_COUNT
layout(std430,binding=7) buffer Diagnostics { int counters[]; };
uniform int count_base;
#endif'''),'    int c=rec[base+32+b*64+i];','''    if(apply_mods!=0 && reuse_clean!=0 && ac_gain==1.0 &&
       iso_residual_total==1.0 && iso_luma_gain==1.0 && iso_color_gain==1.0 &&
       (rec[base+6]!=0 || iso_refresh==0 || float(source_numbers.w)==1.0)){
#ifdef ISO_COUNT
        if(i==0)atomicAdd(counters[count_base+6],1);
#endif
        return;
    }
    int c=rec[base+32+b*64+i];''')
def search():
    # Keep 1.54.27 decision logic to isolate each optimization. Only the
    # cumulative half candidate adopts .28's 4-way score and comparison order.
    base=shader('mpeg4/live_epzs.comp')
    fast=shader('mpeg4/optimized/live_epzs.comp')
    shared=span(fast,'int reduce_sad(', 'ivec4 reduce_batch(')
    shared=shared.replace('reduce_sad','sum_lanes').replace('sad_parts','reduction')
    extensions=span(fast,'// Use arithmetic','layout(local_size_x')
    base=sub(base,'layout(local_size_x',extensions+'layout(local_size_x')
    base=sub(base,span(base,'int sum_lanes(', 'int sad('),shared)
    base=sub(base,'int sad(ivec2 mv)',"""#ifdef ISO_PIXELS
int currentBlock[256/ISO_EPZS_LANES];
#endif
int sad(ivec2 mv)""")
    base=sub(base,'        result+=abs(current_pixels[p.y*coded_width+p.x]-predict(p,mv));',"""#ifdef ISO_PIXELS
        result+=abs(currentBlock[i/ISO_EPZS_LANES]-predict(p,mv));
#else
        result+=abs(current_pixels[p.y*coded_width+p.x]-predict(p,mv));
#endif""")
    base=sub(base,'    epzs(x,y,full,full_score,skipped);',"""#ifdef ISO_PIXELS
    for(int i=int(lane);i<256;i+=ISO_EPZS_LANES){
        ivec2 p=origin+ivec2(i&15,i>>4);
        currentBlock[i/ISO_EPZS_LANES]=current_pixels[p.y*coded_width+p.x];
    }
#endif
    epzs(x,y,full,full_score,skipped);""")
    base=sub(base,'        int v=current_pixels[p.y*coded_width+p.x];',"""#ifdef ISO_PIXELS
        int v=currentBlock[i/ISO_EPZS_LANES];
#else
        int v=current_pixels[p.y*coded_width+p.x];
#endif""")
    fast=sub(fast,'bool batch=schedule_phase==2','bool batch=ISO_AXIS!=0 && schedule_phase==2')
    fast=sub(fast,'    keys[index]=key;',"""#ifdef ISO_COUNT
    atomicAdd(state[parallel_base()+2],1);
#endif
    keys[index]=key;""")
    fast=sub(fast,'        int dir=next_dir;',"""#ifdef ISO_COUNT
        if(lane==0u)atomicAdd(state[parallel_base()+3],1);
#endif
        int dir=next_dir;""")
    fast=sub(fast,'        skipped=1;return;',"""#ifdef ISO_COUNT
        if(lane==0u)atomicAdd(state[parallel_base()+4],1);
#endif
        skipped=1;return;""")
    fast=sub(fast,'    ivec4 costs=reduce_batch(partial);',"""#ifdef ISO_COUNT
    if(lane==0u)atomicAdd(state[parallel_base()+5],4);
#endif
    ivec4 costs=reduce_batch(partial);""")
    def strict(src):
        return src.replace('if(gl_NumSubgroups==1u)', 'if(gl_NumSubgroups==1u && gl_SubgroupSize==32u && ISO_EPZS_LANES==32)').replace('#if defined(GL_KHR_shader_subgroup_arithmetic) && defined(GL_KHR_shader_subgroup_basic) && !defined(ISO_EPZS_PORTABLE)', '#ifndef ISO_EPZS_PORTABLE')
    return dict(isolated=strict(base),batched=strict(fast))

def render():
    result='// Generated by scripts/windows_candidates.py. See original LGPL notices.\n#pragma once\nnamespace iso::kernels {\n'
    for key,src in dict(**search(),enc=inverse(False),dec=inverse(True),residualSkip=residual(),tile4=reconstruct(True),tile2=reconstruct(False),reuse=reuse(),stale=stale(),ordered=ordered()).items():
        result+='inline constexpr const char* '+key+'=R"ISO_WIN('+src+')ISO_WIN";\n'
    return result+'}\n'
if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('--check',action='store_true')
    if p.parse_args().check:
        if OUT.read_bytes()!=render().encode():raise SystemExit('Stale Windows shaders')
    else:OUT.write_bytes(render().encode())
