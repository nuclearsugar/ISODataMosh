#!/usr/bin/env python3
"""Metal experiments. Only the generator needs SPIR-V tools. Preserve the base registry."""
import argparse, hashlib, json, re, sys, tempfile
from pathlib import Path
import generate_shaders as gen
import generate_epzs4 as search
sys.path.insert(0,str(gen.ROOT/'scripts'))
import windows_candidates as kernels

here=Path(__file__).resolve().parent
out=here/'MetalVariants.hpp'
manifest=here/'MetalVariants.json'
def sha(s): return hashlib.sha256(s.encode()).hexdigest()
def define(s,flags): return s.replace('\n','\n'+flags,1)

def input_tile():
    s=kernels.shader('mpeg2/rgba_to_yuv.comp')
    return s[:s.index('void main()')]+"""void main(){
    ivec2 p=2*ivec2(gl_GlobalInvocationID.xy);
    if(any(greaterThanEqual(p,coded_shape)))return;
    // Four samples for the interior. At padded edges replicate Y and A
    // independently but accumulate UV from the last complete visible pair.
    ivec2 cp=min(p,visible_shape-ivec2(2));
    ivec3 sum=ivec3(0);
    for(int j=0;j<4;++j){
        ivec2 d=ivec2(j&1,j>>1);
        ivec4 t=source_pixel(cp+d);
        sum+=t.rgb;
        ivec2 q=p+d;
        if(any(greaterThanEqual(q,coded_shape)))continue;
        ivec4 rgba=all(equal(p,cp))?t:source_pixel(q);
        int i=q.y*coded_shape.x+q.x;
        yuv[i]=clamp(16+((11966*rgba.r+40254*rgba.g+4064*rgba.b+32768)>>16),0,255);
#ifndef ISO_OPAQUE_PRODUCTION
        alpha[i]=rgba.a;
#endif
    }
"""+s[s.index('    int size='):]

def stale_simd():
    s=kernels.stale()
    s=define(s,'#extension GL_KHR_shader_subgroup_basic : require\n#extension GL_KHR_shader_subgroup_arithmetic : require\n')
    s=s.replace('differences[64]','differences[2]')
    return s[:s.index('    differences[lane]=change;')]+"""    uvec3 part=uvec3(subgroupAdd(change.x),subgroupAdd(change.y),subgroupAdd(change.z));
    if(gl_SubgroupInvocationID==0u)differences[gl_SubgroupID]=part;
    barrier();
    if(lane==0)differences[0]+=differences[1];
"""+s[s.index('    if(lane==0) {'):]

def counted(simd):
    s=search.source('live_epzs_lean_32',simd)
    def add(marker,instruction):
        nonlocal s
        s=kernels.sub(s,marker,instruction+'\n    '+marker)
    add('keys[index]=key;', 'atomicAdd(state[parallel_base()+2],1);')
    add('int dir=next_dir;', 'if(lane==0u)atomicAdd(state[parallel_base()+3],1);')
    add('skipped=1;return;', 'if(lane==0u)atomicAdd(state[parallel_base()+4],1);')
    add('ivec4 costs=reduce_batch(partial);','if(lane==0u)atomicAdd(state[parallel_base()+5],4);')
    add('if(keys[index]==key)return false;','if(lane==0u && keys[index]==key)atomicAdd(state[parallel_base()+7],1);')
    add('if(selected_intra){rec[mb*416+6]=1;', 'if(selected_intra)atomicAdd(state[parallel_base()+8],1);')
    return s

def streamed(edit,lean):
    # Use the canonical arithmetic, including narrowing, before parity. Only
    # coefficient 63 needs correction. Earlier writes never alias qcoeff.
    s=kernels.shader('mpeg2/'+('edit' if edit else 'encoder')+'_dequant.comp')
    gain=kernels.span(s,'    float residual=', '    for(int k=0;k<64;k++)') if edit else ''
    s=s[:s.index('        values[k]=')]
    s=kernels.sub(s,'    int values[64];',gain)
    s+='''        parity ^= v;
        if(k==63'''+('' if edit else ' && meta.x==0')+''')v^=parity&1;
        dequant[base+k]='''+('modify?iso_coefficient(v,k,residual):v' if edit else 'v')+''';
    }
}
'''
    return define(s,'#define ISO_LEAN_PRODUCTION 1\n') if lean else s

