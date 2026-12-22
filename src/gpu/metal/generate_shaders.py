#!/usr/bin/env python3
"""Generate the audited, offline-translated Metal compute registry.

Requires glslangValidator, spirv-cross and spirv-val. No translator is shipped or
executed in Resolume. Windows continues compiling the original GLSL. Metal uses
a documented float32 profile for floating-point control math; codec integer math
and SSBO layouts stay unchanged. --check verifies the generated snapshot without
requiring shader tools; --output-dir retains translated GLSL/SPIR-V/MSL evidence.
"""
from __future__ import annotations
import argparse
import concurrent.futures
from collections import Counter
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import subprocess
import struct
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[3]
HERE = Path(__file__).resolve().parent
OUTPUT = HERE / 'EmbeddedMetalShaders.cpp'
MANIFEST = HERE / 'MetalShaderManifest.json'
UNIFORM_BINDING = 30
BUFFER_SIZES_BINDING = 25
STORAGE_BUFFER_BINDING_COUNT = 16
TEXTURE_UNIT_COUNT = 16
STORAGE_IMAGE_TEXTURE_BASE = TEXTURE_UNIT_COUNT
# Private ABI span, not a claim about the maximum textures on every Metal GPU.
METAL_TEXTURE_BINDING_COUNT = 2 * TEXTURE_UNIT_COUNT
HELPER_FUNCTION_PREFIX = 'iso_metal_fn_'
NUMERIC_LOWERING_MODULES = ('lower_legacy_numeric', 'lower_angle_decisions', 'lower_mod_quantization')


def lowering_modules() -> list:
    """Load sibling rules even when a test imports this generator by file path."""
    result=[]
    for name in NUMERIC_LOWERING_MODULES:
        spec=importlib.util.spec_from_file_location('iso_metal_'+name,HERE/(name+'.py'))
        module=importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        result.append(module)
    return result


def lowering_source_hashes() -> dict:
    for module in lowering_modules():
        validate=getattr(module,'validate_external_contracts',None)
        if validate is not None:
            validate()
    return {name+'.py':hashlib.sha256((HERE/(name+'.py')).read_bytes()).hexdigest()
            for name in NUMERIC_LOWERING_MODULES}


def parallel_refresh_module():
    spec=importlib.util.spec_from_file_location('iso_metal_parallel_refresh',HERE/'parallel_refresh.py')
    module=importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def parallel_refresh(reference: dict) -> dict:
    rules=parallel_refresh_module()
    msl=rules.transform(reference['name'],reference['source'],reference['msl'])
    data={key:reference[key] for key in ('uniforms','uniformBytes','resources','localSize','helperFunctions')}
    validate_msl_bindings(msl,data)
    validate_msl_helper_names(msl,data)
    data.update(name=rules.CANDIDATE_NAME,reference=rules.REFERENCE_NAME,msl=msl,
                sourceSha256=reference['sourceSha256'],referenceMslSha256=reference['mslSha256'],
                mslSha256=hashlib.sha256(msl.encode()).hexdigest(),
                transformSha256=hashlib.sha256((HERE/'parallel_refresh.py').read_bytes()).hexdigest(),
                declaredThreadgroupBytes=rules.SCRATCH_BYTES,defaultEnabled=True)
    return data


