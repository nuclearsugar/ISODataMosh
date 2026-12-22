// SPDX-License-Identifier: LGPL-2.1-or-later
#include "mp4gpu.h"
#include "mp4gpu_private.hpp"
#include "gl_api.hpp"
#include "../../windows/Candidates.hpp"
#include "../../GpuOptimizationLog.hpp"
#if defined(ISO_METAL_CODECS) && defined(__APPLE__)
#include "../../metal/MetalReconstruction.hpp"
#endif
#include "embedded_shaders.hpp"
#ifndef ISO_METAL_CODECS
#include "EpzsProgram.hpp"
#include <cstdlib>
#endif
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace {
struct Unsupported : std::runtime_error { using std::runtime_error::runtime_error; };
struct InputSampling { std::array<float,2> uv; bool direct; };
void require(bool value, const char* error) {
    if (!value) throw std::invalid_argument(error);
}
void range(int value,int low,int high,const char* name) {
    if (value<low || value>high) throw std::invalid_argument(std::string(name)+" out of range");
}
void range(float value,float low,float high,const char* name) {
    if (!std::isfinite(value) || value<low || value>high)
        throw std::invalid_argument(std::string(name)+" out of range or non-finite");
}
std::string read_embedded_shader(const std::string& name) {
    const char* source=mp4gpu::embedded_shader(name.c_str());
    if (!source) throw std::runtime_error("unknown embedded shader "+name);
    return source;
}
void error_copy(char* destination,size_t size,const char* text) {
    if (destination && size) std::snprintf(destination,size,"%s",text);
}
struct Program {
    mp4gpu::GL* gl = nullptr;
    GLuint name = 0;
    std::unordered_map<std::string,GLint> locations;
    Program() = default;
    ~Program() { if (name && gl) gl->DeleteProgram(name); }
    Program(const Program&)=delete;
    Program& operator=(const Program&)=delete;
    GLuint shader(GLenum type,const std::string& source,const std::string& label) {
        GLuint result=gl->CreateShader(type);
        if (!result) throw std::runtime_error("cannot allocate shader "+label);
#if (defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)) && !defined(ISO_METAL_CODECS)
        if(gl->ObjectLabel)gl->ObjectLabel(GL_SHADER,result,-1,label.c_str());
#endif
        const GLchar* data=source.c_str();
        GLint size=static_cast<GLint>(source.size());
        gl->ShaderSource(result,1,&data,&size);
        gl->CompileShader(result);
        GLint ok=0; gl->GetShaderiv(result,GL_COMPILE_STATUS,&ok);
        if (!ok) {
            GLint length=0; gl->GetShaderiv(result,GL_INFO_LOG_LENGTH,&length);
            std::vector<char> log(static_cast<size_t>(std::max(length,1)));
            gl->GetShaderInfoLog(result,static_cast<GLsizei>(log.size()),nullptr,log.data());
            std::string error="shader compilation failed: "+label+"\n"+log.data();
            gl->DeleteShader(result);
            throw std::runtime_error(error);
        }
        return result;
    }
    void link(mp4gpu::GL& api,const std::vector<std::pair<GLenum,std::string>>& stages,
              const std::string& label) {
        iso::kernels::Startup timing(label.c_str());
        gl=&api;
        name=gl->CreateProgram();
        if (!name) throw std::runtime_error("cannot allocate program "+label);
#if (defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)) && !defined(ISO_METAL_CODECS)
        if(gl->ObjectLabel)gl->ObjectLabel(GL_PROGRAM,name,-1,label.c_str());
#endif
        std::vector<GLuint> shaders;
        try {
            for (const auto& stage: stages) {
                GLuint s=shader(stage.first,stage.second,label);
                shaders.push_back(s); gl->AttachShader(name,s);
            }
            gl->LinkProgram(name);
            GLint ok=0; gl->GetProgramiv(name,GL_LINK_STATUS,&ok);
            if (!ok) {
                GLint length=0; gl->GetProgramiv(name,GL_INFO_LOG_LENGTH,&length);
                std::vector<char> log(static_cast<size_t>(std::max(length,1)));
                gl->GetProgramInfoLog(name,static_cast<GLsizei>(log.size()),nullptr,log.data());
                throw std::runtime_error("program link failed: "+label+"\n"+log.data());
            }
        } catch (...) {
            for (GLuint s:shaders) gl->DeleteShader(s);
            gl->DeleteProgram(name);name=0;
            throw;
        }
        for (GLuint s:shaders) gl->DeleteShader(s);
    }
    void compute(mp4gpu::GL& api,const std::string& path) {
        link(api,{{GL_COMPUTE_SHADER,read_embedded_shader(path)}},path);
    }
    // Keep the original name for profiler attribution and the original
    // shader for fallback. Metal resolves this name in its own registry.
    void motionSearch(mp4gpu::GL& api,const char* path,bool lean,int lanes) {
#ifndef ISO_METAL_CODECS
        using namespace iso::kernels;
        constexpr const char* key="MPEG-4 Part 2 EPZS";
        const char* option=std::getenv("ISO_GL_MPEG4_EPZS");
        const std::string mode=option&&*option?option:"auto";
        const char* route=asyncRoute?"Async":"Direct";
        const bool opt=mode=="auto"||mode=="shared"||mode=="reduce"||mode=="subgroup"||mode=="pixels"||mode=="half";
        if(opt) {
            GLint n=0,width=0,stages=0,features=0;
            bool ext=false;
            api.GetIntegerv(GL_NUM_EXTENSIONS,&n);
            for(GLint i=0;i<n;++i){
                const auto* e=api.GetStringi(GL_EXTENSIONS,i);
                if(e&&!std::strcmp(reinterpret_cast<const char*>(e),"GL_KHR_shader_subgroup")){ext=true;break;}
            }
            if(ext){
                api.GetIntegerv(0x9532,&width);
                api.GetIntegerv(0x9533,&stages);
                api.GetIntegerv(0x9534,&features);
            }
            const bool capable=subgroupOK(ext,width,stages,features,lanes);
            const bool prefer=mode=="auto"||mode=="subgroup";
            if(!capable&&mode=="subgroup")iso::kernels::rejected=true;
            if(prefer&&!capable)iso::GpuOptimizationLog::reject(key,"subgroup",
                !ext?"extension unavailable":width!=32?"unsupported subgroup width":
                lanes!=32?"requires 32 lanes":"required compute subgroup operations unavailable");
            if(prefer&&!capable)std::fprintf(stderr,"ISO_EPZS route=%s fallback=shared extension=%d width=%d stages=%x features=%x lanes=%d\n",route,ext,width,stages,features,lanes);
            for(int attempt=prefer&&capable?0:1;attempt<2;++attempt) {
                try {
                    auto code=search(mode,lean,lanes,!attempt,requested("ISO_GL_COUNTERS"));
                    link(api,{{GL_COMPUTE_SHADER,code}},path);
                    char actual[96]{};
                    std::snprintf(actual,sizeof(actual),"%s, %s reduction, %d lanes",
                        mode=="auto"?"auto":mode=="subgroup"&&attempt?"reduce":mode.c_str(),
                        attempt?"shared":"subgroup",lanes);
                    iso::GpuOptimizationLog::select(key,actual);
                    std::fprintf(stderr,"ISO_EPZS MPEG4 route=%s requested=%s selected=%s reduction=%s lanes=%d\n",
                        route,mode.c_str(),mode=="subgroup"&&attempt?"reduce":mode.c_str(),attempt?"shared":"subgroup",lanes);
                    return;
                } catch(const std::runtime_error& e) {
                    iso::GpuOptimizationLog::reject(key,attempt?"shared":"subgroup",e.what());
                    iso::kernels::rejected=true;std::fprintf(stderr,"ISO_EPZS MPEG4 route=%s rejected=%s reason=%s\n",route,attempt?"shared":"subgroup",e.what());
                }
            }
        }
        std::fprintf(stderr,"ISO_EPZS MPEG4 route=%s requested=%s selected=reference\n",route,mode.c_str());
#else
        (void)lean;(void)lanes;
#endif
        compute(api,path);
#ifndef ISO_METAL_CODECS
        iso::GpuOptimizationLog::select(key,"reference");
#endif
    }
    void use() { gl->UseProgram(name); }
    GLint location(const char* uniform) {
        auto found=locations.find(uniform);
        if (found!=locations.end()) return found->second;
        GLint result=gl->GetUniformLocation(name,uniform);
        locations.emplace(uniform,result); return result;
    }
    void i(const char* key,int value) { gl->Uniform1i(location(key),value); }
    void f(const char* key,float value) { gl->Uniform1f(location(key),value); }
    void i2(const char* key,int a,int b) { gl->Uniform2i(location(key),a,b); }
    void f2(const char* key,float a,float b) { gl->Uniform2f(location(key),a,b); }
    void i4(const char* key,const int32_t* v) { gl->Uniform4i(location(key),v[0],v[1],v[2],v[3]); }
};

#if !defined(ISO_METAL_CODECS)
const char* present_vertex=R"GLSL(#version 430
out vec2 uv;
void main() {
    vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);
    uv=p;gl_Position=vec4(p*2.0-1.0,0.0,1.0);
})GLSL";
const char* present_fragment=R"GLSL(#version 430
layout(binding=0) uniform sampler2D source;
uniform int flip_y;
in vec2 uv;
layout(location=0) out vec4 color;
void main() { color=texture(source,vec2(uv.x,flip_y!=0?1.0-uv.y:uv.y)); }
)GLSL";
#endif
}