def simd_inverse(src):
    s=define(src,'#extension GL_KHR_shader_subgroup_arithmetic : require\n')
    s=kernels.sub(s,'shared int parityParts[ISO_LANES];','')
    # The same block and coded flag govern all 32 threads. Fold before
    # entering the final-lane branch, never from divergent control flow.
    s=s[:s.index('    parityParts[lane]=bits;')]+'''    int mismatch=1^subgroupXor(bits&1);
'''+s[s.index('    if(lane==ISO_LANES-1'):]
    return kernels.sub(s,kernels.span(s,'        int mismatch=1;', '        localValues[63'),'')

def trial_search(simd,interior,diamond):
    s=search.source('live_epzs_lean_32',simd)
    if interior:
        s=kernels.sub(s,'int full_sad(ivec2 mv) {','''ivec4 direct_column(ivec2 p) {
    int i=p.y*coded_width+p.x, w=coded_width;
    return ivec4(reference_pixels[i],reference_pixels[i+w],reference_pixels[i+2*w],reference_pixels[i+3*w]);
}
int full_sad(ivec2 mv) {
    ivec2 first=origin+mv;
    if(all(greaterThanEqual(first,ivec2(0))) &&
       all(lessThanEqual(first,ivec2(coded_width,coded_height)-ivec2(16)))) {
        ivec2 q=first_pixel+mv;
        ivec4 diff=abs(pixels0-direct_column(q))+abs(pixels1-direct_column(q+ivec2(0,4)));
        return reduce_sad(sum4(diff));
    }''')
    if diamond:
        s=kernels.sub(s,'        int directions=min(4,coded_width);','''        // The four axial slots are center +/-1 and +/-8 modulo 64.
        // Batch only fresh, legal, non-aliasing trials on the first sweep.
        // A hit, border, skipped direction or repair uses the original loop.
        bool fresh=schedule_phase==2 && dir==-1 &&
            all(greaterThan(center,lower)) && all(lessThan(center,upper));
        for(int j=0;j<4 && fresh;++j){
            ivec2 mv=center+offsets[j];
            fresh=!unsafe_coordinate(mv) && keys[cache_index(mv)]!=cache_key(mv);
        }
        if(fresh){
            ivec4 partial=ivec4(0);
            for(int j=0;j<4;++j){
                ivec2 p=first_pixel+center+offsets[j];
                partial[j]=sum4(abs(pixels0-column4(p))+abs(pixels1-column4(p+ivec2(0,4))));
            }
            ivec4 raw=reduce_batch(partial);
            barrier();
            for(int j=0;j<4;++j){
                ivec2 mv=center+offsets[j];
                observe_coordinate(mv);
                if(lane==0u)write_cache(cache_index(mv),cache_key(mv),raw[j],mv);
                ivec2 delta=mv*2-predictor;
                int cost=raw[j]+(mv_penalty(delta.x)+mv_penalty(delta.y))*penalty_factor;
                if(cost<score){best=mv;score=cost;next_dir=j;}
            }
            barrier();
            if(next_dir==-1)return;
            continue;
        }
        int directions=min(4,coded_width);''')
    return s