def spirv_instructions(spirv: bytes) -> tuple[list[int],list[list[int]]]:
    """Decode a validated little-endian SPIR-V module without changing IDs."""
    if len(spirv)<20 or len(spirv)%4:
        raise ValueError('malformed SPIR-V byte length')
    words=list(struct.unpack('<'+'I'*(len(spirv)//4),spirv))
    if words[0]!=0x07230203:
        raise ValueError('unexpected SPIR-V magic/endian')
    result=[];offset=5
    while offset<len(words):
        size=words[offset]>>16
        if not size or offset+size>len(words):raise ValueError('malformed SPIR-V instruction')
        result.append(words[offset:offset+size]);offset+=size
    return words[:5],result


def spirv_string(words: list[int]) -> str:
    data=struct.pack('<'+'I'*len(words),*words)
    if b'\0' not in data:raise ValueError('unterminated SPIR-V string')
    return data.split(b'\0',1)[0].decode('utf-8')


def isolate_helper_function_names(spirv: bytes) -> tuple[bytes,list[dict]]:
    """Give every non-entrypoint function a unique Metal-only name.

    OpName is debug metadata: function IDs, calls, instructions, bindings,
    entrypoints, resource names and member names are deliberately untouched.
    Prefixing every helper avoids depending on a finite list of current/future
    Metal builtins such as the reserved int16 extended-vector type.
    """
    header,instructions=spirv_instructions(spirv)
    functions=set();entries=set();names={};occupied=set()
    for instruction in instructions:
        opcode=instruction[0]&0xffff;args=instruction[1:]
        if opcode==54:  # OpFunction: result type, result ID, control, type
            if len(args)!=4 or args[1] in functions:raise ValueError('invalid SPIR-V function')
            functions.add(args[1])
        elif opcode==15:  # OpEntryPoint: execution model, function ID, name, interfaces
            if len(args)<3:raise ValueError('invalid SPIR-V entrypoint')
            entries.add(args[1])
        elif opcode==5:  # OpName
            name=spirv_string(args[1:])
            if args[0] in names:raise ValueError('duplicate SPIR-V OpName')
            names[args[0]]=name;occupied.update((name,name.split('(',1)[0]))
        elif opcode==6:  # OpMemberName
            occupied.add(spirv_string(args[2:]))
    if not entries or not entries<=functions:raise ValueError('missing SPIR-V entrypoint function')
    helpers=functions-entries
    if not helpers<=names.keys():raise ValueError('unnamed SPIR-V helper function')
    mapping={};records=[]
    for identifier in sorted(helpers):
        original=names[identifier]
        base=re.sub(r'[^A-Za-z0-9_]','_',original.split('(',1)[0]) or 'helper'
        renamed=HELPER_FUNCTION_PREFIX+str(identifier)+'_'+base
        while renamed in occupied:renamed+='_iso'
        occupied.add(renamed);mapping[identifier]=renamed
        records.append({'id':identifier,'originalName':original,'metalName':renamed})
    output=header[:]
    for instruction in instructions:
        if instruction[0]&0xffff==5 and instruction[1] in mapping:
            data=mapping[instruction[1]].encode('utf-8')+b'\0'
            data+=bytes((-len(data))%4)
            encoded=list(struct.unpack('<'+'I'*(len(data)//4),data))
            output.extend([((2+len(encoded))<<16)|5,instruction[1],*encoded])
        else:output.extend(instruction)
    return struct.pack('<'+'I'*len(output),*output),records


def msl_function_definitions(msl: str) -> list[str]:
    """Read global free-function definitions in SPIRV-Cross's emitted MSL.

    Struct methods/constructors and ordinary calls are excluded by brace depth
    and the required body after a balanced argument list. Native MSL parsing
    remains the Apple compiler's separate qualification responsibility.
    """
    source=strip_comments(msl);depth=[];current=0
    for char in source:
        depth.append(current)
        if char=='{':current+=1
        elif char=='}':current-=1
        if current<0:raise ValueError('unbalanced MSL braces')
    if current:raise ValueError('unbalanced MSL braces')
    functions=[]
    pattern=r'(?m)^[ \t]*(?:[A-Za-z_]\w*(?:<[^;\n{}]*>)?[\s*&]+)+([A-Za-z_]\w*)[ \t]*\('
    for match in re.finditer(pattern,source):
        if depth[match.start(1)]!=0:continue
        offset=match.end()-1;level=0
        while offset<len(source):
            if source[offset]=='(':level+=1
            elif source[offset]==')':
                level-=1
                if level==0:break
            offset+=1
        if level:raise ValueError('unbalanced MSL function parameters')
        rest=source[offset+1:].lstrip()
        if rest.startswith('{'):functions.append(match[1])
    return functions


def validate_msl_helper_names(msl: str,data: dict) -> None:
    expected={item['metalName'] for item in data['helperFunctions']}
    if len(expected)!=len(data['helperFunctions']):raise ValueError('duplicate renamed Metal helper')
    if any(not re.fullmatch(HELPER_FUNCTION_PREFIX+r'\d+_[A-Za-z0-9_]+',name) for name in expected):
        raise ValueError('invalid private Metal helper name')
    names=msl_function_definitions(msl)
    if names.count('main0')!=1:raise ValueError('expected one Metal main0 definition')
    # SPIRV-Cross may synthesize its own spv* implementation helpers. Source
    # helpers are always prefixed; never whitelist original user identifiers.
    unexpected={name for name in names if name!='main0' and name not in expected and not name.startswith('spv')}
    # SPIRV-Cross also emits this one unprefixed GLSL builtin implementation.
    # It is not an OpFunction from the source. Accept its exact known template,
    # not an arbitrary source helper named mod or a changed implementation.
    if 'mod' in unexpected and names.count('mod')==1 and re.search(
        r'template\s*<\s*typename\s+Tx\s*,\s*typename\s+Ty\s*>\s*'
        r'inline\s+Tx\s+mod\s*\(\s*Tx\s+x\s*,\s*Ty\s+y\s*\)\s*'
        r'\{\s*return\s+x\s*-\s*y\s*\*\s*floor\s*\(\s*x\s*/\s*y\s*\)\s*;\s*\}',
        strip_comments(msl)):
        unexpected.remove('mod')
    if unexpected:raise ValueError('unisolated Metal helper definitions: '+str(sorted(unexpected)))
    # Some functions may be dead and omitted by SPIRV-Cross. Every private name
    # that is emitted as a declaration or call must nevertheless be known.
    observed=set(re.findall(r'\b('+HELPER_FUNCTION_PREFIX+r'[A-Za-z0-9_]+)\s*\(',strip_comments(msl)))
    if not observed<=expected:raise ValueError('unknown private Metal helper name')
    if any(name.startswith(HELPER_FUNCTION_PREFIX) and names.count(name)!=1 for name in observed):
        raise ValueError('private Metal helper missing or duplicated definition')


def validate_texture_reflection(reflect: dict) -> None:
    """The private runtime exposes sixteen scalar bindings in each GL namespace."""
    for unsupported in ('separate_images', 'separate_samplers', 'subpass_inputs'):
        if reflect.get(unsupported):
            raise ValueError('unsupported Metal texture resource class '+unsupported)
    for key in ('textures', 'images'):
        used=set()
        for resource in reflect.get(key, []):
            binding=resource['binding']
            if resource.get('set', 0)!=0 or not 0<=binding<TEXTURE_UNIT_COUNT:
                raise ValueError('texture binding outside private ABI: '+str(resource))
            if resource.get('array'):
                raise ValueError('texture resource arrays are not supported: '+resource['name'])
            if binding in used:
                raise ValueError('duplicate logical '+key+' binding '+str(binding))
            used.add(binding)


def remap_texture_bindings(spirv: bytes, reflect: dict) -> bytes:
    """Remap storage-image decorations before MSL emission, preserving GL input.

    OpenGL sampler and image unit bindings are separate namespaces; Metal puts
    both in [[texture(n)]]. Keep sampled units 0..15 and map image units to
    16..31. Rewrite only Binding decorations on UniformConstant OpTypeImage
    variables whose Sampled operand is 2 (storage image). SPIR-V opcodes and
    decoration values are from the Khronos core instruction grammar.
    """
    validate_texture_reflection(reflect)
    if len(spirv)<20 or len(spirv)%4:
        raise ValueError('malformed SPIR-V byte length')
    words=list(struct.unpack('<'+'I'*(len(spirv)//4),spirv))
    if words[0]!=0x07230203:
        raise ValueError('unexpected SPIR-V magic/endian')
    types={};variables={};names={};bindings={}
    offset=5
    while offset<len(words):
        size=words[offset]>>16;opcode=words[offset]&0xffff
        if not size or offset+size>len(words):
            raise ValueError('malformed SPIR-V instruction')
        operands=words[offset+1:offset+size]
        if opcode==5:  # OpName
            names[operands[0]]=struct.pack('<'+'I'*(len(operands)-1),*operands[1:]).split(b'\0',1)[0].decode('utf-8')
        elif opcode in (25,27,32):  # OpTypeImage, OpTypeSampledImage, OpTypePointer
            types[operands[0]]=(opcode,operands[1:])
        elif opcode==59:  # OpVariable
            variables[operands[1]]=(operands[0],operands[2])
        elif opcode==71 and len(operands)>=3 and operands[1]==33:  # OpDecorate Binding
            if operands[0] in bindings:
                raise ValueError('duplicate SPIR-V Binding decoration')
            bindings[operands[0]]=(operands[2],offset+3)
        offset+=size
    observed=set()
    for variable,(pointer,storage) in variables.items():
        if storage!=0:continue  # UniformConstant
        pointer_opcode,pointer_args=types.get(pointer,(None,()))
        if pointer_opcode!=32 or pointer_args[0]!=0:
            raise ValueError('unexpected UniformConstant pointer type')
        opcode,args=types.get(pointer_args[1],(None,()))
        if opcode!=25 or len(args)<7 or args[5]!=2:continue
        name=names.get(variable)
        if variable not in bindings:
            raise ValueError('storage image has no Binding decoration: '+str(name))
        binding,position=bindings[variable]
        observed.add((name,binding))
        if not 0<=binding<TEXTURE_UNIT_COUNT:
            raise ValueError('storage image binding outside private ABI')
        words[position]=STORAGE_IMAGE_TEXTURE_BASE+binding
    expected={(image['name'],image['binding']) for image in reflect.get('images',[])}
    if observed!=expected:
        raise ValueError('storage-image SPIR-V/reflection mismatch: '+str(observed)+' vs '+str(expected))
    return struct.pack('<'+'I'*len(words),*words)


def msl_binding_attributes(msl: str) -> dict[str,list[int]]:
    """Read the single compute entrypoint and reject duplicate Metal slots."""
    entries=re.findall(r'\bkernel\s+void\s+main0\s*\(([\s\S]*?)\)\s*\{',strip_comments(msl))
    if len(entries)!=1:raise ValueError('expected exactly one Metal main0 entrypoint')
    attributes={kind:[] for kind in ('buffer','texture','sampler')}
    for kind,index in re.findall(r'\[\[\s*(buffer|texture|sampler)\s*\(\s*(\d+)\s*\)\s*\]\]',entries[0]):
        attributes[kind].append(int(index))
    for kind,indices in attributes.items():
        duplicates=sorted(i for i,n in Counter(indices).items() if n>1)
        if duplicates:raise ValueError('duplicate Metal '+kind+' slots: '+str(duplicates))
    return attributes


def validate_msl_bindings(msl: str, data: dict) -> None:
    """Compare multiplicities in emitted MSL against the complete runtime ABI."""
    actual=msl_binding_attributes(msl)
    expected={kind:[] for kind in actual}
    if data['uniformBytes']:expected['buffer'].append(UNIFORM_BINDING)
    for resource in data['resources']:
        kind=resource['kind'];binding=resource['binding'];index=resource['metalIndex']
        if kind=='StorageBuffer':
            if not 0<=binding<STORAGE_BUFFER_BINDING_COUNT or index!=binding:
                raise ValueError('invalid storage-buffer ABI: '+str(resource))
            expected['buffer'].append(index)
        elif kind=='BufferSizes':
            if binding!=BUFFER_SIZES_BINDING or index!=BUFFER_SIZES_BINDING:
                raise ValueError('invalid buffer-size ABI')
            expected['buffer'].append(index)
        elif kind in ('SampledTexture','StorageImage'):
            target=binding+(STORAGE_IMAGE_TEXTURE_BASE if kind=='StorageImage' else 0)
            if not 0<=binding<TEXTURE_UNIT_COUNT or index!=target or not 0<=index<METAL_TEXTURE_BINDING_COUNT:
                raise ValueError('invalid texture ABI: '+str(resource))
            expected['texture'].append(index)
            if kind=='SampledTexture':
                if resource['samplerIndex']!=binding:raise ValueError('invalid sampler ABI')
                expected['sampler'].append(resource['samplerIndex'])
        else:raise ValueError('unknown resource kind '+kind)
    for kind in actual:
        if Counter(actual[kind])!=Counter(expected[kind]):
            raise ValueError('Unexpected MSL '+kind+' bindings: '+str(actual[kind])+' vs '+str(expected[kind]))


def embedded_msl_sources(cpp: str) -> list[str]:
    records=re.findall(r'static const char msl_(\d+)\[\]=R"ISO_METAL_MSL\(([\s\S]*?)\)ISO_METAL_MSL";',cpp)
    if [int(index) for index,_ in records]!=list(range(len(records))):
        raise ValueError('nonsequential embedded Metal records')
    return [source for _,source in records]

# Bit-preserving widening/narrowing for the existing packed binary64 state.
# These helpers operate on float32 values, with no unsupported FP64 Metal ops.
BIT_HELPERS = r'''
uvec2 iso_metal_unpack_double(float value) {
    uint bits=floatBitsToUint(value), sign=bits&0x80000000u;
    uint exponent=(bits>>23)&255u, fraction=bits&0x7fffffu;
    if(exponent==255u)return uvec2(0u,sign|0x7ff00000u|(fraction!=0u?0x80000u:0u));
    if(exponent==0u && fraction==0u)return uvec2(0u,sign);
    int power=int(exponent)-127;
    if(exponent==0u){power=-126;while((fraction&0x800000u)==0u){fraction<<=1;--power;}fraction&=0x7fffffu;}
    return uvec2(fraction<<29,sign|(uint(power+1023)<<20)|(fraction>>3));
}
float iso_metal_pack_double(uvec2 value) {
    uint exponent=(value.y>>20)&2047u, fraction=value.y&0xfffffu;
    float sign=(value.y&0x80000000u)!=0u?-1.0:1.0;
    if(exponent==2047u)return uintBitsToFloat(((value.y&0x80000000u)|0x7f800000u)|((fraction|value.x)!=0u?0x400000u:0u));
    if(exponent==0u)return uintBitsToFloat(value.y&0x80000000u);
    precise float mantissa=1.0+float(fraction)*0.00000095367431640625;
    mantissa+=float(value.x)*0.0000000000000002220446049250313080847263336181640625;
    return sign*ldexp(mantissa,int(exponent)-1023);
}
'''


def strip_comments(text: str) -> str:
    return re.sub(r'//[^\n]*|/\*[\s\S]*?\*/', lambda m: ''.join('\n' if c=='\n' else ' ' for c in m[0]), text)


def raw_string(text: str, name: str = '') -> str:
    values = list(re.finditer(r'R"(\w*)\(([\s\S]*?)\)\1"', text))
    if len(values) != 1:
        raise ValueError(f'{name}: expected one raw string, found {len(values)}')
    return values[0][2]


def shader_sources() -> list[tuple[str,str]]:
    sources = []
    # Read embedded bytes, not merely .comp inputs: lookup must match actual GL
    # ShaderSource strings exactly. Embed check gates independently verify origin.
    text=(ROOT/'src/gpu/mpeg4/src/embedded_shaders.hpp').read_text()
    for m in re.finditer(r'std::strcmp\(name, "([^"]+)"\) == 0\)\s*return R"(\w*)\(([\s\S]*?)\)\2";', text):
        sources.append(('mpeg4/'+m[1], m[3]))
    text=(ROOT/'src/gpu/mpeg2/EmbeddedMpeg2Shaders.hpp').read_text()
    for m in re.finditer(r'\{"([^"]+)", R"(\w*)\(([\s\S]*?)\)\2"\}', text):
        sources.append(('mpeg2/'+m[1]+'.comp', m[3]))
        if m[1] in ('epzs_motion','epzs_motion_lean'):
            # Mirror iso::epzsShaderVariant exactly. The normal MPEG-2 kernel
            # retains its original 32-lane bytes; only the optional benchmark
            # specialization receives this define after the version directive.
            source=m[3]
            first_newline=source.find('\n')
            if not source.startswith('#version ') or first_newline<0:
                raise ValueError('MPEG-2 EPZS source must begin with #version')
            variant=source[:first_newline+1]+'#define EPZS_WORKGROUP_SIZE 64\n'+source[first_newline+1:]
            sources.append(('mpeg2/'+m[1]+'_64.comp',variant))
    for name in ('motion_core','motion_drift','motion_geometry','motion_handoff','refresh_analysis','refresh_mask','stale_refresh'):
        sources.append(('common/'+name,raw_string((ROOT/f'shaders/common/{name}.glsl.inc').read_text(),name)))
    text=(ROOT/'src/gpu/looper/EmbeddedGpuMotionLooper.hpp').read_text()
    for m in re.finditer(r'(?:constexpr\s+)?const char\*\s*(\w+)\s*=\s*R"(\w*)\(([\s\S]*?)\)\2"', text):
        sources.append(('looper/'+m[1],m[3]))
    text=(ROOT/'src/gpu/mods/GpuModRuntime.cpp').read_text()
    m=re.search(r'mixSource\s*=\s*(R"(\w*)\([\s\S]*?\)\2")',text)
    if not m: raise ValueError('missing Mod mix source')
    sources.append(('mods/mix',raw_string(m[1])))
    sources.append(('mods/gate',raw_string((ROOT/'shaders/mods/runtime_gate.glsl.inc').read_text())))
    sources.append(('mods/legacy',raw_string((ROOT/'src/gpu/mods/legacy/LegacyShader.inc').read_text())))
    original=raw_string((ROOT/'shaders/mods/native.glsl.inc').read_text())
    admitted_text=(ROOT/'src/gpu/mods/GpuNativeMods.cpp').read_text()
    ids={int(x) for x in re.search(r'admitted\{\{([\s\S]*?)\}\}', admitted_text)[1].replace('\n','').split(',') if x.strip()}
    manifest=json.loads((ROOT/'src/scripts/native_script_manifest.json').read_text())
    for item in manifest:
        if item['id'] not in ids:continue
        idea=item['idea']
        source=original.replace('uniform int idea,',f'const int idea={idea};\nuniform int ',1)
        at=re.search(r'^#version[^\n]*\n',source,re.M).end()
        source=source[:at]+f'#define ISO_NATIVE_ID {idea}\n'+source[at:]
        sources.append((f'mods/native_{idea:03}',source))
    if len([x for x in sources if x[0].startswith('looper/')])!=3:raise ValueError('missing looper kernels')
    if len([x for x in sources if x[0].startswith('mods/native_')])!=len(ids):raise ValueError('missing admitted native variant')
    # Shared kernels use identical source bytes; keep aliases in the manifest,
    # but embed only one record for each exact source.
    seen={}; unique=[]
    for name, source in sources:
        if source not in seen:seen[source]=name;unique.append((name,source))
    return unique


def uniform_block(source: str) -> str:
    clean=strip_comments(source)
    fields=[]; edits=[]
    for match in re.finditer(r'\buniform\s+([^;{}]+);',clean):
        declaration=match[1].strip()
        if re.match(r'(?:(?:readonly|writeonly|coherent|restrict|volatile)\s+)*(?:[iu]?sampler\w*|[iu]?image\w*)\s+',declaration):continue
        fields.append(declaration+';')
        edits.append((match.start(),match.end()))
    for a,b in reversed(edits):source=source[:a]+''.join('\n' if c=='\n' else ' ' for c in source[a:b])+source[b:]
    source=re.sub(r'^#version[^\n]*', '#version 450', source, count=1, flags=re.M)
    if fields:
        block='\nlayout(std140,binding=30) uniform IsoMetalUniforms {\n'+ '\n'.join(fields)+'\n};\n'
        at=re.search(r'^#version[^\n]*\n',source,re.M).end()
        source=source[:at]+block+source[at:]
    return source


def run(command: list[str]) -> str:
    result=subprocess.run(command, text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
    if result.returncode:raise RuntimeError('Command failed: '+' '.join(command)+'\n'+result.stdout)
    return result.stdout


def compile_glsl(source: str, folder: Path, label: str, args) -> tuple[Path,dict]:
    glsl=folder/(label+'.comp');spv=folder/(label+'.spv')
    glsl.write_text(source)
    run([args.glslang,'-V','--target-env','vulkan1.1','--auto-map-locations','-S','comp','-o',str(spv),str(glsl)])
    run([args.spirv_val,'--target-env','vulkan1.1',str(spv)])
    reflection=json.loads(run([args.spirv_cross,str(spv),'--reflect']))
    return spv,reflection


def index_members(source: str, names: list[str]) -> str:
    # Turn a float32-backed double[] into a padded vec2[] without losing its
    # original eight-byte array stride. Support nested index expressions.
    for name in names:
        pattern=re.compile(r'\b'+re.escape(name)+r'\s*\[')
        position=0
        while match:=pattern.search(source,position):
            start=match.end();depth=1;end=start
            while depth and end<len(source):
                if source[end]=='[':depth+=1
                elif source[end]==']':depth-=1
                end+=1
            if depth:raise ValueError('unbalanced array access '+name)
            # Declaration itself is already vec2 and should remain untouched.
            prefix=source[max(0,match.start()-30):match.start()]
            if re.search(r'\bvec2\s*$',prefix):position=end;continue
            source=source[:end]+'.x'+source[end:];position=end+2
    return source


def lower_precision(source: str, reflection: dict) -> str:
    # Correct discrete CPU-compatible decisions before the generic float32
    # profile. The guarded rules only affect generated Metal; lookup strings,
    # CPU code and the original OpenGL shaders retain their byte identities.
    for name,module in zip(NUMERIC_LOWERING_MODULES,lowering_modules()):
        source=getattr(module,name)(source)
    clean=strip_comments(source)
    by_name={v.get('name'):v for v in reflection.get('types',{}).values()}
    replacements=[]; padded_arrays=[]
    block_re=re.compile(r'(layout\s*\([^)]*\)\s*(?:(?:readonly|writeonly|coherent|restrict|volatile)\s+)*buffer\s+(\w+)\s*\{)([^}]*)(\}\s*\w*\s*;)')
    for match in block_re.finditer(clean):
        block=by_name.get(match[2])
        if block is None:raise ValueError('SSBO reflection missing '+match[2])
        offsets={m['name']:m for m in block['members']}
        members=[]
        for member in match[3].split(';'):
            member=member.strip()
            if not member:continue
            declaration=re.fullmatch(r'(\w+)\s+(.+)',member,flags=re.S)
            if not declaration:raise ValueError('unsupported SSBO declaration '+member)
            kind,variables=declaration.groups()
            for variable in variables.split(','):
                variable=variable.strip()
                name=re.match(r'(\w+)',variable)[1]
                info=offsets[name]
                newkind={'double':'float','dvec2':'vec2','dvec3':'vec3','dvec4':'vec4'}.get(kind,kind)
                if match[2]=='LooperState' and name=='clock' and kind=='dvec2':newkind='vec4'
                if kind=='double' and '[' in variable:
                    newkind='vec2';padded_arrays.append(name)
                members.append(f'layout(offset={info["offset"]}) {newkind} {variable};')
        replacements.append((match.start(3),match.end(3),'\n'+'\n'.join(members)+'\n'))
    for a,b,text in reversed(replacements):source=source[:a]+text+source[b:]
    source=index_members(source,padded_arrays)
    if 'buffer LooperState' in source:
        # The original dvec2 clock occupies sixteen bytes. Four float32 cells
        # occupy the same bytes: integer phase, fractional phase, TwoSum remainder,
        # reserved. Keeping the accumulated integer separate avoids hours-long
        # drift or stalls at low loop speeds, while preserving the original
        # wrapping threshold and behavior when the capture count changes.
        source=re.sub(r'\bclock\s*=\s*dvec2\(', 'clock=vec4(', source)
        source=re.sub(r'\bclock\.x\s*=\s*0\s*;', 'clock=vec4(0);', source)
        advance='clock.x+=loop_speed;'
        if advance in source:
            source=source.replace(advance, """
        precise float phaseSum=clock.y+loop_speed;
        precise float phaseBack=phaseSum-clock.y;
        precise float phaseError=(clock.y-(phaseSum-phaseBack))+(loop_speed-phaseBack);
        precise float phaseTail=clock.z+phaseError;
        precise float phaseCombined=phaseSum+phaseTail;
        precise float phaseRemainder=(phaseSum-phaseCombined)+phaseTail;
        float wholeStep=floor(phaseCombined);
        if(phaseCombined==wholeStep && phaseRemainder<0.0)wholeStep-=1.0;
        clock.x+=wholeStep;
        precise float phaseFraction=phaseCombined-wholeStep;
        precise float fractionBack=phaseFraction-phaseCombined;
        precise float fractionError=(phaseCombined-(phaseFraction-fractionBack))+(-wholeStep-fractionBack);
        precise float fractionTail=phaseRemainder+fractionError;
        clock.y=phaseFraction+fractionTail;
        clock.z=(phaseFraction-clock.y)+fractionTail;
""")
            source=source.replace('if(abs(clock.x)>1000000.0)clock.x=mod(clock.x,double(2*count));',
                'if(clock.x>1000000.0 || clock.x< -1000000.0 || (clock.x==1000000.0 && clock.y+clock.z>0.0))clock.x=mod(clock.x,double(2*count));')
    source=re.sub(r'\bdouble\b','float',source)
    source=re.sub(r'\bdvec([234])\b',r'vec\1',source)
    # Saturate oversized sentinel constants to finite float32 maximum. Preserve
    # signed arithmetic and integer literals exactly; only floating literals
    # with the explicit binary64 suffix are candidates.
    floating=re.compile(r'(?<![\w.])((?:\d+\.\d*|\.\d+|\d+)(?:[eE][+-]?\d+)?)[lL][fF]\b')
    def narrow(match):
        number=float(match[1])
        return '3.4028234663852886e38' if number>3.4028234663852886e38 else match[1]
    source=floating.sub(narrow,source)
    if 'packDouble2x32' in source or 'unpackDouble2x32' in source:
        source=source.replace('unpackDouble2x32','iso_metal_unpack_double').replace('packDouble2x32','iso_metal_pack_double')
        at=re.search(r'^#version[^\n]*\n',source,re.M).end()
        source=source[:at]+BIT_HELPERS+source[at:]
    # The original helper's overflow guards were binary64-domain limits.
    source=source.replace('if(x<-745.0)return 0.0;if(x>709.0)return 3.4028234663852886e38;',
                          'if(x<-103.0)return 0.0;if(x>88.0)return 3.4028234663852886e38;')
    # Native neighborhood fast paths can now distinguish the FP32 Metal
    # arithmetic profile. They retain the original ordered local calculation
    # when a prefix sum would change rounding. Original OpenGL source and its
    # registry lookup identity remain untouched by this offline-only define.
    at=re.search(r'^#version[^\n]*\n',source,re.M).end()
    source=source[:at]+'#define ISO_METAL_FLOAT32 1\n'+source[at:]
    return source


def fnv1a(source: str) -> int:
    value=14695981039346656037
    for c in source.encode():value=((value^c)*1099511628211)&0xffffffffffffffff
    return value


def metadata(reflect: dict, msl: str) -> dict:
    validate_texture_reflection(reflect)
    attributes=msl_binding_attributes(msl)
    resources=[];uniforms=[];uniform_bytes=0
    types=reflect.get('types',{})
    for block in reflect.get('ubos',[]):
        if block['name']!='IsoMetalUniforms' or block['binding']!=UNIFORM_BINDING:raise ValueError('unexpected UBO '+str(block))
        uniform_bytes=(block['block_size']+15)&~15
        for member in types[block['type']]['members']:
            typ=member['type'];m=re.fullmatch(r'([iu]?)(?:vec([234]))?',typ)
            if typ in ('int','uint','float'):kind={'int':'Int','uint':'UInt','float':'Float'}[typ];components=1
            elif m:kind={'i':'Int','u':'UInt','':'Float'}[m[1]];components=int(m[2])
            else:raise ValueError('unexpected uniform type '+typ)
            arrays=member.get('array',[1])
            if len(arrays)!=1:raise ValueError('multidimensional uniform array')
            uniforms.append({'name':member['name'],'offset':member['offset'],'components':components,
                             'arrayCount':arrays[0],'arrayStride':member.get('array_stride',components*4),'kind':kind})
    for block in reflect.get('ssbos',[]):
        binding=block['binding']
        if not 0<=binding<STORAGE_BUFFER_BINDING_COUNT:raise ValueError('SSBO binding outside private ABI')
        resources.append({'name':block['name'],'kind':'StorageBuffer','binding':binding,
                          'metalIndex':binding,'samplerIndex':0,'minimumBytes':block.get('block_size',0)})
    for key,kind in [('textures','SampledTexture'),('images','StorageImage')]:
        for texture in reflect.get(key,[]):
            binding=texture['binding']
            resources.append({'name':texture['name'],'kind':kind,'binding':binding,
                              'metalIndex':binding+(STORAGE_IMAGE_TEXTURE_BASE if kind=='StorageImage' else 0),
                              'samplerIndex':binding if kind=='SampledTexture' else 0,'minimumBytes':0})
    if '[[buffer(25)]]' in msl:
        resources.append({'name':'spvBufferSizeConstants','kind':'BufferSizes','binding':25,
                          'metalIndex':25,'samplerIndex':0,'minimumBytes':31*4})
    local=reflect['entryPoints'][0]['workgroup_size']
    if len(local)!=3 or any(x<1 for x in local):raise ValueError('invalid local size')
    # SPIRV-Cross omits statically unused resources from MSL even when JSON
    # reflection lists them. Bind only the actual entrypoint ABI; also reject
    # any unexpected emitted index instead of assuming decoration preservation.
    active=[]
    for resource in resources:
        attr='buffer' if resource['kind'] in ('StorageBuffer','BufferSizes') else 'texture'
        if resource['metalIndex'] in attributes[attr]:
            active.append(resource)
    resources=active
    if uniform_bytes and '[[buffer(30)]]' not in msl:uniform_bytes=0;uniforms=[]
    result={'uniforms':uniforms,'uniformBytes':uniform_bytes,'resources':resources,'localSize':local}
    validate_msl_bindings(msl,result)
    return result


def translate(item: tuple[str,str],folder: Path,args) -> dict:
    name,source=item;local=folder/re.sub(r'[^\w-]','_',name);local.mkdir(parents=True,exist_ok=True)
    prepared=uniform_block(source)
    _,original=compile_glsl(prepared,local,'original',args)
    lowered=lower_precision(prepared,original)
    spv,reflect=compile_glsl(lowered,local,'metal',args)
    # Remap only the SPIR-V supplied to the MSL emitter. Keep metal.comp and
    # metal.spv in the logical GL binding ABI for numerical preparation tests.
    mapped=local/'metal-bindings.spv'
    mapped.write_bytes(remap_texture_bindings(spv.read_bytes(),reflect))
    run([args.spirv_val,'--target-env','vulkan1.1',str(mapped)])
    named=local/'metal-names.spv'
    named_bytes,helpers=isolate_helper_function_names(mapped.read_bytes())
    named.write_bytes(named_bytes)
    run([args.spirv_val,'--target-env','vulkan1.1',str(named)])
    command=[args.spirv_cross,str(named),'--msl','--msl-version','20200','--msl-decoration-binding']
    msl=run(command)
    if re.search(r'\bdouble\b|\bdouble[234]\b',strip_comments(msl)):raise ValueError(name+': FP64 leaked into Metal')
    (local/'kernel.metal').write_text(msl)
    (local/'reflection.json').write_text(json.dumps(reflect,indent=2)+'\n')
    data=metadata(reflect,msl)
    data['helperFunctions']=helpers
    validate_msl_helper_names(msl,data)
    # Static SSBO fields and padded scalar arrays must retain byte offsets and
    # strides even after double->float32 lowering.
    def fields(r):
        return {b['name']:{m['name']:(m['offset'],m.get('array_stride')) for m in r['types'][b['type']]['members']} for b in r.get('ssbos',[])}
    if fields(original)!=fields(reflect):raise ValueError(name+': SSBO ABI changed\n'+json.dumps({'before':fields(original),'after':fields(reflect)},indent=2))
    data.update(name=name,source=source,msl=msl,sourceHash=fnv1a(source),
                sourceSha256=hashlib.sha256(source.encode()).hexdigest(),
                loweredSha256=hashlib.sha256(lowered.encode()).hexdigest(),
                mslSha256=hashlib.sha256(msl.encode()).hexdigest(),
                fp32ControlMath=bool(re.search(r'\bdouble\b|\bdvec[234]\b',strip_comments(source))))
    return data


def emit(results: list[dict]) -> tuple[bytes,dict]:
    reference_index=next(i for i,r in enumerate(results) if r['name']=='common/refresh_analysis')
    candidate=parallel_refresh(results[reference_index])
    out=['// Generated by generate_shaders.py; do not edit.\n',
         '// Retained shader license notices are embedded with the original source.\n',
         '#include "MetalShaderRegistry.hpp"\n#include <cstring>\n\nnamespace iso::metal { namespace {\n']
    for i,r in enumerate(results):
        for key in ('source','msl'):
            delimiter='ISO_METAL_GLSL' if key=='source' else 'ISO_METAL_MSL'
            if ')'+delimiter+'"' in r[key]:raise ValueError('raw string collision')
            out.append(f'static const char {key}_{i}[]=R"{delimiter}({r[key]}){delimiter}";\n')
        if r['uniforms']:
            out.append(f'static constexpr Uniform uniforms_{i}[]={{\n')
            for u in r['uniforms']:
                out.append('    {"%s",%d,%d,%d,%d,ScalarKind::%s},\n'%(u['name'],u['offset'],u['components'],u['arrayCount'],u['arrayStride'],u['kind']))
            out.append('};\n')
        if r['resources']:
            out.append(f'static constexpr Resource resources_{i}[]={{\n')
            for v in r['resources']:
                out.append('    {"%s",ResourceKind::%s,%d,%d,%d,%d},\n'%(v['name'],v['kind'],v['binding'],v['metalIndex'],v['samplerIndex'],v['minimumBytes']))
            out.append('};\n')
    out.append('static const char refresh_parallel_msl[]=R"ISO_METAL_MSL('+candidate['msl']+')ISO_METAL_MSL";\n')
    reference=results[reference_index]
    out.append('static const Shader refreshParallel={"%s",0x%016xULL,source_%d,refresh_parallel_msl,uniforms_%d,%d,resources_%d,%d,%d,{%d,%d,%d}};\n'%(
        candidate['name'],reference['sourceHash'],reference_index,reference_index,len(reference['uniforms']),
        reference_index,len(reference['resources']),reference['uniformBytes'],*reference['localSize']))
    out.append('static const Shader shaders[]={\n')
    for i,r in enumerate(results):
        uniforms=f'uniforms_{i}' if r['uniforms'] else 'nullptr'
        resources=f'resources_{i}' if r['resources'] else 'nullptr'
        out.append('    {"%s",0x%016xULL,source_%d,msl_%d,%s,%d,%s,%d,%d,{%d,%d,%d}},\n'%(r['name'],r['sourceHash'],i,i,uniforms,len(r['uniforms']),resources,len(r['resources']),r['uniformBytes'],*r['localSize']))
    out.append('''};
} // namespace
std::uint64_t sourceHash(const char* source,std::size_t size) noexcept {
    std::uint64_t hash=14695981039346656037ULL;
    for(std::size_t i=0;i<size;++i){hash^=static_cast<unsigned char>(source[i]);hash*=1099511628211ULL;}
    return hash;
}
const Shader* findShader(const char* source,std::size_t size) noexcept {
    if(!source)return nullptr;
    const auto hash=sourceHash(source,size);
    for(const auto& shader:shaders)
        if(shader.sourceHash==hash && std::strlen(shader.glsl)==size && std::memcmp(shader.glsl,source,size)==0)return &shader;
    return nullptr;
}
const Shader* shaderRegistry(std::size_t& count) noexcept {
    count=sizeof(shaders)/sizeof(shaders[0]);return shaders;
}
const Shader* refreshAnalysisParallelShader() noexcept {return &refreshParallel;}
} // namespace iso::metal
''')
    output=''.join(out).encode()
    manifest={'schema':1,'profile':'Metal 2.2 float32 control math; integer codec kernels; original SSBO byte layout',
              'uniformBufferIndex':UNIFORM_BINDING,'shaderCount':len(results),
              'textureUnitCount':TEXTURE_UNIT_COUNT,'storageImageTextureBase':STORAGE_IMAGE_TEXTURE_BASE,
              'metalTextureBindingCount':METAL_TEXTURE_BINDING_COUNT,
              'helperFunctionPrefix':HELPER_FUNCTION_PREFIX,
              'generatedSha256':hashlib.sha256(output).hexdigest(),
              'generatorSha256':hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
              'numericLoweringSha256':lowering_source_hashes(),
              'shaders':[{k:v for k,v in r.items() if k not in ('source','msl')} for r in results],
              'variants':[{k:v for k,v in candidate.items() if k!='msl'}]}
    return output,manifest


def verified_reference_snapshot(sources: list[tuple[str,str]]) -> tuple[list[dict],dict,str]:
    """Reuse only a hash-verified, unchanged reference translation snapshot.

    This path cannot translate a canonical change. It permits adding/revising
    the separately pinned Metal candidate without recompiling 144 unchanged
    inputs or altering their reference MSL bytes.
    """
    manifest=json.loads(MANIFEST.read_text())
    output=OUTPUT.read_bytes()
    if hashlib.sha256(output).hexdigest()!=manifest['generatedSha256']:
        raise ValueError('Generated Metal registry hash mismatch')
    if lowering_source_hashes()!=manifest.get('numericLoweringSha256'):
        raise ValueError('Numeric lowering changed; full regeneration is required')
    cpp=output.decode('utf-8')
    originals=re.findall(r'static const char source_(\d+)\[\]=R"ISO_METAL_GLSL\(([\s\S]*?)\)ISO_METAL_GLSL";',cpp)
    emitted=embedded_msl_sources(cpp)
    if [int(i) for i,_ in originals]!=list(range(len(originals))):
        raise ValueError('Nonsequential embedded GLSL records')
    if len(emitted)!=len(originals) or len(emitted)!=len(manifest['shaders']):
        raise ValueError('Reference snapshot count mismatch')
    expected={name:hashlib.sha256(source.encode()).hexdigest() for name,source in sources}
    if expected!={r['name']:r['sourceSha256'] for r in manifest['shaders']}:
        raise ValueError('Canonical GLSL changed; full regeneration is required')
    result=[]
    for (_,source),msl,data in zip(originals,emitted,manifest['shaders']):
        if hashlib.sha256(source.encode()).hexdigest()!=data['sourceSha256'] or fnv1a(source)!=data['sourceHash']:
            raise ValueError('Reference GLSL snapshot integrity failure: '+data['name'])
        if hashlib.sha256(msl.encode()).hexdigest()!=data['mslSha256']:
            raise ValueError('Reference MSL snapshot integrity failure: '+data['name'])
        validate_msl_bindings(msl,data);validate_msl_helper_names(msl,data)
        result.append(dict(data,source=source,msl=msl))
    return result,manifest,cpp


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--glslang',default='glslangValidator');p.add_argument('--spirv-cross',default='spirv-cross');p.add_argument('--spirv-val',default='spirv-val')
    p.add_argument('--jobs',type=int,default=min(8,os.cpu_count() or 1));p.add_argument('--output-dir',type=Path)
    p.add_argument('--check',action='store_true');p.add_argument('--only',help='Debug translation of one name substring; never updates production outputs')
    p.add_argument('--refresh-variant-only',action='store_true',help='Regenerate only the deterministic refresh candidate from a verified unchanged reference snapshot; no shader tools needed')
    args=p.parse_args();sources=shader_sources()
    if args.refresh_variant_only:
        if args.check or args.only:raise SystemExit('--refresh-variant-only cannot be combined with --check or --only')
        results,_,_=verified_reference_snapshot(sources)
        data,manifest=emit(results);OUTPUT.write_bytes(data);MANIFEST.write_text(json.dumps(manifest,indent=2)+'\n')
        print(json.dumps({'status':'GENERATED','shaderCount':len(results),'variants':len(manifest['variants']),
                          'referenceTranslations':'verified unchanged','sha256':manifest['generatedSha256']},indent=2));return
    if args.check:
        manifest=json.loads(MANIFEST.read_text())
        output=OUTPUT.read_bytes()
        if hashlib.sha256(output).hexdigest()!=manifest['generatedSha256']:raise SystemExit('Generated Metal registry hash mismatch')
        if hashlib.sha256(Path(__file__).read_bytes()).hexdigest()!=manifest['generatorSha256']:raise SystemExit('Metal generator changed; regenerate shaders')
        if lowering_source_hashes()!=manifest.get('numericLoweringSha256'):raise SystemExit('Metal numeric lowering changed; regenerate shaders')
        expected={name:hashlib.sha256(s.encode()).hexdigest() for name,s in sources}
        actual={s['name']:s['sourceSha256'] for s in manifest['shaders']}
        if expected!=actual:raise SystemExit('Original GLSL changed; regenerate Metal shaders')
        msl=embedded_msl_sources(output.decode('utf-8'))
        if len(msl)!=len(sources) or len(msl)!=len(manifest['shaders']):raise SystemExit('Metal registry count mismatch')
        for source,data in zip(msl,manifest['shaders']):
            if hashlib.sha256(source.encode()).hexdigest()!=data['mslSha256']:raise SystemExit('Embedded MSL hash mismatch: '+data['name'])
            try:
                validate_msl_bindings(source,data)
                validate_msl_helper_names(source,data)
            except ValueError as error:raise SystemExit(data['name']+': '+str(error)) from error
        references,_,cpp=verified_reference_snapshot(sources)
        candidate=parallel_refresh(next(r for r in references if r['name']=='common/refresh_analysis'))
        expected_variant={k:v for k,v in candidate.items() if k!='msl'}
        actual_variant=re.findall(r'static const char refresh_parallel_msl\[\]=R"ISO_METAL_MSL\(([\s\S]*?)\)ISO_METAL_MSL";',cpp)
        if actual_variant!=[candidate['msl']] or manifest.get('variants')!=[expected_variant]:
            raise SystemExit('Parallel refresh variant or transformation hash mismatch; regenerate variant')
        print(json.dumps({'status':'PASS','shaderCount':len(sources),'bindings':'unique buffer/texture/sampler slots; runtime metadata matches emitted MSL',
                          'helperNames':'private names for non-entrypoint helpers; original resources and entrypoint preserved',
                          'variants':len(manifest['variants']),
                          'generatedSha256':manifest['generatedSha256']},indent=2));return
    selected=[s for s in sources if not args.only or args.only in s[0]]
    if not selected:raise SystemExit('No shaders selected')
    with tempfile.TemporaryDirectory(prefix='iso-metal-') as scratch:
        folder=args.output_dir or Path(scratch);folder.mkdir(parents=True,exist_ok=True)
        results=[]
        with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
            futures={pool.submit(translate,item,folder,args):item[0] for item in selected}
            for future in concurrent.futures.as_completed(futures):
                name=futures[future]
                try:results.append(future.result())
                except Exception as e:raise RuntimeError(name+': '+str(e)) from e
                print(f'Translated {len(results)}/{len(selected)}: {name}',flush=True)
        results.sort(key=lambda r:r['name'])
        if not args.only:
            data,manifest=emit(results);OUTPUT.write_bytes(data);MANIFEST.write_text(json.dumps(manifest,indent=2)+'\n')
            print(json.dumps({'status':'GENERATED','shaderCount':len(results),'bytes':len(data),'sha256':manifest['generatedSha256']},indent=2))
        else:print('Debug-only translation: production outputs unchanged.')

if __name__=='__main__':main()