struct mp4gpu_context {
    mp4gpu::GL gl;
    int width=0,height=0,coded_width=0,coded_height=0,mb_width=0,macroblocks=0,samples=0;
    GLint max_groups_x=0,max_groups_y=0;
    std::string error,renderer;
    Program ingest,motion,epzs,epzs_state,residual,skip_dct,fdct,quantize,idct,edit,reconstruct,display,opaqueDisplay,present,copy;
    enum Buffer { Records,Residuals,Vectors,Current,Spatial,FDCT,EPZS,Clean0,Clean1,Mosh0,Mosh1,Count };
    std::array<GLuint,Count> buffers{};
    std::array<GLuint,2> replay_buffers{};
    bool replay_valid=false;
    int replay_no_rounding=0;
    GLuint output=0,sampler=0,vao=0;
    unsigned clean_index=0,mosh_index=0;
    uint64_t frame_index=0,allocated_bytes=0,epzs_age=0;
    int last_no_rounding=0;
    bool has_frame=false;
    bool productionProfile=false;
    bool tile=false,reuse=false,countReuse=false;
    mp4gpu_motion_callback verifiedMotion=nullptr;
    void* verifiedOwner=nullptr;
    bool native_fdct=false,native_idct=false,native_sad=false,native_quantizer=false,native_mc=false;
    mp4gpu_controls last_controls{};
    mp4gpu_feedback_callback feedback_callback=nullptr;
    void* feedback_user=nullptr;
    int epzs_lanes=32;
    mp4gpu_scheduler_info scheduler{};