def quant4_32():
    # Inter inverse quantization is fused with the forward quantizer. Only
    # change lane ownership and the last-nonzero reduction, not codec math.
    s=kernels.shader('mpeg4/live_quantize.comp')
    s=kernels.sub(s,'local_size_x=64','local_size_x=32')
    s=kernels.sub(s,'shared int last[64];','shared int last[32];')
    s=kernels.sub(s,',i=int(gl_LocalInvocationID.x);',',lane=int(gl_LocalInvocationID.x);')
    begin=s.index('    int c=fdct[')
    end=s.index('    barrier();',begin)
    body=kernels.sub(s[begin:end],'last[i]=quantized!=0?scanpos[i]:-1;', 'int pos=quantized!=0?scanpos[i]:-1;')
    body=kernels.sub(body,'last[i]=0;', 'pos=0;')
    return s[:begin]+'''    int best=-1;
    for(int i=lane;i<64;i+=32) {
'''+''.join('    '+line+'\n' for line in body.splitlines())+'''        best=max(best,pos);
    }
    last[lane]=best;
    barrier();
    // Disjoint columns. Each owner replaces only its own entry.
    if(lane<4){
        int part=last[lane];
        for(int j=4;j<32;j+=4)part=max(part,last[lane+j]);
        last[lane]=part;
    }
    barrier();
    if(lane==0){
        rec[base+18+b]=max(max(last[0],last[1]),max(last[2],last[3]));
        if(b==0)rec[base+15]=intra?0:1;
    }
}
'''

def idct4_32():
    # Intra dequant and edits remain at the same boundary in BOTH IDCT
    # executions. Preserve the original integer helpers and float rounding.
    s=kernels.shader('mpeg4/live_idct.comp')
    s=kernels.sub(s,'local_size_x=8, local_size_y=8','local_size_x=32')
    body=kernels.span(s,'    int c=rec[base+32','    v[i]=c;')
    return s[:s.index('    int x=int(gl_LocalInvocationID.x)')]+'''    int lane=int(gl_LocalInvocationID.x);
    for(int i=lane;i<64;i+=32){
'''+''.join('    '+line+'\n' for line in body.splitlines())+'''        v[i]=c;
    }
    barrier();
    if(lane<8){
        int r[8],o[8];
        for(int j=0;j<8;j++)r[j]=v[lane*8+j];
        transform(r,o,true);
        for(int j=0;j<8;j++)v[lane*8+j]=o[j];
    }
    barrier();
    if(lane<8){
        int r[8],o[8];
        for(int j=0;j<8;j++)r[j]=v[j*8+lane];
        transform(r,o,false);
        // Each column owner can write the final output directly.
        for(int j=0;j<8;j++)resid[block*64+j*8+lane]=o[j];
    }
}
'''

def variants():
    for edit,lean in ((False,False),(True,False),(True,True)):
        base=('edit' if edit else 'encoder')
        suffix='_lean' if lean else ''
        yield base+'stream'+suffix,streamed(edit,lean)
        flags='#define ISO_LANES 32\n'+('#define ISO_LEAN_PRODUCTION 1\n' if lean else '')
        yield base+'simd'+suffix,simd_inverse(define(re.sub(r'#ifdef ISO_FUSE\n.*?#endif','',kernels.inverse(edit),flags=re.S),flags))
    for kind in ('interior','diamond','combined'):
        for simd in (False,True):
            yield 'search_'+kind+('_simd' if simd else '_shared'),trial_search(simd,kind!='diamond',kind!='interior')
    for width in (32,64):
        for edit in (False,True):
            for lean in ([False,True] if edit else [False]):
                flags='#define ISO_LANES %d\n'%width+('#define ISO_LEAN_PRODUCTION 1\n' if lean else '')
                yield ('edit' if edit else 'encoder')+str(width)+('_lean' if lean else ''),define(re.sub(r'#ifdef ISO_FUSE\n.*?#endif','',kernels.inverse(edit),flags=re.S),flags)
    yield 'tile2',kernels.reconstruct(False)
    yield 'tile4',kernels.reconstruct(True)
    yield 'reuse',re.sub(r'#ifdef ISO_COUNT\n.*?#endif','',kernels.reuse(),flags=re.S)
    yield 'reuse_count',define(kernels.reuse(),'#define ISO_COUNT 1\n')
    yield 'input2',input_tile()
    yield 'input2_opaque',define(input_tile(),'#define ISO_OPAQUE_PRODUCTION 1\n')
    yield 'stale_cache',kernels.stale()
    yield 'stale_simd',stale_simd()
    for simd in (False,True):
        yield 'search_count_'+('simd' if simd else 'shared'),counted(simd)
    for step in ['reduce','pixels','half']:
        src=kernels.search()['batched' if step=='half' else 'isolated']
        flags='#define ISO_EPZS_LANES 32\n#define ISO_LEAN_PRODUCTION 1\n#define ISO_EPZS_PORTABLE 1\n#define ISO_AXIS 0\n'
        if step=='pixels':flags+='#define ISO_PIXELS 1\n'
        yield 'search_'+step,define(src,flags)

    yield 'mp4_quant32',quant4_32()
    yield 'mp4_idct32',idct4_32()

    # Keep the same resource names as the two separate dispatches so Metal
    # state traces include both the intermediate coefficients and IDCT output.
    for edit,lean in ((False,False),(True,False),(True,True)):
        flags='#define ISO_LANES 32\n#define ISO_FUSE 1\n'
        if lean:flags+='#define ISO_LEAN_PRODUCTION 1\n'
        key=('edit' if edit else 'encoder')+'_fused32'+('_lean' if lean else '')
        src=kernels.sub(kernels.inverse(edit),'buffer Spatial {','buffer Residuals {')
        yield key,define(src,flags)
    yield 'residual_skip',kernels.sub(kernels.residual(),'buffer Variance {','buffer MotionStatistics {')