    ~mp4gpu_context() {
        if (output) gl.DeleteTextures(1,&output);
        if (sampler) gl.DeleteSamplers(1,&sampler);
        if (vao) gl.DeleteVertexArrays(1,&vao);
        if (buffers[0]) gl.DeleteBuffers(static_cast<GLsizei>(buffers.size()),buffers.data());
        if (replay_buffers[0]) gl.DeleteBuffers(static_cast<GLsizei>(replay_buffers.size()),replay_buffers.data());
        // Program members release after this body; GL function table outlives them.
    }
    GLuint clean(unsigned index) const { return buffers[Clean0+index]; }
    GLuint mosh(unsigned index) const { return buffers[Mosh0+index]; }
    void bind(GLuint index,GLuint buffer) { gl.BindBufferBase(GL_SHADER_STORAGE_BUFFER,index,buffer); }
    void storage_barrier() { gl.MemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT); }
    int dispatched_group_count(int groups) const {
        const int x=std::min(groups,max_groups_x);
        return x*((groups+x-1)/x);
    }
    void dispatch(int groups) {
        int x=std::min(groups,max_groups_x),y=(groups+x-1)/x;
        if (y>max_groups_y) throw Unsupported("dispatch exceeds GL_MAX_COMPUTE_WORK_GROUP_COUNT");
        gl.DispatchCompute(static_cast<GLuint>(x),static_cast<GLuint>(y),1);
    }
    void dimensions(Program& p) {
        p.use(); p.i("width",width); p.i("height",height);
        p.i("coded_width",coded_width); p.i("coded_height",coded_height);
        p.i("mb_width",mb_width); p.i("macroblocks",macroblocks);
    }
    void clear_history() {
        const GLint zero=0;
        for (unsigned i=Clean0;i<Count;++i) {
            gl.BindBuffer(GL_SHADER_STORAGE_BUFFER,buffers[i]);
            gl.ClearBufferData(GL_SHADER_STORAGE_BUFFER,GL_R32I,GL_RED_INTEGER,GL_INT,&zero);
        }
        gl.MemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT|GL_SHADER_STORAGE_BARRIER_BIT);
        clean_index=mosh_index=0; frame_index=0; last_no_rounding=0; has_frame=false;
        last_controls={}; epzs_age=0; replay_valid=false;
        scheduler={};scheduler.struct_size=sizeof(scheduler);scheduler.lanes=epzs_lanes;
    }
    void initialize(const mp4gpu_config& config) {
        native_fdct=config.native_fdct!=0;
        native_idct=config.native_idct!=0;
        native_sad=config.native_sad!=0;
        native_quantizer=config.native_quantizer!=0;
        native_mc=config.native_mc!=0;
        epzs_lanes=config.epzs_lanes==0?32:config.epzs_lanes;
        width=config.width; height=config.height; mb_width=(width+15)/16;
        coded_width=mb_width*16; coded_height=((height+15)/16)*16;
        macroblocks=mb_width*(coded_height/16); samples=coded_width*coded_height*3/2;
#if !defined(ISO_METAL_CODECS)
        GLint major=0,minor=0;
        const GLubyte* version=gl.GetString(GL_VERSION);
        if (!version) throw Unsupported("no current OpenGL context");
        gl.GetIntegerv(GL_MAJOR_VERSION,&major); gl.GetIntegerv(GL_MINOR_VERSION,&minor);
        if (major<4 || (major==4 && minor<3)) throw Unsupported("OpenGL 4.3 or newer is required");
        GLint profile = 0;
        gl.GetIntegerv(GL_CONTEXT_PROFILE_MASK, &profile);
        gl.has_separate_polygon_modes = (profile & GL_CONTEXT_COMPATIBILITY_PROFILE_BIT) != 0;
        if (gl.ClipControl) {
            gl.has_clip_control=major>4 || (major==4 && minor>=5);
            if (!gl.has_clip_control) {
                GLint count=0; gl.GetIntegerv(GL_NUM_EXTENSIONS,&count);
                for (GLint i=0;i<count;++i) {
                    const auto* extension=gl.GetStringi(GL_EXTENSIONS,static_cast<GLuint>(i));
                    if (extension && std::strcmp(reinterpret_cast<const char*>(extension),"GL_ARB_clip_control")==0)
                        gl.has_clip_control=true;
                }
            }
        }
#endif
        const auto* renderer_string=gl.GetString(GL_RENDERER);
        renderer=renderer_string?reinterpret_cast<const char*>(renderer_string):"unknown";
        GLint bindings=0,compute_blocks=0,max_texture=0,invocations=0,group_size_x=0,group_size_y=0;
        GLint64 max_block=0;
        gl.GetIntegerv(GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS,&bindings);
        gl.GetIntegerv(GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS,&compute_blocks);
        gl.GetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE,&max_block);
        gl.GetIntegerv(GL_MAX_TEXTURE_SIZE,&max_texture);
        gl.GetIntegerv(GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS,&invocations);
        gl.GetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_SIZE,0,&group_size_x);
        gl.GetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_SIZE,1,&group_size_y);
        gl.GetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_COUNT,0,&max_groups_x);
        gl.GetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_COUNT,1,&max_groups_y);
        if (bindings<8 || compute_blocks<6) throw Unsupported("eight SSBO bindings and six compute SSBO blocks are required");
        if (invocations<256 || group_size_x<256 || group_size_y<16)
            throw Unsupported("compute workgroup capacity is insufficient");
        if (max_texture<std::max(width,height)) throw Unsupported("engine size exceeds GL_MAX_TEXTURE_SIZE");
        if (max_groups_x<1 || max_groups_y<1 ||
            (static_cast<int64_t>(macroblocks)*6+max_groups_x-1)/max_groups_x>max_groups_y)
            throw Unsupported("engine size exceeds compute dispatch capacity");
        const std::array<int64_t,Count> sizes={{
            int64_t(macroblocks)*416*4,int64_t(macroblocks)*384*4,int64_t(macroblocks)*8*4,
            int64_t(samples)*4,int64_t(macroblocks)*384*4,int64_t(macroblocks)*384*4,
            // Original130+24*MB words, plus16 diagnostics,64 provenance,
            //64 writers and128*MB exact key/score reconstruction scratch.
            (274+int64_t(macroblocks)*152)*4,
            int64_t(samples)*4,int64_t(samples)*4,int64_t(samples)*4,int64_t(samples)*4}};
        for (auto size:sizes) if (size>max_block) throw Unsupported("engine buffer exceeds GL_MAX_SHADER_STORAGE_BLOCK_SIZE");

        // From this point onward every changed host GL state is restored, also
        // when shader compilation or allocation fails.
        mp4gpu::StateGuard guard(gl);
        const std::array<std::pair<Program*,const char*>,12> programs={{
            {&ingest,"live_ingest.comp"},{&motion,"live_motion.comp"},
            {&epzs,productionProfile?(epzs_lanes==32?"live_epzs_lean_32.comp":"live_epzs_lean.comp"):
                                     (epzs_lanes==32?"live_epzs_32.comp":"live_epzs.comp")},
            {&epzs_state,"live_epzs_state.comp"},
            {&residual,"live_residual.comp"},{&skip_dct,"live_skip_dct.comp"},
            {&fdct,native_fdct?"common/fdct_sse2.comp":"live_fdct.comp"},
            {&quantize,"live_quantize.comp"},{&idct,"live_idct.comp"},
            {&edit,"edit_mv.comp"},{&reconstruct,"reconstruct.comp"},
            {&display,"live_display.comp"}}};
#if defined(_WIN32) || defined(ISO_TEST_WINDOWS_GL_SHADERS)
        const bool defaults=iso::kernels::releaseDefaults(productionProfile);
#elif !defined(ISO_METAL_CODECS)
        constexpr bool defaults=false;
#endif
#if defined(ISO_METAL_CODECS) && defined(__APPLE__)
        // The two MPEG-4 boundaries are quantize (inter) and IDCT (intra).
        // Neither inherits MPEG-2's switch or the broad candidate profile.
        const bool requestReuse=iso::metal::experiment("ISO_METAL_MPEG4_REUSE")=="1";
        const auto mapping=iso::metal::experiment("ISO_METAL_MPEG4_BOTH32","reference",
            iso::metal::mpeg4MappingDefault(productionProfile,requestReuse));
        bool quant32=false,idct32=false;
        if(mapping!="reference" && mapping!="0"){
            const bool q=mapping=="both32" || mapping=="quant32";
            const bool d=mapping=="both32" || mapping=="idct32";
            try{
                if(!q && !d)throw std::runtime_error("expected both32, quant32 or idct32");
                if(d && requestReuse)
                    throw std::runtime_error("IDCT32 and residual reuse share an IDCT slot");
                // Compile the whole request before installing either program.
                // Uncommitted temporary handles are destroyed on any failure.
                Program qTrial,dTrial;
                if(q)qTrial.link(gl,{{GL_COMPUTE_SHADER,iso::metal::variantSource("mp4_quant32")}},"mp4_quant32");
                if(d)dTrial.link(gl,{{GL_COMPUTE_SHADER,iso::metal::variantSource("mp4_idct32")}},"mp4_idct32");
                if(q){quantize.gl=&gl;std::swap(quantize.name,qTrial.name);quant32=true;}
                if(d){idct.gl=&gl;std::swap(idct.name,dTrial.name);idct32=true;}
            }catch(const std::exception& e){
                if(q)iso::GpuOptimizationLog::reject("MPEG-4 Part 2 quantization","32 lanes",e.what());
                if(d)iso::GpuOptimizationLog::reject("MPEG-4 Part 2 IDCT","32 lanes",e.what());
                std::fprintf(stderr,"ISO_VARIANT rejected=mp4_both32 fallback=reference error=%s\n",e.what());
            }
        }
#endif
        for (const auto& entry:programs) {
            if(entry.first==&epzs)epzs.motionSearch(gl,entry.second,productionProfile,epzs_lanes);
            else {
#ifndef ISO_METAL_CODECS
                using namespace iso::kernels;
                try {
                    if(entry.first==&reconstruct && enabled("ISO_GL_TILE",defaults)){
                        reconstruct.link(gl,{{GL_COMPUTE_SHADER,tile4}},entry.second);
                        tile=true;
                    }else if(entry.first==&idct && enabled("ISO_GL_MPEG4_REUSE",defaults)){
                        countReuse=requested("ISO_GL_COUNTERS");
                        idct.link(gl,{{GL_COMPUTE_SHADER,define(iso::kernels::reuse,countReuse?"#define ISO_COUNT 1\n":"")}},entry.second);
                        reuse=true;
                    }
                }catch(const std::exception& e){
                    iso::GpuOptimizationLog::reject(entry.first==&reconstruct?"MPEG-4 Part 2 reconstruction":
                        "MPEG-4 Part 2 residual reuse",entry.first==&reconstruct?"tiled":"guarded",e.what());
                    iso::kernels::rejected=true;std::fprintf(stderr,"ISO_MPEG4 fallback=%s reason=%s\n",entry.second,e.what());
                }
#elif defined(__APPLE__)
                using iso::metal::experiment;
                if(entry.first==&reconstruct){
                    tile=iso::metal::prepareTile(iso::metal::reconstructionMode(productionProfile),
                        "MPEG-4 Part 2 reconstruction","tile4",[&](const char* key) {
                            reconstruct.link(gl,{{GL_COMPUTE_SHADER,iso::metal::variantSource(key)}},entry.second);
                        });
                }else if(entry.first==&idct && requestReuse){
                    try {
                        countReuse=experiment("ISO_METAL_COUNTERS","0")=="1";
                        const char* source=iso::metal::variantSource(countReuse?"reuse_count":"reuse");
                        idct.link(gl,{{GL_COMPUTE_SHADER,source}},entry.second);
                        reuse=true;
                    }catch(const std::exception& e){
                        iso::GpuOptimizationLog::reject("MPEG-4 Part 2 residual reuse",entry.second,e.what());
                        std::fprintf(stderr,"ISO_VARIANT rejected=%s fallback=reference error=%s\n",entry.second,e.what());
                    }
                }
#endif
                if(!entry.first->name)entry.first->compute(gl,entry.second);
            }
            dimensions(*entry.first);
        }
#if defined(ISO_METAL_CODECS) && defined(__APPLE__)
        iso::GpuOptimizationLog::select("MPEG-4 Part 2 quantization",quant32?"32 lanes":"64 lanes");
        iso::GpuOptimizationLog::select("MPEG-4 Part 2 IDCT",idct32?"32 lanes":"64 lanes");
        std::fprintf(stderr,"ISO_VARIANT codec=4 tile=%d reuse=%d counter=%d quant_lanes=%d idct_lanes=%d\n",tile,reuse,countReuse,quant32?32:64,idct32?32:64);
#endif
        if(productionProfile) {
            opaqueDisplay.compute(gl,"live_display_opaque.comp");
            dimensions(opaqueDisplay);
        }
        copy.compute(gl,"common/copy_words.comp");
        if(native_fdct) { fdct.use();fdct.i("block_count",macroblocks*6); }
        idct.use();idct.i("native_idct",native_idct);
        epzs.use();epzs.i("native_sad",native_sad);
        quantize.use();quantize.i("native_quantizer",native_quantizer);
        residual.use();residual.i("native_mc",native_mc);
        reconstruct.use();reconstruct.i("native_mc",native_mc);
#if !defined(ISO_METAL_CODECS)
        present.link(gl,{{GL_VERTEX_SHADER,present_vertex},{GL_FRAGMENT_SHADER,present_fragment}},"present");