def emit(rows):
    lines=['// Generated by generate_variants.py. LGPL-2.1-or-later.\n#pragma once',
           '#include "MetalShaderRegistry.hpp"','#include <cstring>','#include <stdexcept>',
           'namespace iso::metal::variants {']
    for r in rows:
        k=r['name']
        for t in ['source','msl']:
            assert ')ISOVAR"' not in r[t]
            lines.append('inline constexpr char '+t+k+'[]=R"ISOVAR('+r[t]+')ISOVAR";')
        lines.append('inline constexpr Uniform u'+k+'[]={')
        for u in r['uniforms']:
            lines.append('{"%s",%d,%d,%d,%d,ScalarKind::%s},'%(u['name'],u['offset'],u['components'],u['arrayCount'],u['arrayStride'],u['kind']))
        lines.append('};\ninline constexpr Resource r'+k+'[]={')
        for v in r['resources']:
            lines.append('{"%s",ResourceKind::%s,%d,%d,%d,%d},'%(v['name'],v['kind'],v['binding'],v['metalIndex'],v['samplerIndex'],v['minimumBytes']))
        lines.append('};')
    lines.append('inline constexpr Shader all[]={')
    for r in rows:
        k=r['name']
        lines.append('{"%s",0x%016xULL,source%s,msl%s,u%s,%d,r%s,%d,%d,{%d,%d,%d}},'%(k,r['sourceHash'],k,k,k,len(r['uniforms']),k,len(r['resources']),r['uniformBytes'],*r['localSize']))
    return '\n'.join(lines)+"""
};
inline const Shader& get(const char* key){
    for(const auto& row:all)if(!std::strcmp(row.name,key))return row;
    throw std::runtime_error("Unknown Metal variant");
}
inline bool simd(const Shader& s){return std::strstr(s.name,"simd")!=nullptr && (std::strncmp(s.name,"search_",7)==0 || std::strncmp(s.name,"editsimd",8)==0 || std::strncmp(s.name,"encodersimd",11)==0 || s.msl==mslstale_simd);}
inline const Shader* lookup(const char* data,std::size_t size){
    auto hash=sourceHash(data,size);
    for(const auto& row:all)if(row.sourceHash==hash && std::strlen(row.glsl)==size && !std::memcmp(row.glsl,data,size))return &row;
    return nullptr;
}
}
"""