#endif
        iso::kernels::Startup allocation("mpeg4_alloc");
        iso::GpuOptimizationLog::select("MPEG-4 Part 2 reconstruction",tile?"tiled":"reference");
        iso::GpuOptimizationLog::select("MPEG-4 Part 2 residual reuse",reuse?"guarded":"off");
        std::fprintf(stderr,"ISO_MPEG4 tile=%d reuse=%d\n",tile,reuse);
        gl.GenBuffers(static_cast<GLsizei>(buffers.size()),buffers.data());
        for (size_t i=0;i<buffers.size();++i) {
            if (!buffers[i]) throw std::runtime_error("buffer allocation returned zero");
            gl.BindBuffer(GL_SHADER_STORAGE_BUFFER,buffers[i]);
            gl.BufferData(GL_SHADER_STORAGE_BUFFER,static_cast<GLsizeiptr>(sizes[i]),nullptr,GL_DYNAMIC_COPY);
            GLint64 actual=0; gl.GetBufferParameteri64v(GL_SHADER_STORAGE_BUFFER,GL_BUFFER_SIZE,&actual);
            if (actual!=sizes[i]) throw std::runtime_error("GPU buffer allocation failed");
            allocated_bytes+=static_cast<uint64_t>(sizes[i]);
        }
        gl.ActiveTexture(GL_TEXTURE0); gl.GenTextures(1,&output);
        if (!output) throw std::runtime_error("texture allocation returned zero");
        gl.BindTexture(GL_TEXTURE_2D,output); gl.TexStorage2D(GL_TEXTURE_2D,1,GL_RGBA8,width,height);
        gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        GLint actual_width=0; gl.GetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&actual_width);
        if (actual_width!=width) throw std::runtime_error("GPU output texture allocation failed");
        allocated_bytes+=uint64_t(width)*height*4;
        gl.GenSamplers(1,&sampler);
        if (!sampler) throw std::runtime_error("sampler allocation returned zero");
        gl.SamplerParameteri(sampler,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        gl.SamplerParameteri(sampler,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        gl.SamplerParameteri(sampler,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        gl.SamplerParameteri(sampler,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        gl.GenVertexArrays(1,&vao);
        if (!vao) throw std::runtime_error("vertex array allocation returned zero");
        clear_history();
    }
    void check_controls(const mp4gpu_controls& c) const {
        require(c.struct_size==sizeof(c),"controls struct_size mismatch");
        range(c.qscale,1,31,"qscale"); range(c.f_code,1,7,"f_code");
        range(c.search_mode,0,4,"search_mode"); range(c.search_radius,0,16,"search_radius");
        range(c.me_range,0,4096,"me_range"); range(c.epzs_schedule,0,1,"epzs_schedule");
        range(c.epzs_predictors,0,1,"epzs_predictors");
        range(c.half_pixel,0,1,"half_pixel"); range(c.refresh,0,1,"refresh");
        range(c.no_rounding,-1,1,"no_rounding"); range(c.source_alpha,0,1,"source_alpha");
        for (int v:c.fixed_mv) range(v,-32768,32767,"fixed_mv");
        for (int v:c.affine) range(v,-1024,1024,"affine");
        for (int v:c.offset) range(v,-32768,32767,"offset");
        range(c.residual_amount,0.f,3.f,"residual_amount");
        range(c.luma_residual,0.f,3.f,"luma_residual");
        range(c.color_residual,0.f,3.f,"color_residual");
        range(c.ac_gain,0.f,4.f,"ac_gain");
        range(c.passes,1,4,"passes"); range(c.mosh_amount,0.f,1.f,"mosh_amount");
        range(c.replay_mode,MP4GPU_REPLAY_LIVE,MP4GPU_REPLAY_CLEAR,"replay_mode");
    }
    void capture_replay(int no_rounding) {
        const std::array<int,2> words={{macroblocks*416,macroblocks*8}};
        if(!replay_buffers[0]) {
            std::array<GLuint,2> pending{};
            try {
                gl.GenBuffers(static_cast<GLsizei>(pending.size()),pending.data());
                for(size_t i=0;i<pending.size();++i) {
                    require(pending[i]!=0,"replay buffer allocation returned zero");
                    gl.BindBuffer(GL_SHADER_STORAGE_BUFFER,pending[i]);
                    gl.BufferData(GL_SHADER_STORAGE_BUFFER,GLsizeiptr(words[i])*4,nullptr,GL_DYNAMIC_COPY);
                    GLint64 actual=0;gl.GetBufferParameteri64v(GL_SHADER_STORAGE_BUFFER,GL_BUFFER_SIZE,&actual);
                    require(actual==GLint64(words[i])*4,"GPU replay descriptor allocation failed");
                }
            } catch(...) {gl.DeleteBuffers(static_cast<GLsizei>(pending.size()),pending.data());throw;}
            replay_buffers=pending;
            allocated_bytes+=uint64_t(words[0]+words[1])*4;
        }
        for(size_t i=0;i<replay_buffers.size();++i) {
            bind(0,buffers[i==0?Records:Vectors]);bind(1,replay_buffers[i]);
            copy.use();copy.i("word_count",words[i]);dispatch((words[i]+63)/64);storage_barrier();
        }
        replay_no_rounding=no_rounding;replay_valid=true;
    }
    InputSampling bind_input(const mp4gpu_input& input) {
        require(input.struct_size==sizeof(input),"input struct_size mismatch");
        require(input.texture!=0 && input.texture!=output,"input must be a borrowed, non-output texture");
        require(input.width>0 && input.height>0,"input logical size must be positive");
        range(input.premultiplied,0,1,"premultiplied"); range(input.flip_y,0,1,"flip_y");
        require(gl.IsTexture(input.texture)!=GL_FALSE,"input texture does not exist in the current context");
        gl.ActiveTexture(GL_TEXTURE0); gl.BindTexture(GL_TEXTURE_2D,input.texture);
        GLint bound=0; gl.GetIntegerv(GL_TEXTURE_BINDING_2D,&bound);
        require(static_cast<GLuint>(bound)==input.texture,"input must have target GL_TEXTURE_2D");
        GLint w=0,h=0,type=0;
        gl.GetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&w);
        gl.GetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&h);
        gl.GetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_RED_TYPE,&type);
        require(w>0 && h>0,"input level zero has no storage");
        require(type==GL_UNSIGNED_NORMALIZED || type==GL_SIGNED_NORMALIZED || type==GL_FLOAT,
                "input must use normalized or floating point RGB(A), not integer samples");
        require(input.hardware_width==0 || input.hardware_width==w,"input hardware_width disagrees with texture storage");
        require(input.hardware_height==0 || input.hardware_height==h,"input hardware_height disagrees with texture storage");
        require(input.width<=w && input.height<=h,"input logical size exceeds texture storage");
        float u=input.max_u==0 ? float(input.width)/float(w) : input.max_u;
        float v=input.max_v==0 ? float(input.height)/float(h) : input.max_v;
        range(u,1.f/float(w),1.f,"max_u"); range(v,1.f/float(h),1.f,"max_v");
        gl.BindSampler(0,sampler);
        const bool direct=input.width==width && input.height==height &&
            u==float(input.width)/float(w) && v==float(input.height)/float(h);
        return {{{u,v}},direct};
    }
    void input_uniforms(Program& p,const mp4gpu_input& input,const InputSampling& sampling) {
        p.use(); p.i("input_texture",0); p.f2("source_max_uv",sampling.uv[0],sampling.uv[1]);
        p.i("direct_sample",sampling.direct);
        p.i("input_premultiplied",input.premultiplied); p.i("flip_y",input.flip_y);
    }
    void process(const mp4gpu_input& input,const mp4gpu_controls& c,mp4gpu_frame& frame,
                 GLuint destination=0,bool presentOutput=true) {
        iso::kernels::Startup first("mpeg4_first_submission",!has_frame);
        check_controls(c);
        require(presentOutput||productionProfile,"Only the private production path can omit final conversion");
        require(frame.struct_size==sizeof(frame),"frame struct_size mismatch");
        require(frame_index<static_cast<uint64_t>(std::numeric_limits<int32_t>::max()),"reset required before signed frame counter wraps");
        mp4gpu::StateGuard guard(gl);
        const GLuint displayTarget=destination?destination:output;
        if(destination&&presentOutput) {
            require(destination!=input.texture,"output destination must not alias the borrowed input");
            require(gl.IsTexture(destination)!=GL_FALSE,"output destination is not a texture in this context");
            gl.ActiveTexture(GL_TEXTURE0);gl.BindTexture(GL_TEXTURE_2D,destination);
            GLint bound=0,targetWidth=0,targetHeight=0,format=0;
            gl.GetIntegerv(GL_TEXTURE_BINDING_2D,&bound);
            require(static_cast<GLuint>(bound)==destination,"output destination must have target GL_TEXTURE_2D");
            gl.GetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&targetWidth);
            gl.GetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&targetHeight);
            gl.GetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_INTERNAL_FORMAT,&format);
            require(targetWidth==width&&targetHeight==height&&format==GL_RGBA8,
                    "output destination must be RGBA8 at the visible engine size");
        }
        auto uv=bind_input(input);
        const bool epzs_changed=c.search_mode==4 && (!has_frame ||
            last_controls.search_mode!=4 || last_controls.me_range!=c.me_range ||
            last_controls.half_pixel!=c.half_pixel ||
            last_controls.epzs_predictors!=c.epzs_predictors ||
            (c.epzs_predictors==1 && last_controls.qscale!=c.qscale));
        const bool intra=!has_frame || c.refresh || epzs_changed;
        const uint64_t epzs_age_for_frame=epzs_changed?0:epzs_age;
        const int nr=c.no_rounding<0?(intra?0:1-last_no_rounding):c.no_rounding;
        bind(0,buffers[Records]); bind(1,buffers[Residuals]); bind(2,buffers[Vectors]);
        bind(3,clean(clean_index)); bind(4,clean(1-clean_index));
        bind(5,buffers[Current]); bind(6,buffers[Spatial]); bind(7,buffers[FDCT]);

        input_uniforms(ingest,input,uv);
        gl.DispatchCompute(static_cast<GLuint>((coded_width+31)/32),static_cast<GLuint>((coded_height+31)/32),1);
        storage_barrier();
        const GLuint iso_control=c.iso_control_buffer?c.iso_control_buffer:buffers[EPZS];
        if(c.iso_control_buffer) {
            gl.BindBuffer(GL_SHADER_STORAGE_BUFFER,c.iso_control_buffer);
            GLint64 size=0;gl.GetBufferParameteri64v(GL_SHADER_STORAGE_BUFFER,GL_BUFFER_SIZE,&size);
            require(size>=64+GLint64(macroblocks)*4,"ISO analysis control buffer is too small");
            require(c.search_mode==4 && c.epzs_predictors==1,"ISO selective refresh requires the native callback EPZS profile");
        }
        if(c.source_callback) {
            c.source_callback(c.source_user,buffers[Current],coded_width,coded_height);
            storage_barrier();
            bind(0,buffers[Records]);bind(1,buffers[Residuals]);bind(2,buffers[Vectors]);
            bind(3,clean(clean_index));bind(4,clean(1-clean_index));bind(5,buffers[Current]);
            bind(6,buffers[Spatial]);bind(7,buffers[FDCT]);
        }
        scheduler={};scheduler.struct_size=sizeof(scheduler);scheduler.lanes=epzs_lanes;
        scheduler.frame_id=frame_index;scheduler.intra=intra;
        if (c.search_mode==4) {
            bind(1,buffers[EPZS]);
            bind(2,iso_control);
            const bool guarded=c.epzs_schedule==0 && c.epzs_predictors==1;
            const bool wavefront=c.epzs_schedule==0 && c.epzs_predictors==0 &&
                ((c.me_range>=2 && c.me_range<=2046) || height<=2015);
            scheduler.mode=intra?MP4GPU_SCHEDULER_INTRA:
                guarded?MP4GPU_SCHEDULER_INDEPENDENT_GUARDED:
                wavefront?MP4GPU_SCHEDULER_WAVEFRONT:MP4GPU_SCHEDULER_RASTER;
            scheduler.dispatches=2; // Metadata setup and final history/clipping.
            if(guarded && !intra) {
                scheduler.guard_buffer=buffers[EPZS];
                scheduler.guard_byte_offset=uint64_t(130+24*macroblocks)*4;
            }
            epzs_state.use(); epzs_state.i("frame_id",static_cast<int>(frame_index));
            epzs_state.i("intra_frame",intra); epzs_state.i("no_rounding",nr);
            epzs_state.i("qscale",c.qscale); epzs_state.i("f_code",c.f_code);
            epzs_state.i("me_range",c.me_range); epzs_state.i("reset_history",epzs_changed);
            epzs_state.i("history_slot",static_cast<int>(epzs_age_for_frame%3));
            epzs_state.i("phase",0); epzs_state.i("wavefront",wavefront);
            dispatch((std::max(130,macroblocks)+63)/64); storage_barrier();
            if (!intra) {
                epzs.use(); epzs.i("me_range",c.me_range); epzs.i("half_pixel",c.half_pixel);
                epzs.i("predictor_mode",c.epzs_predictors);
                epzs.i("iso_refresh",c.iso_control_buffer?1:0);
                epzs.i("history_slot",static_cast<int>(epzs_age_for_frame%3));
                if (guarded) {
                    epzs.i("wavefront_rank",-2);
                    epzs.i("schedule_phase",1);dispatch(1);storage_barrier();
                    epzs.i("schedule_phase",2);dispatch(macroblocks);storage_barrier();
                    epzs.i("schedule_phase",3);dispatch(1);storage_barrier();
                    scheduler.search_workgroups=dispatched_group_count(macroblocks);
                    scheduler.dispatches+=3;
                } else if (wavefront) {
                    epzs.i("schedule_phase",0);
                    const int mb_height=coded_height/16;
                    const int ranks=mb_width+2*mb_height-2;
                    for (int rank=0;rank<ranks;++rank) {
                        epzs.i("wavefront_rank",rank);dispatch(mb_height);storage_barrier();
                    }
                    scheduler.search_workgroups=ranks*dispatched_group_count(mb_height);
                    scheduler.dispatches+=ranks;
                } else {
                    epzs.i("schedule_phase",0);
                    epzs.i("wavefront_rank",-1);dispatch(1);storage_barrier();
                    scheduler.search_workgroups=1;scheduler.dispatches+=1;
                }
            }
            epzs_state.use(); epzs_state.i("phase",1);
            dispatch((macroblocks+63)/64); storage_barrier();
            bind(1,buffers[Residuals]);
            bind(2,buffers[Vectors]);
        } else {
            motion.use(); motion.i("frame_id",static_cast<int>(frame_index));
            motion.i("intra_frame",intra); motion.i("no_rounding",nr); motion.i("qscale",c.qscale);
            motion.i("f_code",c.f_code); motion.i("search_mode",c.search_mode);
            motion.i("search_radius",c.search_radius); motion.i("half_pixel",c.half_pixel);
            motion.i2("fixed_mv",c.fixed_mv[0],c.fixed_mv[1]);
            dispatch(macroblocks); storage_barrier();
        }
        residual.use(); dispatch((macroblocks*384+255)/256); storage_barrier();
        skip_dct.use(); dispatch(macroblocks*6); storage_barrier();
        if(native_fdct) {
            bind(0,buffers[Spatial]); bind(1,buffers[FDCT]);
            fdct.use(); dispatch(macroblocks*6); storage_barrier();
            bind(0,buffers[Records]); bind(1,buffers[Residuals]);
        } else {
            fdct.use(); dispatch(macroblocks*6); storage_barrier();
        }
        quantize.use(); dispatch(macroblocks*6); storage_barrier();

        // Encoder reconstruction is deliberately independent of every glitch
        // control, including the number of mosh feedback passes.
        bind(6,iso_control);
        idct.use(); idct.i("iso_refresh",c.iso_control_buffer?1:0);
        if(reuse)idct.i("reuse_clean",0);
#if defined(ISO_METAL_CODECS) && defined(__APPLE__)
        if(countReuse)bind(7,buffers[EPZS]); // Metal validates even untaken uniform branches.
#endif
        idct.i("apply_mods",0); dispatch(macroblocks*6); storage_barrier();
        static const int32_t identity[4]={1,0,0,1};
        edit.use(); edit.i4("affine",identity); edit.i2("offset",0,0);
        dispatch((macroblocks*4+63)/64); storage_barrier();
        reconstruct.use(); dispatch(tile?macroblocks*6:(samples+255)/256); storage_barrier();
        const unsigned next_clean=1-clean_index;

        edit.use(); edit.i4("affine",c.affine); edit.i2("offset",c.offset[0],c.offset[1]);
        dispatch((macroblocks*4+63)/64); storage_barrier();
        if (c.motion_callback) {
            const mp4gpu_motion_frame motion_frame={
                sizeof(mp4gpu_motion_frame),buffers[Records],buffers[Vectors],
                width,height,coded_width,coded_height,mb_width,macroblocks,
                int(intra),c.f_code,nr,frame_index};
            c.motion_callback(c.motion_user,&motion_frame);
            storage_barrier();
            // A GPU callback may use the same indexed SSBO slots. Re-establish
            // every downstream input, preserving independent clean history.
            bind(0,buffers[Records]); bind(1,buffers[Residuals]); bind(2,buffers[Vectors]);
            bind(5,buffers[Current]); bind(6,buffers[Spatial]); bind(7,buffers[FDCT]);
            gl.ActiveTexture(GL_TEXTURE0); gl.BindTexture(GL_TEXTURE_2D,input.texture);
            gl.BindSampler(0,sampler);
        }
        // Keep analysis, encoding and routed edits live during Freeze All.
        // Only the edited decoder selects the captured predictive descriptor.
        if(intra||c.replay_mode==MP4GPU_REPLAY_CLEAR||c.replay_mode==MP4GPU_REPLAY_CAPTURE)replay_valid=false;
        const bool replayed=!intra&&c.replay_mode==MP4GPU_REPLAY_REPLAY&&replay_valid;
        if(!intra&&(c.replay_mode==MP4GPU_REPLAY_CAPTURE||
            (c.replay_mode==MP4GPU_REPLAY_REPLAY&&!replay_valid)))capture_replay(nr);
        const bool replay=!intra&&replay_valid&&
            (c.replay_mode==MP4GPU_REPLAY_CAPTURE||c.replay_mode==MP4GPU_REPLAY_REPLAY);
        bind(0,replay?replay_buffers[0]:buffers[Records]);
        bind(1,buffers[Residuals]);bind(2,replay?replay_buffers[1]:buffers[Vectors]);
        bind(6,iso_control);
        idct.use(); idct.i("apply_mods",1); idct.f("ac_gain",c.ac_gain);
        idct.f("residual_luma",c.residual_amount*c.luma_residual);
        idct.f("residual_chroma",c.residual_amount*c.color_residual);
        if(reuse){
            // The just-completed encoder dispatch writes every residual. The
            // identity and vector edit kernels do not write coefficients or
            // residuals. Never infer this property for a user callback.
            const bool safe=!c.motion_callback ||
                (verifiedMotion==c.motion_callback && verifiedOwner==c.motion_user);
            const bool live=c.replay_mode==MP4GPU_REPLAY_LIVE||c.replay_mode==MP4GPU_REPLAY_CLEAR;
            idct.i("reuse_clean",safe&&live&&!replay);
            if(countReuse){
                bind(7,buffers[EPZS]);
                idct.i("count_base",130+24*macroblocks);
            }
        }
        idct.f("iso_residual_total",c.residual_amount);
        idct.f("iso_luma_gain",c.luma_residual);idct.f("iso_color_gain",c.color_residual);
        dispatch(macroblocks*6); storage_barrier();
        unsigned next_mosh=mosh_index;
        for (int pass=0;pass<c.passes;++pass) {
            bind(3,mosh(next_mosh)); bind(4,mosh(1-next_mosh));
            reconstruct.use(); dispatch(tile?macroblocks*6:(samples+255)/256); storage_barrier();
            next_mosh=1-next_mosh;
        }
        if(feedback_callback) {
            feedback_callback(feedback_user,buffers[Current],mosh(next_mosh),
                              replay?replay_buffers[0]:buffers[Records],coded_width,coded_height);
            storage_barrier();
            bind(4,mosh(next_mosh));
        }
        // Select the opaque/full conversion only under the plugin's exact
        // fixed values. Preserve generic alpha/blend behavior for other callers.
        if(presentOutput) {
            auto& displayProgram=productionProfile&&c.source_alpha==0&&c.mosh_amount==1.0f?opaqueDisplay:display;
            input_uniforms(displayProgram,input,uv);
            displayProgram.i("source_alpha",c.source_alpha); displayProgram.f("mosh_amount",c.mosh_amount);
            gl.BindImageTexture(0,displayTarget,0,GL_FALSE,0,GL_WRITE_ONLY,GL_RGBA8);
            gl.DispatchCompute(static_cast<GLuint>((width+15)/16),static_cast<GLuint>((height+15)/16),1);
        }
        // Preserve publication and every reference/frame transition even when
        // the FFGL wrapper displays captured input for this inactive frame.
        gl.MemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT|GL_TEXTURE_FETCH_BARRIER_BIT|GL_FRAMEBUFFER_BARRIER_BIT);
        frame.texture=presentOutput?displayTarget:0; frame.width=width; frame.height=height; frame.frame_id=frame_index;
        frame.intra=intra; frame.no_rounding=replay?replay_no_rounding:nr; frame.passes=c.passes;
        frame.replayed=replayed;frame.replay_valid=replay_valid;
        clean_index=next_clean; mosh_index=next_mosh;
        ++frame_index; last_no_rounding=nr; has_frame=true; last_controls=c;
        if(c.search_mode==4)epzs_age=epzs_age_for_frame+1;
    }
    void draw(uint32_t framebuffer,int x,int y,int w,int h,int flip) {
        require(has_frame,"process a frame before presenting output");
        require(w>0 && h>0,"presentation viewport must be positive");
        range(flip,0,1,"presentation flip_y");
        require(framebuffer==0 || gl.IsFramebuffer(framebuffer),"presentation framebuffer does not exist in the current context");
        mp4gpu::StateGuard guard(gl);
        gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER,framebuffer);
        require(gl.CheckFramebufferStatus(GL_DRAW_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE,
                "presentation draw framebuffer is incomplete");
        GLint draw_buffer=0,max_draw_buffers=0;
        gl.GetIntegerv(GL_DRAW_BUFFER0,&draw_buffer);
        require(draw_buffer!=GL_NONE,"presentation requires an active color output at draw buffer zero");
        gl.GetIntegerv(GL_MAX_DRAW_BUFFERS,&max_draw_buffers);
        for (GLint i=1;i<max_draw_buffers;++i) {
            GLint other=0; gl.GetIntegerv(GL_DRAW_BUFFER0+i,&other);
            require(other==GL_NONE,"presentation requires a single active color output; use the texture with an MRT-aware compositor");
        }
        if (framebuffer) {
            if (draw_buffer>=GL_COLOR_ATTACHMENT0 && draw_buffer<=GL_COLOR_ATTACHMENT31) {
                GLint object_type=0,object_name=0;
                gl.GetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER,draw_buffer,GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE,&object_type);
                gl.GetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER,draw_buffer,GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME,&object_name);
                require(object_type!=GL_TEXTURE || static_cast<GLuint>(object_name)!=output,
                        "presentation target must not alias the output texture");
            }
        }
        gl.ViewportIndexedf(0,static_cast<GLfloat>(x),static_cast<GLfloat>(y),static_cast<GLfloat>(w),static_cast<GLfloat>(h));
        gl.Disablei(GL_BLEND,0); gl.Disablei(GL_SCISSOR_TEST,0);
        for (GLenum cap:mp4gpu::StateGuard::enables) gl.Disable(cap);
        for (std::size_t i=0;i<guard.clip_distances.size();++i) gl.Disable(GL_CLIP_DISTANCE0+static_cast<GLenum>(i));
        gl.ColorMaski(0,GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE); gl.PolygonMode(GL_FRONT_AND_BACK,GL_FILL);
        if (gl.has_clip_control) gl.ClipControl(GL_LOWER_LEFT,GL_NEGATIVE_ONE_TO_ONE);
        gl.ActiveTexture(GL_TEXTURE0); gl.BindTexture(GL_TEXTURE_2D,output); gl.BindSampler(0,sampler);
        gl.BindVertexArray(vao); present.use(); present.i("source",0); present.i("flip_y",flip);
        gl.DrawArrays(GL_TRIANGLES,0,3);
    }
};