def main():
    a=argparse.ArgumentParser(description=__doc__)
    a.add_argument('--check',action='store_true')
    a.add_argument('--glslang',default='glslangValidator')
    a.add_argument('--spirv-cross',default='spirv-cross')
    a.add_argument('--spirv-val',default='spirv-val')
    args=a.parse_args()
    rows=[]
    base={r['name']:r for r in json.loads(gen.MANIFEST.read_text())['shaders']}
    if args.check:
        saved=json.loads(manifest.read_text())
        msl=dict(re.findall(r'char msl(\w+)\[\]=R"ISOVAR\(([\s\S]*?)\)ISOVAR";',out.read_text()))
    with tempfile.TemporaryDirectory() as folder:
        for i,(name,src) in enumerate(variants()):
            if args.check:
                row=dict(saved['rows'][i],source=src,msl=msl[name])
                assert row['name']==name and sha(src)==row['sourceSha256'] and sha(msl[name])==row['mslSha256']
            else:row=gen.translate((name,src),Path(folder),args)
            gen.validate_msl_bindings(row['msl'],row)
            gen.validate_msl_helper_names(row['msl'],row)
            assert row['uniforms'] and row['resources'] and row['sourceHash']==gen.fnv1a(src)
            if '_fused32' in name:
                ref=next(r for r in rows if r['name']==name.replace('_fused32','32'))
                for field in ('uniforms','uniformBytes','localSize'):
                    assert row[field]==ref[field],(name,field)
                by_binding=lambda r:{v['binding']:v for v in r['resources']}
                actual=by_binding(row)
                assert actual.pop(7)['name']=='Residuals' and actual==by_binding(ref),name
                assert row['msl'].count('threadgroup_barrier(')==5,name
            if name=='residual_skip':
                ref=base['mpeg2/residual.comp']
                for field in ('uniforms','uniformBytes','localSize'):
                    assert row[field]==ref[field],(name,field)
                actual={v['binding']:v for v in row['resources']}
                assert actual.pop(5)['name']=='Blocks' and actual.pop(6)['name']=='MotionStatistics'
                assert actual=={v['binding']:v for v in ref['resources']},name
                assert row['msl'].count('threadgroup_barrier(')==3,name
            if name in ('mp4_quant32','mp4_idct32'):
                reference=base['mpeg4/live_'+('quantize' if name=='mp4_quant32' else 'idct')+'.comp']
                assert row['localSize']==[32,1,1]
                for field in ('resources','uniforms','uniformBytes'):
                    assert row[field]==reference[field],(name,field,row[field],reference[field])
                assert row['msl'].count('threadgroup_barrier(')==2
            if name.startswith('search_'):
                ref=base['mpeg4/live_epzs_lean_32.comp']
                for f in ['localSize','uniforms','uniformBytes','resources']:
                    key=lambda v: sorted(v,key=lambda x:x['binding']) if f=='resources' else v
                    assert key(row[f])==key(ref[f]),(name,f)
                if 'count' in name:search.validate(row['msl'],ref,name.endswith('simd'))
            if name.startswith(('editsimd','encodersimd')):
                assert 'simd_xor(' in row['msl'] and 'threadgroup_barrier' not in row['msl']
            if name=='stale_simd': 
                assert row['msl'].count('simd_sum(')==3 and row['msl'].count('threadgroup_barrier(')==2
            rows.append(row)
            print('checked',name,row['localSize'],flush=True)
    text=emit(rows)
    report=dict(inputs={p.name:sha(p.read_text()) for p in [Path(__file__),Path(gen.__file__),Path(kernels.__file__),Path(search.__file__),gen.MANIFEST]},
                header=sha(text),rows=[{k:v for k,v in r.items() if k not in ('source','msl')} for r in rows])
    if args.check:
        if saved!=report or text!=out.read_text():raise SystemExit('Stale Metal experiments')
    else:
        out.write_text(text)
        manifest.write_text(json.dumps(report,indent=2)+'\n')
if __name__=='__main__':main()