namespace {
template<class F> int status(mp4gpu_context* context,F&& operation) noexcept {
    if (!context) return MP4GPU_INVALID_ARGUMENT;
    try { context->error.clear(); operation(); return MP4GPU_OK; }
    catch (const Unsupported& e) { context->error=e.what(); return MP4GPU_UNSUPPORTED; }
    catch (const std::invalid_argument& e) { context->error=e.what(); return MP4GPU_INVALID_ARGUMENT; }
    catch (const std::exception& e) { context->error=e.what(); return MP4GPU_FAILURE; }
    catch (...) { context->error="unknown native failure"; return MP4GPU_FAILURE; }
}
}

extern "C" {
uint32_t mp4gpu_abi_version(void) { return MP4GPU_ABI_VERSION; }
void mp4gpu_default_config(mp4gpu_config* config) {
    if (!config) return;
    *config={}; config->struct_size=sizeof(*config); config->abi_version=MP4GPU_ABI_VERSION;
    config->width=640; config->height=360;
}
void mp4gpu_default_input(mp4gpu_input* input) {
    if (!input) return;
    *input={}; input->struct_size=sizeof(*input); input->premultiplied=1;
}
void mp4gpu_default_controls(mp4gpu_controls* controls) {
    if (!controls) return;
    *controls={}; controls->struct_size=sizeof(*controls);
    controls->qscale=8; controls->f_code=6; controls->search_mode=4; controls->search_radius=4;
    controls->half_pixel=1; controls->no_rounding=-1;
    controls->affine[0]=controls->affine[3]=1;
    controls->residual_amount=controls->luma_residual=controls->color_residual=controls->ac_gain=1.f;
    controls->passes=1; controls->mosh_amount=1.f; controls->source_alpha=1;
}
static mp4gpu_context* create_context(const mp4gpu_config* config,char* error,size_t error_size,
                                     bool productionProfile) {
    error_copy(error,error_size,"");
    try {
        require(config,"config is required");
        require(config->struct_size==sizeof(*config),"config struct_size mismatch");
        require(config->abi_version==MP4GPU_ABI_VERSION,"ABI version mismatch");
        range(config->native_fdct,0,1,"native_fdct");
        range(config->native_idct,0,1,"native_idct");
        range(config->native_sad,0,1,"native_sad");
        range(config->native_quantizer,0,1,"native_quantizer");
        range(config->native_mc,0,1,"native_mc");
        require(config->epzs_lanes==0 || config->epzs_lanes==32 || config->epzs_lanes==64,
                "epzs_lanes must be 0 (default), 32 or 64");
        range(config->width,2,8192,"engine width"); range(config->height,2,8192,"engine height");
        require(!(config->width&1) && !(config->height&1),"engine dimensions must be even for YUV420P");
        std::unique_ptr<mp4gpu_context> context(new mp4gpu_context);
        context->productionProfile=productionProfile;
        context->gl.load(config->get_proc_address,config->resolver_user);
        context->initialize(*config);
        return context.release();
    } catch (const std::exception& e) { error_copy(error,error_size,e.what()); }
    catch (...) { error_copy(error,error_size,"unknown native creation failure"); }
    return nullptr;
}
mp4gpu_context* mp4gpu_create(const mp4gpu_config* config,char* error,size_t error_size) {
    return create_context(config,error,error_size,false);
}
mp4gpu_context* mp4gpu_create_production(const mp4gpu_config* config,char* error,size_t error_size) {
    return create_context(config,error,error_size,true);
}
int mp4gpu_process(mp4gpu_context* context,const mp4gpu_input* input,
                  const mp4gpu_controls* controls,mp4gpu_frame* frame) {
    return status(context,[&]{ require(input && controls && frame,"input, controls, and frame are required"); context->process(*input,*controls,*frame); });
}
int mp4gpu_process_to_texture(mp4gpu_context* context,const mp4gpu_input* input,
                             const mp4gpu_controls* controls,mp4gpu_frame* frame,
                             uint32_t destination,bool presentOutput) {
    return status(context,[&]{ require(input && controls && frame,"input, controls, and frame are required"); context->process(*input,*controls,*frame,destination,presentOutput); });
}
unsigned mp4gpu_windows_kernels(const mp4gpu_context* context) {
    return context ? unsigned(context->tile) | (unsigned(context->reuse)<<1) : 0u;
}
void mp4gpu_trust_vector_editor(mp4gpu_context* context,mp4gpu_motion_callback fn,void* owner){
    if(context && context->productionProfile){context->verifiedMotion=fn;context->verifiedOwner=owner;}
}
int mp4gpu_set_feedback_callback(mp4gpu_context* context,mp4gpu_feedback_callback callback,void* user) {
    return status(context,[&]{context->feedback_callback=callback;context->feedback_user=user;});
}
int mp4gpu_present(mp4gpu_context* context,uint32_t fbo,int32_t x,int32_t y,int32_t w,int32_t h,int32_t flip) {
    return status(context,[&]{ context->draw(fbo,x,y,w,h,flip); });
}
int mp4gpu_reset(mp4gpu_context* context) {
    return status(context,[&]{ mp4gpu::StateGuard guard(context->gl); context->clear_history(); });
}
void mp4gpu_destroy(mp4gpu_context* context) {
    // Deletion invalidates the returned texture; the caller must no longer bind
    // owned objects. Other state is unaffected by deleting unbound GL objects.
    delete context;
}
const char* mp4gpu_last_error(const mp4gpu_context* context) { return context?context->error.c_str():"null native context"; }
const char* mp4gpu_renderer(const mp4gpu_context* context) { return context?context->renderer.c_str():""; }
uint64_t mp4gpu_allocated_bytes(const mp4gpu_context* context) { return context?context->allocated_bytes:0; }
int mp4gpu_get_scheduler_info(mp4gpu_context* context,mp4gpu_scheduler_info* info) {
    return status(context,[&]{
        require(info && info->struct_size==sizeof(*info),"scheduler info struct_size mismatch");
        *info=context->scheduler;
    });
}
}
