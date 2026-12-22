// SPDX-License-Identifier: LGPL-2.1-or-later
#include "LiveMpeg2Pipeline.hpp"
#include "EmbeddedMpeg2Shaders.hpp"
#include "NativeQuantizerTable.hpp"
#include "../windows/Candidates.hpp"
#include "../GpuOptimizationLog.hpp"
#if defined(ISO_METAL_CODECS) && defined(__APPLE__)
#include "../metal/MetalReconstruction.hpp"
#endif
#if (defined(_WIN32) || defined(ISO_TEST_WINDOWS_GL_SHADERS)) && !defined(ISO_METAL_CODECS)
#include "EmbeddedWindowsMpeg2Shaders.hpp"
#endif
#include "../GpuScheduler.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(_WIN32)
#define FFG_GL_CALL __stdcall
#else
#define FFG_GL_CALL
#endif

namespace ffglitch_shader {
namespace {
using Enum=std::uint32_t;
using UInt=std::uint32_t;
using Int=std::int32_t;
using Int64=std::int64_t;
using Size=std::intptr_t;
using Bool=std::uint8_t;
constexpr Enum SSBO=0x90D2, TEXTURE_2D=0x0DE1, TEXTURE0=0x84C0, RGBA8=0x8058;
constexpr Enum ALL_BARRIERS=0xFFFFFFFFu;

#define FFG_GL_FUNCTIONS(X) \
 X(Enum,GetError,()) \
 X(const unsigned char*,GetString,(Enum)) \
 X(void,GetIntegerv,(Enum,Int*)) \
 X(void,GetIntegeri_v,(Enum,UInt,Int*)) \
 X(void,GetInteger64v,(Enum,Int64*)) \
 X(void,GetInteger64i_v,(Enum,UInt,Int64*)) \
 X(void,GetTexLevelParameteriv,(Enum,Int,Enum,Int*)) \
 X(void,GetTexParameteriv,(Enum,Enum,Int*)) \
 X(Bool,IsTexture,(UInt)) \
 X(Bool,IsBuffer,(UInt)) \
 X(void,GetBufferParameteri64v,(Enum,Enum,Int64*)) \
 X(void,UseProgram,(UInt)) \
 X(void,ActiveTexture,(Enum)) \
 X(void,BindTexture,(Enum,UInt)) \
 X(void,BindSampler,(UInt,UInt)) \
 X(void,BindBufferRange,(Enum,UInt,UInt,Size,Size)) \
 X(void,BindBufferBase,(Enum,UInt,UInt)) \
 X(void,BindBuffer,(Enum,UInt)) \
 X(void,BindImageTexture,(UInt,UInt,Int,Bool,Int,Enum,Enum)) \
 X(void,GenBuffers,(Int,UInt*)) \
 X(void,BufferData,(Enum,Size,const void*,Enum)) \
 X(void,ClearBufferData,(Enum,Enum,Enum,Enum,const void*)) \
 X(void,DeleteBuffers,(Int,const UInt*)) \
 X(void,GenSamplers,(Int,UInt*)) \
 X(void,SamplerParameteri,(UInt,Enum,Int)) \
 X(void,DeleteSamplers,(Int,const UInt*)) \
 X(UInt,CreateShader,(Enum)) \
 X(void,ShaderSource,(UInt,Int,const char* const*,const Int*)) \
 X(void,CompileShader,(UInt)) \
 X(void,GetShaderiv,(UInt,Enum,Int*)) \
 X(void,GetShaderInfoLog,(UInt,Int,Int*,char*)) \
 X(void,DeleteShader,(UInt)) \
 X(UInt,CreateProgram,()) \
 X(void,AttachShader,(UInt,UInt)) \
 X(void,LinkProgram,(UInt)) \
 X(void,GetProgramiv,(UInt,Enum,Int*)) \
 X(void,GetProgramInfoLog,(UInt,Int,Int*,char*)) \
 X(void,DeleteProgram,(UInt)) \
 X(Int,GetUniformLocation,(UInt,const char*)) \
 X(void,Uniform1i,(Int,Int)) \
 X(void,Uniform1f,(Int,float)) \
 X(void,Uniform2i,(Int,Int,Int)) \
 X(void,Uniform4i,(Int,Int,Int,Int,Int)) \
 X(void,DispatchCompute,(UInt,UInt,UInt)) \
 X(void,MemoryBarrier,(Enum))

struct GL {
#define DECLARE(ret,name,args) using name##Function=ret (FFG_GL_CALL*) args; name##Function name=nullptr;
    FFG_GL_FUNCTIONS(DECLARE)
#undef DECLARE
    using ObjectLabelFunction=void (FFG_GL_CALL*)(Enum,UInt,Int,const char*);
    ObjectLabelFunction ObjectLabel=nullptr; // optional Windows diagnostic metadata
    GL(ProcAddress loader,void* user) {
        if(!loader)throw std::invalid_argument("OpenGL procedure loader is null.");
#define LOAD(ret,name,args) name=reinterpret_cast<name##Function>(loader("gl" #name,user)); \
        if(!name)throw std::runtime_error("Missing OpenGL function gl" #name ".");
        FFG_GL_FUNCTIONS(LOAD)
#undef LOAD
#if (defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)) && !defined(ISO_METAL_CODECS)
        ObjectLabel=reinterpret_cast<ObjectLabelFunction>(loader("glObjectLabel",user));
#endif
    }
    void check(const char* operation) const {
        const auto error=GetError();
        if(error) {
            std::ostringstream text;text<<operation<<": OpenGL error 0x"<<std::hex<<error;
            throw std::runtime_error(text.str());
        }
    }
    Int integer(Enum token) const {Int v=0;GetIntegerv(token,&v);return v;}
    Int indexed(Enum token,UInt i) const {Int v=0;GetIntegeri_v(token,i,&v);return v;}
    Int64 indexed64(Enum token,UInt i) const {Int64 v=0;GetInteger64i_v(token,i,&v);return v;}
};

struct ComputeState {
    struct Binding {UInt name;Int64 start,size;};
    GL& g;
    UInt program,activeTexture,texture,sampler,genericBuffer;
    std::array<Binding,8> buffers{};
    std::array<Int,6> image{};
    bool active=false;
    explicit ComputeState(GL& gl):g(gl) {
        program=UInt(g.integer(0x8B8D));activeTexture=UInt(g.integer(0x84E0));
        g.ActiveTexture(TEXTURE0);texture=UInt(g.integer(0x8069));sampler=UInt(g.indexed(0x8919,0));
        g.ActiveTexture(activeTexture);genericBuffer=UInt(g.integer(0x90D3));
        for(UInt i=0;i<buffers.size();i++)
            buffers[i]={UInt(g.indexed(0x90D3,i)),g.indexed64(0x90D4,i),g.indexed64(0x90D5,i)};
        constexpr Enum tokens[]={0x8F3A,0x8F3B,0x8F3C,0x8F3D,0x8F3E,0x906E};
        for(unsigned i=0;i<image.size();i++)image[i]=g.indexed(tokens[i],0);
        g.check("capture compute host state");active=true;
    }
    void restoreUnchecked() noexcept {
        if(!active)return;
        active=false;
        g.UseProgram(program);g.ActiveTexture(TEXTURE0);g.BindTexture(TEXTURE_2D,texture);
        g.BindSampler(0,sampler);g.ActiveTexture(activeTexture);
        for(UInt i=0;i<buffers.size();i++) {
            const auto& b=buffers[i];
            if(b.name&&b.size)g.BindBufferRange(SSBO,i,b.name,Size(b.start),Size(b.size));
            else g.BindBufferBase(SSBO,i,b.name);
        }
        g.BindBuffer(SSBO,genericBuffer);
        g.BindImageTexture(0,UInt(image[0]),image[1],Bool(image[2]),image[3],Enum(image[4]),Enum(image[5]));
    }
    void restore() {restoreUnchecked();g.check("restore compute host state");}
    ~ComputeState() {restoreUnchecked();}
};

struct Buffer {UInt name=0;std::uint64_t bytes=0;};
struct Program {UInt name=0;std::unordered_map<std::string,Int> uniforms;};

void checkDimensions(int width,int height) {
    if(width<2||height<2||width>8192||height>8192||width%2||height%2)
        throw std::invalid_argument("Live YUV420 requires even visible dimensions in 2..8192.");
}
void checkConfig(const Config& c) {
    if(c.qscale<1||c.qscale>31)throw std::invalid_argument("qscale must be in 1..31.");
    if(c.searchRadius<0||c.searchRadius>32)throw std::invalid_argument("search radius must be in 0..32.");
    if(c.motionEstimation!=MotionEstimation::EPZS&&c.motionEstimation!=MotionEstimation::SAD)
        throw std::invalid_argument("Unknown motion estimation mode.");
    if(c.motionRange<0||c.motionRange>4096)throw std::invalid_argument("motion range must be in 0..4096 half-pixels.");
    if(c.epzsLanes!=32&&c.epzsLanes!=64)throw std::invalid_argument("EPZS lanes must be 32 or 64.");
}
void checkParameters(const Parameters& p) {
    if(p.mv_den<1||p.mv_den>65536||p.ac_den<1||p.ac_den>65536)
        throw std::invalid_argument("Scaling denominators must be in 1..65536.");
    if(p.mv_num < -1024||p.mv_num>1024||p.ac_num < -1024||p.ac_num>1024)
        throw std::invalid_argument("Scaling numerators must be in -1024..1024.");
    if(p.mv_x < -65536||p.mv_x>65536||p.mv_y < -65536||p.mv_y>65536||p.dc_offset < -65536||p.dc_offset>65536)
        throw std::invalid_argument("Offsets must be in -65536..65536.");
    if(p.qscale_offset < -31||p.qscale_offset>31)
        throw std::invalid_argument("qscale_offset must be in -31..31.");
    if(p.passes<1||p.passes>4)
        throw std::invalid_argument("passes must be in 1..4.");
}

float finiteGain(float value,float high) noexcept {
    return std::isfinite(value)?std::clamp(value,0.0f,high):1.0f;
}

constexpr std::array<Int,64> intraMatrix={
    8,16,19,22,26,27,29,34,16,16,22,24,27,29,34,37,
    19,22,26,27,29,34,34,38,22,22,26,27,29,34,37,40,
    22,26,27,29,32,35,40,48,26,27,29,32,35,40,48,58,
    26,27,29,34,38,46,56,69,27,29,35,38,46,56,69,83};

} // namespace

struct LiveMpeg2Pipeline::Impl {
    GL gl;
    Config config;
    std::unordered_map<std::string,Program> programs;
    std::unordered_map<std::string,Buffer> buffers;
    std::array<Buffer,2> encoder{},decoder{};
    UInt sampler=0;
    int w=0,h=0,cw=0,ch=0,mbCount=0,blockCount=0,pixelCount=0,latest=-1,latestDecoder=-1;
    std::array<Int,3> maxGroups{};
    Int64 maxStorage=0;
    std::uint64_t frames=0,allocated=0;
    bool replayValid=false;
    bool productionProfile=false;
    bool compact=false,tiled=false,combinedSkip=false,inputTile=false;
    bool parallelInverse[2]={false,false},serialStream[2]={false,false},exactInverseGrid=false;
    bool fuseInverse=false;
    int inverseLanes=0;
    static constexpr const char* inverseKey(int i) {
        return i ? "MPEG-2 decoder inverse" : "MPEG-2 encoder inverse";
    }
    void selectCandidates(const std::string& directory) {
        using iso::GpuOptimizationLog;
#if (defined(_WIN32) || defined(ISO_TEST_WINDOWS_GL_SHADERS)) && !defined(ISO_METAL_CODECS)
        using iso::kernels::requested;
        auto attempt=[&](const char* feature,const char* name,const std::string& text) {
            try {
                compileProgram(directory,name,0,text.c_str());
                std::fprintf(stderr,"ISO_KERNEL selected=%s\n",name);
                return true;
            } catch(const std::exception& e){
                GpuOptimizationLog::reject(feature,name,e.what());
                iso::kernels::rejected=true;std::fprintf(stderr,"ISO_KERNEL rejected=%s fallback=reference reason=%s\n",name,e.what());
                return false;
            }
        };
        const bool defaults=iso::kernels::releaseDefaults(productionProfile);
        using iso::kernels::enabled;
        compact=productionProfile && enabled("ISO_GL_MPEG2_COMPACT",defaults);
        if(enabled("ISO_GL_TILE",defaults))tiled=attempt("MPEG-2 reconstruction","reconstruct_tile",iso::kernels::tile2);
        if(enabled("ISO_GL_MPEG2_SKIP",defaults))combinedSkip=attempt("MPEG-2 residual skip","residual_skip",iso::kernels::residualSkip);
        const char* overrideMode=std::getenv("ISO_GL_MPEG2_INVERSE");
        const std::string mode=overrideMode && *overrideMode ? overrideMode :
            (defaults?"fused32":"reference");
        const int lanes=(mode=="32"||mode=="fused32")?32:
                        (mode=="64"||mode=="fused64")?64:0;
        inverseLanes=lanes;
        fuseInverse=mode=="fused32"||mode=="fused64";
        for(int i=0;i<2 && lanes;i++){
            if(requested("ISO_GL_INVERSE_PASS",i?"encoder":"decoder"))continue;
            const std::string name=std::string(i?"edit":"encoder")+"_inverse"+(fuseInverse?"_idct":"");
            parallelInverse[i]=attempt(inverseKey(i),name.c_str(),iso::kernels::inverse(i!=0,productionProfile,lanes,fuseInverse));
        }
        for(int i=0;i<2;++i) {
            if(!lanes && mode!="reference")
                GpuOptimizationLog::reject(inverseKey(i),"override","unknown ISO_GL_MPEG2_INVERSE");
            GpuOptimizationLog::select(inverseKey(i),parallelInverse[i]?mode.c_str():"reference");
        }
        GpuOptimizationLog::select("MPEG-2 residual skip",combinedSkip?"integrated":"separate");
        std::fprintf(stderr,"ISO_MPEG2 inverse_lanes=%d encoder=%d decoder=%d fused=%d tile=%d residual_skip=%d compact=%d\n",
            lanes,parallelInverse[0],parallelInverse[1],fuseInverse,tiled,combinedSkip,compact);
#elif defined(ISO_METAL_CODECS) && defined(__APPLE__)
        using iso::metal::experiment;
        auto attempt=[&](const char* feature,const char* program,const std::string& key) {
            try {
                compileProgram(directory,program,0,iso::metal::variantSource(key.c_str()));
                return true;
            } catch(const std::exception& e) {
                GpuOptimizationLog::reject(feature,key.c_str(),e.what());
                std::fprintf(stderr,"ISO_VARIANT rejected=%s error=%s\n",key.c_str(),e.what());
                return false;
            }
        };
        compact=productionProfile && experiment("ISO_METAL_MPEG2_COMPACT")=="1";
        tiled=iso::metal::prepareTile(iso::metal::reconstructionMode(productionProfile),
            "MPEG-2 reconstruction","tile2",[&](const char* key) {
                compileProgram(directory,"reconstruct_tile",0,iso::metal::variantSource(key));
            });
        inputTile=experiment("ISO_METAL_MPEG2_INPUT")=="1" && attempt("MPEG-2 input","input_tile","input2")
            && (!productionProfile || attempt("MPEG-2 input","input_tile_opaque","input2_opaque"));

        // The integrated kernel consumes one complete 8x8 block per workgroup.
        // Both originals are already linked. Skip and inverse selection are independent.
        const auto skip=experiment("ISO_METAL_MPEG2_SKIP","0",iso::metal::mpeg2SkipDefault(productionProfile));
        if(skip=="1")
            combinedSkip=attempt("MPEG-2 residual skip","residual_skip","residual_skip");
        else if(skip!="0" && skip!="reference")
            GpuOptimizationLog::reject("MPEG-2 residual skip","override","unknown ISO_METAL_MPEG2_SKIP");
        GpuOptimizationLog::select("MPEG-2 residual skip",combinedSkip?"integrated":"separate");

        auto width=experiment("ISO_METAL_MPEG2_INVERSE","32",iso::metal::mpeg2InverseDefault(productionProfile));
        const auto pass=experiment("ISO_METAL_INVERSE_PASS","both","both");
        // Fused kernels embed the native transform. Preserve scalar diagnostics.
        if(width=="fused32" && !config.nativeIdct)width="32";
        exactInverseGrid=experiment("ISO_METAL_INVERSE_GRID","padded")=="exact";
        std::string selected[2],mode[2];
        auto install=[&](int i,const std::string& requested) {
            const std::string prefix=i?"edit":"encoder";
            const bool fused=requested=="fused32";
            const auto label=prefix+(fused?"_inverse_idct":"_inverse");
            const auto key=prefix+(fused?"_":"")+requested+(i && productionProfile?"_lean":"");
            const bool ok=attempt(inverseKey(i),label.c_str(),key);
            selected[i]=ok?key:"reference";
            mode[i]=ok?requested:"reference";
            return ok;
        };
        if((width=="fused32" || width=="32") && (pass=="both" || pass=="reference")){
            // Never mix one successful fused kernel with a failed partner.
            const auto accepted=iso::metal::selectInversePair(width,[&](int i,const std::string& trial) {
                if(mode[i]=="fused32")
                    GpuOptimizationLog::reject(inverseKey(i),"fused32","paired inverse stage rejected");
                return install(i,trial);
            });
            if(accepted!=width)
                std::fprintf(stderr,"ISO_VARIANT rejected=mpeg2_both_%s fallback=%s\n",width.c_str(),accepted.c_str());
            if(accepted=="reference"){
                for(int i=0;i<2;++i){
                    if(mode[i]=="32")
                        GpuOptimizationLog::reject(inverseKey(i),"32","paired inverse stage rejected");
                    selected[i]=mode[i]="reference";
                }
            }
        } else if(width=="32" || width=="fused32" || width=="64" || width=="stream" || width=="simd"){
            for(int i=0;i<2;++i){
                if(pass!="reference" && pass!="both" && pass!=(i?"decoder":"encoder"))continue;
                if(!install(i,width) && (width=="simd" || width=="fused32"))install(i,"32");
            }
        } else if(width!="reference"){
            for(int i=0;i<2;++i)
                GpuOptimizationLog::reject(inverseKey(i),"override","unknown ISO_METAL_MPEG2_INVERSE");
        }
        for(int i=0;i<2;++i){
            if(mode[i].empty())mode[i]="reference";
            serialStream[i]=mode[i]=="stream";
            parallelInverse[i]=mode[i]!="reference" && !serialStream[i];
            if(mode[i]!="reference")inverseLanes=mode[i]=="64"?64:serialStream[i]?1:32;
            if(mode[i]=="fused32")fuseInverse=true;
            GpuOptimizationLog::select(inverseKey(i),mode[i].c_str());
            if(!selected[i].empty())
                std::fprintf(stderr,"ISO_INVERSE pass=%s program=%s grid=%s\n",i?"decoder":"encoder",
                    selected[i].c_str(),parallelInverse[i] && exactInverseGrid?"exact":"padded");
        }
        GpuOptimizationLog::select("MPEG-2 input",inputTile?"tiled":"reference");
        std::fprintf(stderr,"ISO_VARIANT codec=2 inverse=%d encoder=%d decoder=%d tile=%d compact=%d input=%d fused=%d residual_skip=%d\n",
            inverseLanes,parallelInverse[0],parallelInverse[1],tiled,compact,inputTile,fuseInverse,combinedSkip);
#else
        (void)directory;
#endif
        GpuOptimizationLog::select("MPEG-2 reconstruction",tiled?"tiled":"reference");
        GpuOptimizationLog::select("MPEG-2 allocation",compact?"compact":"standard");
    }

    std::string renderer;
    bool quantizerTableRequested=false,quantizerTableProgram=false,quantizerTableAvailable=false;
    bool fusedRequested=false;
    std::string quantizerStatus="reference";
    std::string loggedQuantizerStatus;
    bool useQuantizerTable() const noexcept {
        return quantizerTableAvailable && config.nativeQuantizer && (!fusedRequested || config.nativeFdct);
    }
    bool useFused() const noexcept {
        return fusedRequested && useQuantizerTable();
    }
    std::string selectedQuantizerStatus() const {
        if(quantizerTableAvailable && !useQuantizerTable())return "reference (scalar numeric profile)";
        return quantizerStatus;
    }
    void logQuantizerStatus() {
#if defined(_WIN32) || defined(ISO_TEST_WINDOWS_GL_SHADERS) || defined(ISO_METAL_CODECS)
        const char* status=quantizerTableAvailable && !useQuantizerTable()?
            "reference (scalar numeric profile)":quantizerStatus.c_str();
        if(loggedQuantizerStatus!=status) {
            constexpr const char* key="MPEG-2 forward quantizer";
            if(quantizerStatus.find("reference fallback: ")==0)
                iso::GpuOptimizationLog::reject(key,fusedRequested?"fused":quantizerTableRequested?"table":"override",
                    quantizerStatus.c_str()+std::strlen("reference fallback: "));
            iso::GpuOptimizationLog::select(key,useFused()?"fused FDCT + quantizer":useQuantizerTable()?"table":"reference");
            std::fprintf(stderr,"ISO_QUANTIZER selected=%s requested=%s status=%s\n",
                useFused()?"fused":useQuantizerTable()?"table":"reference",
                fusedRequested?"fused":quantizerTableRequested?"table":"reference",status);
            loggedQuantizerStatus=status;
        }
#endif
    }

    const char* epzsProgramName(int lanes) const noexcept {
        return productionProfile?(lanes==32?"epzs_motion_lean":"epzs_motion_lean_64"):
                                 (lanes==32?"epzs_motion":"epzs_motion_64");
    }
    Impl(ProcAddress loader,void* user,const std::string& directory,int width,int height,const Config& c,
         ProductionProfile profile):gl(loader,user),config(c),productionProfile(profile==ProductionProfile::OpaquePlugin) {
        checkDimensions(width,height);checkConfig(c);
#if !defined(ISO_METAL_CODECS)
        const auto major=gl.integer(0x821B),minor=gl.integer(0x821C);
        if(major<4||(major==4&&minor<3))throw std::runtime_error("OpenGL 4.3 or later is required.");
#endif
        const auto* r=gl.GetString(0x1F01);
        if(!r)throw std::runtime_error("A current OpenGL context is required.");
        renderer=reinterpret_cast<const char*>(r);
        ComputeState state(gl);
        try {
            for(UInt i=0;i<3;i++)gl.GetIntegeri_v(0x91BE,i,&maxGroups[i]);
            gl.GetInteger64v(0x90DE,&maxStorage);
            if(*std::min_element(maxGroups.begin(),maxGroups.end())<=0||maxStorage<=0)
                throw std::runtime_error("OpenGL returned invalid compute/storage limits.");
            for(const char* name:{"rgba_to_yuv","motion_search","prepare_motion","residual","encoder_skip","forward_dct","fdct_sse2","quantize",
                                  "encoder_dequant","edit_dequant","simple_idct","idct_simd","edit_motion","reconstruct","yuv_to_rgba","copy_words"})
                createProgram(directory,productionProfile&&std::strcmp(name,"edit_dequant")==0?"edit_dequant_lean":name);
#if defined(_WIN32) || defined(ISO_TEST_WINDOWS_GL_SHADERS) || defined(ISO_METAL_CODECS)
#if defined(ISO_METAL_CODECS)
            constexpr const char* selectionKey="ISO_METAL_MPEG2_QUANTIZER";
            constexpr bool separateTableSupported=false;
#else
            constexpr const char* selectionKey="ISO_WINDOWS_MPEG2_QUANTIZER";
            constexpr bool separateTableSupported=true;
#endif
            const char* requested=std::getenv(selectionKey);
            // The standalone API promises a readable FDCT buffer. Only the
            // private plugin profile can elide that intermediate entirely.
            fusedRequested=productionProfile && (!requested || !*requested || std::strcmp(requested,"fused")==0);
            quantizerTableRequested=fusedRequested || (separateTableSupported && requested && std::strcmp(requested,"table")==0);
            if(quantizerTableRequested) {
                try {
                    if(maxStorage<Int64(sizeof(NativeQuantizerTable)))
                        throw std::runtime_error("native quantizer table exceeds storage limit");
                    createProgram(directory,fusedRequested?"fdct_quantize":"quantize_table");
                    quantizerTableProgram=true;
                } catch(const std::exception& e) {
                    quantizerStatus=std::string("reference fallback: ")+e.what();
                }
            } else if(requested && std::strcmp(requested,"fused")==0) {
                quantizerStatus="reference (FDCT diagnostics requested)";
            } else if(requested && *requested && std::strcmp(requested,"reference")!=0) {
                quantizerStatus=std::string("reference fallback: unknown ")+selectionKey;
            }
#endif
            selectCandidates(directory);
            if(productionProfile)createProgram(directory,"rgba_to_yuv_opaque");
            createProgram(directory,epzsProgramName(config.epzsLanes));
            gl.GenSamplers(1,&sampler);
            for(const auto& entry:std::array<std::pair<Enum,Int>,4>{{{0x2801,0x2600},{0x2800,0x2600},{0x2802,0x812F},{0x2803,0x812F}}})
                gl.SamplerParameteri(sampler,entry.first,entry.second);
            gl.check("initialize native live sampler/programs");
            allocate(width,height);
            logQuantizerStatus();
            state.restore();
        } catch(...) {destroyOwned();throw;}
    }
    ~Impl() {destroyOwned();}

    void destroyBuffer(Buffer& b) noexcept {if(b.name)gl.DeleteBuffers(1,&b.name);b={};}
    void releaseBuffers() noexcept {
        for(auto& item:buffers)destroyBuffer(item.second);
        buffers.clear();for(auto& b:encoder)destroyBuffer(b);for(auto& b:decoder)destroyBuffer(b);replayValid=false;
    }
    void destroyOwned() noexcept {
        releaseBuffers();
        for(auto& item:programs)if(item.second.name)gl.DeleteProgram(item.second.name);
        programs.clear();if(sampler)gl.DeleteSamplers(1,&sampler);sampler=0;
    }
    std::string log(UInt object,bool program) const {
        Int size=0;
        if(program)gl.GetProgramiv(object,0x8B84,&size);else gl.GetShaderiv(object,0x8B84,&size);
        std::vector<char> text(std::size_t(std::max(1,size)),0);
        if(program)gl.GetProgramInfoLog(object,Int(text.size()),nullptr,text.data());
        else gl.GetShaderInfoLog(object,Int(text.size()),nullptr,text.data());
        return std::string(text.data());
    }
    void createProgram(const std::string& directory,const char* label) {
#if (defined(_WIN32) || defined(ISO_TEST_WINDOWS_GL_SHADERS)) && !defined(ISO_METAL_CODECS)
        if(std::strncmp(label,"epzs_motion",11)==0) {
            constexpr const char* key="MPEG-2 EPZS";
            const char* choice=std::getenv("ISO_WINDOWS_MPEG2_EPZS");
            if(choice && std::strcmp(choice,"reference")==0) {
                compileProgram(directory,label,2);
                iso::GpuOptimizationLog::select(key,"reference");
                std::fprintf(stderr,"ISO_EPZS %s selected=reference (override)\n",label);
                return;
            }
            // First try the driver-selected path, then plain GL 4.3 if
            // subgroup compilation fails. Preserve the old shader as the
            // last GPU fallback. Program keys and dispatch labels stay stable.
            int first=choice && std::strcmp(choice,"portable")==0 ? 1 : 0;
            for(int mode=first;mode<=2;++mode) {
                try {
                    compileProgram(directory,label,mode);
                    iso::GpuOptimizationLog::select(key,mode==0?"optimized":mode==1?"portable":"reference");
                    std::fprintf(stderr,"ISO_EPZS %s selected=%s\n",label,
                                 mode==0?"optimized":mode==1?"portable":"reference (fallback)");
                    return;
                } catch(const std::runtime_error& error) {
                    if(mode==2)throw;
                    iso::GpuOptimizationLog::reject(key,mode?"portable":"optimized",error.what());
                    std::fprintf(stderr,"ISO_EPZS %s variant=%d failed: %s\n",label,mode,error.what());
                }
            }
        }
#endif
        compileProgram(directory,label,0);
    }
    void compileProgram(const std::string& directory,const char* label,int epzsMode,const char* candidate=nullptr) {
        iso::kernels::Startup timing(label);
        (void)epzsMode;
        (void)directory; // Kept for source compatibility; release shaders are embedded.
        const bool wideEpzs=std::strcmp(label,"epzs_motion_64")==0 || std::strcmp(label,"epzs_motion_lean_64")==0;
        const bool leanEpzs=std::strcmp(label,"epzs_motion_lean")==0 || std::strcmp(label,"epzs_motion_lean_64")==0;
        const char* base=wideEpzs?(leanEpzs?"epzs_motion_lean":"epzs_motion"):label;
        const char* ptr=embedded::source(base);
#if (defined(_WIN32) || defined(ISO_TEST_WINDOWS_GL_SHADERS)) && !defined(ISO_METAL_CODECS)
        // Select first, then apply the same 32/64-lane transform. The canonical
        // header remains the sole input to the unchanged Metal generator.
        std::string portable;
        if(wideEpzs || leanEpzs || std::strcmp(label,"epzs_motion")==0) {
            ptr=epzsMode==2?windows_embedded::source(leanEpzs?"epzs_motion_15425_lean":"epzs_motion_15425"):
                            windows_embedded::source(leanEpzs?"epzs_motion_lean":"epzs_motion");
            if(ptr && epzsMode==1) {
                portable=ptr;
                portable.insert(portable.find('\n')+1,"#define ISO_EPZS_PORTABLE 1\n");
                ptr=portable.c_str();
            }
        }
        if(std::strcmp(label,"quantize_table")==0)
            ptr=windows_embedded::source(label);
#endif
        if(candidate)ptr=candidate;
        if(!ptr)throw std::runtime_error(std::string("Missing embedded shader ")+label);
        const std::string variant=wideEpzs?iso::epzsShaderVariant(ptr,"EPZS_WORKGROUP_SIZE",64,32):std::string();
        if(wideEpzs)ptr=variant.c_str();
        UInt shader=gl.CreateShader(0x91B9),program=0;
        try {
#if (defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)) && !defined(ISO_METAL_CODECS)
            if(gl.ObjectLabel)gl.ObjectLabel(0x82E1,shader,-1,label); // GL_SHADER
#endif
            gl.ShaderSource(shader,1,&ptr,nullptr);gl.CompileShader(shader);
            Int ok=0;gl.GetShaderiv(shader,0x8B81,&ok);
            if(!ok)throw std::runtime_error(std::string(label)+" shader compile failed: "+log(shader,false));
            program=gl.CreateProgram();
#if (defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)) && !defined(ISO_METAL_CODECS)
            if(gl.ObjectLabel)gl.ObjectLabel(0x82E2,program,-1,label); // GL_PROGRAM
#endif
            gl.AttachShader(program,shader);gl.LinkProgram(program);
            gl.GetProgramiv(program,0x8B82,&ok);
            if(!ok)throw std::runtime_error(std::string(label)+" shader link failed: "+log(program,true));
            gl.check("create native live program");
            programs.emplace(label,Program{program,{}});
        } catch(...) {if(program)gl.DeleteProgram(program);gl.DeleteShader(shader);throw;}
        gl.DeleteShader(shader);
    }

    Buffer makeBuffer(std::uint64_t bytes,const void* data=nullptr) {
        Buffer b{0,bytes};gl.GenBuffers(1,&b.name);
        try {
            gl.BindBuffer(SSBO,b.name);gl.BufferData(SSBO,Size(bytes),data,0x88E8);
            gl.check("allocate native live SSBO");
        } catch(...) {destroyBuffer(b);throw;}
        return b;
    }
    std::pair<UInt,UInt> dispatchShape(int count) const {
        const auto groups=(std::uint64_t(count)+63)/64;
        const auto x=std::min(groups,std::uint64_t(maxGroups[0]));
        const auto y=(groups+x-1)/x;
        if(y>std::uint64_t(maxGroups[1]))throw std::invalid_argument("Pixel dispatch exceeds OpenGL workgroup limits.");
        return {UInt(x),UInt(y)};
    }
    void allocate(int width,int height) {
        checkDimensions(width,height);
        const int newCw=(width+15)/16*16,newCh=(height+15)/16*16;
        const int mbs=newCw*newCh/256,blocks=mbs*6,pixels=newCw*newCh*3/2;
        iso::kernels::Startup allocation("mpeg2_alloc");
        const std::uint64_t transform=std::uint64_t(blocks)*64*4,frame=std::uint64_t(pixels)*4;
        const std::vector<std::pair<std::string,std::uint64_t>> sizes={
            {"current_yuv",frame},{"alpha",compact?4u:std::uint64_t(newCw)*newCh*4},
            {"vectors",std::uint64_t(mbs)*16},{"mb_meta",std::uint64_t(mbs)*16},
            {"block_meta",std::uint64_t(blocks)*16},{"vector_owners",std::uint64_t(mbs)*8},
            {"dc_reset_owner",std::uint64_t(blocks)*4},{"refresh_mask",std::uint64_t(mbs)*4},
            {"iso_control_zero",64+std::uint64_t(mbs)*4},
            {"motion_statistics",std::uint64_t(mbs)*4},
            {"epzs_state",(259+std::uint64_t(mbs)*130)*4},{"epzs_trace",compact?4u:std::uint64_t(mbs)*16*4},
            {"encoding_residual",transform},{"qcoeff",transform},{"matrices",1024},
            {"encoder_dequant",transform},{"encoder_residual",transform},{"dequant",transform},
            {"edited_coeff",compact?4u:transform},{"reconstruction_residual",transform},{"edited_vectors",std::uint64_t(mbs)*16}};
        std::uint64_t total=frame*4;
        for(const auto& item:sizes) {
            if(item.second>std::uint64_t(maxStorage)||item.second>std::uint64_t(std::numeric_limits<Size>::max()))
                throw std::invalid_argument(item.first+" exceeds GL_MAX_SHADER_STORAGE_BLOCK_SIZE.");
            total+=item.second;
        }
        if(frame>std::uint64_t(maxStorage))throw std::invalid_argument("Reference frame exceeds storage limit.");
        dispatchShape(pixels);
        if((blocks+63)/64>maxGroups[0])throw std::invalid_argument("Transform dispatch exceeds X workgroup limit.");
        std::unordered_map<std::string,Buffer> pending;
        std::array<Buffer,2> nextEncoder{},nextDecoder{};
        try {
            std::array<Int,256> matrices{};
            for(std::size_t i=0;i<64;i++) {
                matrices[i]=matrices[i+128]=intraMatrix[i];matrices[i+64]=matrices[i+192]=16;
            }
            for(const auto& item:sizes) {
                auto buffer=makeBuffer(item.second,item.first=="matrices"?matrices.data():nullptr);
                try {pending.emplace(item.first,buffer);}
                catch(...) {destroyBuffer(buffer);throw;}
            }
            std::string nextQuantizerStatus=quantizerStatus;
            // The native table is independent of resolution and qscale, but
            // follows the matrices' allocation generation. No per-frame upload.
            if(quantizerTableProgram) {
                try {
                    if(fusedRequested && !std::all_of(matrices.begin()+64,matrices.begin()+128,
                        [&](Int m){return m==matrices[64];}))
                        throw std::runtime_error("fused quantizer requires a uniform inter matrix");
                    const auto table=makeNativeQuantizerTable(matrices);
                    auto buffer=makeBuffer(sizeof(table),table.data());
                    try {pending.emplace("native_quantizer_table",buffer);}
                    catch(...) {destroyBuffer(buffer);throw;}
                    total+=sizeof(table);
                    nextQuantizerStatus=fusedRequested?"fused (native FDCT + quantizer)":"table (explicit diagnostic opt-in)";
                } catch(const std::exception& e) {
                    nextQuantizerStatus=std::string("reference fallback: ")+e.what();
                }
            }
            if(!fusedRequested || !pending.count("native_quantizer_table")) {
                // Same size and storage-limit check as qcoeff.
                auto buffer=makeBuffer(transform);
                try {pending.emplace("fdct",buffer);}
                catch(...) {destroyBuffer(buffer);throw;}
                total+=transform;
            }
            for(unsigned i=0;i<2;i++){nextEncoder[i]=makeBuffer(frame);nextDecoder[i]=makeBuffer(frame);}
            for(const auto& initial:std::array<std::pair<const char*,Int>,5>{{
                    {"refresh_mask",0},{"dc_reset_owner",-1},{"epzs_state",0},{"epzs_trace",0},{"iso_control_zero",0}}}) {
                gl.BindBuffer(SSBO,pending.at(initial.first).name);
                gl.ClearBufferData(SSBO,0x8235,0x8D94,0x1404,&initial.second);
            }
            gl.MemoryBarrier(ALL_BARRIERS);
            gl.check("initialize native live resource tables");
            quantizerStatus.swap(nextQuantizerStatus);
        } catch(...) {
            for(auto& item:pending)destroyBuffer(item.second);
            for(auto& b:nextEncoder)destroyBuffer(b);
            for(auto& b:nextDecoder)destroyBuffer(b);
            throw;
        }
        releaseBuffers();buffers=std::move(pending);encoder=nextEncoder;decoder=nextDecoder;
        quantizerTableAvailable=buffers.count("native_quantizer_table")!=0;
        w=width;h=height;cw=newCw;ch=newCh;mbCount=mbs;blockCount=blocks;pixelCount=pixels;
        allocated=total;latest=-1;latestDecoder=-1;frames=0;
    }

    Program& use(const char* name) {auto& p=programs.at(name);gl.UseProgram(p.name);return p;}
    Int location(Program& p,const char* name) {
        auto found=p.uniforms.find(name);
        if(found!=p.uniforms.end())return found->second;
        const auto loc=gl.GetUniformLocation(p.name,name);
        if(loc<0)throw std::runtime_error(std::string("Missing active shader uniform ")+name);
        p.uniforms.emplace(name,loc);return loc;
    }
    void u(Program& p,const char* name,Int x) {gl.Uniform1i(location(p,name),x);}
    void uf(Program& p,const char* name,float x) {gl.Uniform1f(location(p,name),x);}
    void u(Program& p,const char* name,Int x,Int y) {gl.Uniform2i(location(p,name),x,y);}
    void u(Program& p,const char* name,Int x,Int y,Int z,Int wv) {gl.Uniform4i(location(p,name),x,y,z,wv);}
    void bind(UInt index,const Buffer& b) {gl.BindBufferBase(SSBO,index,b.name);}
    void bind(UInt index,const char* name) {bind(index,buffers.at(name));}
    void bindNames(std::initializer_list<const char*> names) {UInt index=0;for(auto name:names)bind(index++,name);}
    void dispatch(UInt x,UInt y=1) {
        gl.DispatchCompute(x,y,1);gl.MemoryBarrier(ALL_BARRIERS);gl.check("native live compute dispatch");
    }
    void dispatchPixels(int count) {const auto shape=dispatchShape(count);dispatch(shape.first,shape.second);}
    void dispatchBlocks() {
        const auto x=std::min(UInt(blockCount),UInt(maxGroups[0]));
        const auto y=(UInt(blockCount)+x-1)/x;
        if(y>UInt(maxGroups[1]))throw std::invalid_argument("Block dispatch exceeds OpenGL workgroup limits.");
        dispatch(x,y);
    }

    void validateTexture(UInt name) {
        if(!name||!gl.IsTexture(name))throw std::invalid_argument("Borrowed texture name is not an existing GL texture.");
        gl.ActiveTexture(TEXTURE0);gl.BindTexture(TEXTURE_2D,name);
        Int tw=0,th=0,format=0,base=0;
        gl.GetTexLevelParameteriv(TEXTURE_2D,0,0x1000,&tw);gl.GetTexLevelParameteriv(TEXTURE_2D,0,0x1001,&th);
        gl.GetTexLevelParameteriv(TEXTURE_2D,0,0x1003,&format);gl.GetTexParameteriv(TEXTURE_2D,0x813C,&base);
        std::array<Int,4> swizzle{};for(unsigned i=0;i<4;i++)gl.GetTexParameteriv(TEXTURE_2D,0x8E42+i,&swizzle[i]);
        gl.check("native borrowed texture metadata");
        if(tw<w||th<h||format!=Int(RGBA8))throw std::invalid_argument("Borrowed textures require RGBA8 level zero at least the visible dimensions.");
        if(base!=0||swizzle!=std::array<Int,4>{0x1903,0x1904,0x1905,0x1906})
            throw std::invalid_argument("Borrowed textures require base level zero and identity RGBA swizzle.");
    }
    Buffer validateMask(UInt name) {
        if(!name)return buffers.at("refresh_mask");
        if(!gl.IsBuffer(name))throw std::invalid_argument("Borrowed refresh mask is not an existing GL buffer.");
        gl.BindBuffer(SSBO,name);Int64 size=0;gl.GetBufferParameteri64v(SSBO,0x8764,&size);
        gl.check("native borrowed refresh mask metadata");
        if(size<Int64(mbCount)*4)throw std::invalid_argument("Borrowed refresh mask needs one int32 per macroblock.");
        return {name,std::uint64_t(size)};
    }
    Buffer validateIsoControl(UInt name) {
        if(!name)return buffers.at("iso_control_zero");
        if(!gl.IsBuffer(name))throw std::invalid_argument("ISO control is not an existing GL buffer.");
        gl.BindBuffer(SSBO,name);Int64 size=0;gl.GetBufferParameteri64v(SSBO,0x8764,&size);
        if(size<64+Int64(mbCount)*4)throw std::invalid_argument("ISO source-analysis control buffer is too small.");
        if(config.motionEstimation!=MotionEstimation::EPZS || !config.isoCallbackPredictors)
            throw std::invalid_argument("ISO selective refresh requires the native callback EPZS profile.");
        return {name,std::uint64_t(size)};
    }
    void reconstructPicture(const char* residual,const char* vectors,
                            const Buffer& previous,const Buffer& output,bool replay=false) {
        auto& reconstruct=use(tiled?"reconstruct_tile":"reconstruct");
        bindNames({residual,replay?"replay_block_meta":"block_meta",replay?"replay_mb_meta":"mb_meta",vectors});
        bind(4,previous);bind(5,previous);bind(6,output);
        u(reconstruct,"frame_shape",cw,ch);u(reconstruct,"mb_width",cw/16);u(reconstruct,"pixel_count",pixelCount);
        dispatchPixels(pixelCount);
    }
    void inverse(bool clean,const Buffer& previous,const Buffer& output,const Parameters& params,
                 const FrameOptions& options,bool replay=false) {
        const char* dequant=nullptr;const char* residual=nullptr;const char* vectors=nullptr;
        const bool parallel=parallelInverse[clean?0:1] && (!fuseInverse||config.nativeIdct);
        const bool fused=parallel&&fuseInverse;
        const bool variant=parallel||serialStream[clean?0:1];
        if(clean) {
            auto& p=use(variant?(fused?"encoder_inverse_idct":"encoder_inverse"):"encoder_dequant");bindNames({"qcoeff","block_meta","matrices","encoder_dequant"});
            u(p,"block_count",blockCount);
            dequant="encoder_dequant";residual="encoder_residual";vectors="vectors";
        } else {
            auto& p=use(variant?(fused?"edit_inverse_idct":"edit_inverse"):productionProfile?"edit_dequant_lean":"edit_dequant");
            bindNames({replay?"replay_qcoeff":"qcoeff",replay?"replay_block_meta":"block_meta","matrices","dequant","edited_coeff","dc_reset_owner"});
            bind(6,options.isoControlBuffer?Buffer{options.isoControlBuffer,0}:buffers.at("iso_control_zero"));
            u(p,"iso_refresh",options.isoControlBuffer?1:0);
            u(p,"block_count",blockCount);u(p,"intra_dc_precision",0);u(p,"q_scale_type",0);
            u(p,"ac_num",params.ac_num);u(p,"ac_den",params.ac_den);u(p,"dc_offset",params.dc_offset);
            u(p,"qscale_offset",params.qscale_offset);u(p,"dc_export_correction",0);u(p,"direct_import",1);
            const float residualGain=finiteGain(params.residualAmount,3.0f);
            uf(p,"iso_luma_residual",residualGain*finiteGain(params.lumaResidual,3.0f));
            uf(p,"iso_color_residual",residualGain*finiteGain(params.colorResidual,3.0f));
            uf(p,"iso_ac_gain",finiteGain(params.acGain,4.0f));
            uf(p,"iso_residual_total",residualGain);
            uf(p,"iso_luma_gain",finiteGain(params.lumaResidual,3.0f));
            uf(p,"iso_color_gain",finiteGain(params.colorResidual,3.0f));
            
            dequant="dequant";residual="reconstruction_residual";vectors=replay?"replay_vectors":"edited_vectors";
        }
        if(fused)bind(7,residual);
        if(parallel && exactInverseGrid && blockCount==194400 && maxGroups[0]>=64800 && maxGroups[1]>=3)
            dispatch(64800,3);
        else if(parallel)dispatchBlocks();else dispatch(UInt((blockCount+63)/64));
        if(!fused){
        auto& idct=use(config.nativeIdct?"idct_simd":"simple_idct");bind(0,dequant);bind(1,residual);
        u(idct,"block_count",blockCount);
        if(config.nativeIdct)dispatchBlocks();else dispatch(UInt((blockCount+63)/64));
        }
        reconstructPicture(residual,vectors,previous,output,replay);
    }
    void editMotion(const Parameters& params,const FrameOptions& options,bool intra) {
        auto& p=use("edit_motion");bindNames({"vectors","mb_meta","edited_vectors","vector_owners"});
        u(p,"mb_count",mbCount);u(p,"mb_shape",cw/16,ch/16);u(p,"frame_shape",cw,ch);
        const int fcode=config.motionEstimation==MotionEstimation::EPZS?5:6;
        u(p,"f_code",fcode,fcode,fcode,fcode);u(p,"mv_num",params.mv_num);u(p,"mv_den",params.mv_den);
        u(p,"mv_offset",params.mv_x,params.mv_y);dispatch(UInt((mbCount+63)/64));
        if(options.editMotion) {
            options.editMotion(options.editMotionUser,buffers.at("vectors").name,
                buffers.at("mb_meta").name,buffers.at("block_meta").name,
                buffers.at("edited_vectors").name,cw,ch,intra);
            gl.MemoryBarrier(ALL_BARRIERS);gl.check("ISO motion edit callback");
        }
    }
    void captureReplay() {
        for(const auto& names:std::array<std::pair<const char*,const char*>,4>{{
                {"qcoeff","replay_qcoeff"},{"block_meta","replay_block_meta"},
                {"mb_meta","replay_mb_meta"},{"edited_vectors","replay_vectors"}}}) {
            const auto bytes=buffers.at(names.first).bytes;
            if(!buffers.count(names.second)) {
                auto pending=makeBuffer(bytes);
                try{buffers.emplace(names.second,pending);}catch(...){destroyBuffer(pending);throw;}
                allocated+=bytes;
            }
            auto& p=use("copy_words");bind(0,names.first);bind(1,names.second);
            u(p,"word_count",Int(bytes/4));dispatchPixels(Int(bytes/4));
        }
        replayValid=true;
    }

    Diagnostics process(UInt input,UInt output,const Parameters& params,const FrameOptions& options,
                        bool presentOutput=true) {
        if(!presentOutput&&!productionProfile)throw std::invalid_argument("Only the private production path can omit final conversion");
        checkParameters(params);
        if(int(options.replayMode)<0||int(options.replayMode)>3)throw std::invalid_argument("Invalid descriptor replay mode.");
        iso::kernels::Startup first("mpeg2_first_submission",frames==0);
        const auto start=std::chrono::steady_clock::now();
        const int next=latest<0?0:1-latest,previous=1-next;
        int nextDecoder=latestDecoder<0?0:1-latestDecoder;
        const int previousDecoder=1-nextDecoder;
        const bool intra=latest<0||options.forceIntra;
        const bool parallelEpzs=config.motionEstimation==MotionEstimation::EPZS &&
            config.isoCallbackPredictors && config.parallelEpzs && !intra;
        UInt epzsSearchGroups=0;
        ComputeState state(gl);
        validateTexture(input);if(presentOutput)validateTexture(output);const Buffer mask=validateMask(options.refreshMask);
        const Buffer isoControl=validateIsoControl(options.isoControlBuffer);
        if(compact&&!options.opaqueOutput&&buffers.at("alpha").bytes==4){
            auto full=makeBuffer(std::uint64_t(cw)*ch*4);
            auto& alpha=buffers.at("alpha");
            allocated+=full.bytes-alpha.bytes;
            destroyBuffer(alpha);alpha=full;
        }
        gl.ActiveTexture(TEXTURE0);gl.BindTexture(TEXTURE_2D,input);gl.BindSampler(0,sampler);
        const bool opaque=productionProfile&&options.opaqueOutput;
        auto& inputProgram=use(inputTile?(opaque?"input_tile_opaque":"input_tile"):(opaque?"rgba_to_yuv_opaque":"rgba_to_yuv"));
        bindNames({"current_yuv","alpha"});
        u(inputProgram,"visible_shape",w,h);u(inputProgram,"coded_shape",cw,ch);u(inputProgram,"flip_y",options.flipY?1:0);
        const int side=inputTile?16:8;
        dispatch(UInt((cw+side-1)/side),UInt((ch+side-1)/side));
        if(options.analyzeSource) {
            options.analyzeSource(options.analyzeSourceUser,buffers.at("current_yuv").name,cw,ch);
            gl.MemoryBarrier(ALL_BARRIERS);gl.check("ISO source analysis callback");
        }

        if(config.motionEstimation==MotionEstimation::EPZS) {
            auto& motion=use(epzsProgramName(config.epzsLanes));bind(0,"current_yuv");bind(1,encoder[previous]);
            bind(2,"vectors");bind(3,"motion_statistics");bind(4,"epzs_state");bind(5,mask);bind(6,"epzs_trace");
            bind(7,isoControl);u(motion,"iso_refresh",options.isoControlBuffer?1:0);
            u(motion,"coded_shape",cw,ch);u(motion,"qscale_code",config.qscale);u(motion,"force_intra",intra?1:0);
            u(motion,"halfpel",config.halfpel?1:0);u(motion,"reset_history",latest<0?1:0);
            u(motion,"iso_callback_predictors",config.isoCallbackPredictors?1:0);
            u(motion,"native_sad",config.nativeSad?1:0);
            u(motion,"me_range",config.motionRange);u(motion,"f_code",6);
            if(!productionProfile)u(motion,"trace_enabled",1);
            // Keep the independent MB grid separate from per-invocation
            // publication and generic 64-invocation pixel dispatch helpers.
            const auto motionGroups=[&](UInt count) {
                const UInt x=std::min(count,UInt(maxGroups[0]));
                const UInt y=(count+x-1)/x;
                if(y>UInt(maxGroups[1]))throw std::invalid_argument("EPZS dispatch exceeds workgroup limits.");
                dispatch(x,y);
                return x*y; // Includes inactive padding in the final grid row.
            };
            if(parallelEpzs) {
                u(motion,"schedule_phase",1);dispatch(1);
                u(motion,"schedule_phase",2);epzsSearchGroups=motionGroups(UInt(mbCount));
                u(motion,"schedule_phase",3);dispatch(1);
                u(motion,"schedule_phase",4);motionGroups(UInt((mbCount+config.epzsLanes-1)/config.epzsLanes));
            } else {
                u(motion,"schedule_phase",0);
                const UInt groups=motionGroups(intra?UInt((std::max(130,mbCount)+config.epzsLanes-1)/config.epzsLanes):1u);
                if(!intra)epzsSearchGroups=groups;
            }
            // The ISO callback selects intra after the full-pixel search and
            // before halfpel. Publish those completed choices into block data.
            auto& prepare=use("prepare_motion");bindNames({"mb_meta","block_meta","vector_owners"});
            bind(3,mask);bind(4,isoControl);u(prepare,"iso_refresh",options.isoControlBuffer?1:0);
            u(prepare,"mb_count",mbCount);u(prepare,"qscale_code",config.qscale);u(prepare,"force_intra",intra?1:0);
            dispatchPixels(mbCount);
        } else {
            auto& motion=use("motion_search");bind(0,"current_yuv");bind(1,encoder[previous]);
            bind(2,"vectors");bind(3,"mb_meta");bind(4,"block_meta");bind(5,"vector_owners");bind(6,"motion_statistics");bind(7,mask);
            u(motion,"coded_shape",cw,ch);u(motion,"qscale_code",config.qscale);u(motion,"force_intra",intra?1:0);
            u(motion,"search_radius",config.searchRadius);u(motion,"halfpel",config.halfpel?1:0);dispatchPixels(mbCount);
        }

        auto& residual=use(combinedSkip?"residual_skip":"residual");bind(0,"current_yuv");bind(1,encoder[previous]);
        bind(2,"vectors");bind(3,"mb_meta");bind(4,"encoding_residual");
        if(combinedSkip){bind(5,"block_meta");bind(6,"motion_statistics");}
        u(residual,"coded_shape",cw,ch);dispatchPixels(pixelCount);

        if(!combinedSkip){
        auto& skip=use("encoder_skip");bindNames({"encoding_residual","block_meta","motion_statistics"});
        u(skip,"block_count",blockCount);dispatch(UInt((blockCount+63)/64));

        }
        const bool tableQuantizer=useQuantizerTable();
        const bool fused=useFused();
        if(fused) {
            auto& combined=use("fdct_quantize");
            bindNames({"encoding_residual","block_meta","native_quantizer_table","qcoeff"});
            u(combined,"block_count",blockCount);
            const UInt groups=(UInt(blockCount)+3u)/4u;
            const UInt y=(groups+UInt(maxGroups[0])-1u)/UInt(maxGroups[0]);
            if(y>UInt(maxGroups[1]))throw std::invalid_argument("Fused transform exceeds workgroup limits.");
            dispatch((groups+y-1u)/y,y);
        } else {
            // A profile switch to a scalar kernel can happen after fused
            // allocation. The equally sized encoder_dequant buffer is dead
            // until inverse(true) overwrites it, after the quantizer barrier.
            const char* scratch=(fusedRequested && quantizerTableAvailable)?"encoder_dequant":"fdct";
            auto& fdct=use(config.nativeFdct?"fdct_sse2":"forward_dct");bindNames({"encoding_residual",scratch});
            u(fdct,"block_count",blockCount);
            if(config.nativeFdct)dispatchBlocks();else dispatch(UInt((blockCount+63)/64));
            auto& quant=use(tableQuantizer?"quantize_table":"quantize");bindNames({scratch,"block_meta","matrices","qcoeff"});
            if(tableQuantizer)bind(4,"native_quantizer_table");
            u(quant,"block_count",blockCount);u(quant,"intra_dc_precision",0);u(quant,"q_scale_type",0);
            u(quant,"native_quantizer",config.nativeQuantizer?1:0);
            dispatch(UInt((blockCount+63)/64));
        }

        inverse(true,encoder[previous],encoder[next],params,options);
        // Continue current motion/history work even while replaying an older
        // predictive descriptor. Its coefficients are still pre-modifier here.
        editMotion(params,options,intra);
        if(intra||options.replayMode==ReplayMode::Clear||options.replayMode==ReplayMode::Capture)replayValid=false;
        const bool replayed=!intra&&options.replayMode==ReplayMode::Replay&&replayValid;
        const bool capture=!intra&&(options.replayMode==ReplayMode::Capture||
            (options.replayMode==ReplayMode::Replay&&!replayValid));
        if(capture)captureReplay();
        const bool replay=!intra&&replayValid&&
            (options.replayMode==ReplayMode::Capture||options.replayMode==ReplayMode::Replay);
        inverse(false,decoder[previousDecoder],decoder[nextDecoder],params,options,replay);
        const int passes=intra?1:params.passes;
        for(int pass=1;pass<passes;++pass) {
            const int source=nextDecoder;nextDecoder=1-nextDecoder;
            reconstructPicture("reconstruction_residual",replay?"replay_vectors":"edited_vectors",decoder[source],decoder[nextDecoder],replay);
        }
        if(options.editFeedback) {
            options.editFeedback(options.editFeedbackUser,buffers.at("current_yuv").name,
                                 decoder[nextDecoder].name,
                                 buffers.at(replay?"replay_mb_meta":"mb_meta").name,cw,ch);
            gl.MemoryBarrier(0x2000); // GL_SHADER_STORAGE_BARRIER_BIT
        }

        if(presentOutput) {
            auto& outputProgram=use("yuv_to_rgba");bind(0,decoder[nextDecoder]);bind(1,"alpha");
            gl.BindImageTexture(0,output,0,0,0,0x88B9,RGBA8);
            u(outputProgram,"visible_shape",w,h);u(outputProgram,"coded_shape",cw,ch);u(outputProgram,"flip_y",options.flipY?1:0);
            u(outputProgram,"opaque_output",options.opaqueOutput?1:0);
            dispatch(UInt((w+7)/8),UInt((h+7)/8));
        } else {
            // Keep the generic final publication boundary; only the unused
            // picture conversion is omitted, never codec/control advancement.
            gl.MemoryBarrier(0xFFFFFFFFu);
        }
        state.restore();latest=next;latestDecoder=nextDecoder;++frames;
        const auto shape=dispatchShape(pixelCount);
        Diagnostics d;d.frameCount=frames;d.allocatedBytes=allocated;d.width=w;d.height=h;d.codedWidth=cw;d.codedHeight=ch;
        d.qscaleCode=config.qscale;d.searchRadius=config.searchRadius;
        d.parallelEncoder=parallelInverse[0]&&(!fuseInverse||config.nativeIdct);
        d.parallelDecoder=parallelInverse[1]&&(!fuseInverse||config.nativeIdct);
        d.inverseFused=fuseInverse&&(d.parallelEncoder||d.parallelDecoder);
        d.combinedSkip=combinedSkip;d.tiled=tiled;d.compact=compact;
        d.dispatches=(config.motionEstimation==MotionEstimation::EPZS?15:14)+(passes-1)+(capture?4:0)+(parallelEpzs?3:0)-(presentOutput?0:1)-(fused?1:0)-int(combinedSkip)-(d.inverseFused?(int(d.parallelEncoder)+int(d.parallelDecoder)):0);
        d.parallelEpzsScheduled=parallelEpzs;
        d.epzsSearchWorkgroups=int(epzsSearchGroups);
        d.epzsLanes=config.epzsLanes;
        d.epzsDispatches=config.motionEstimation==MotionEstimation::EPZS?(parallelEpzs?4:1):0;
        d.pixelDispatchX=Int(shape.first);d.pixelDispatchY=Int(shape.second);d.intra=intra;d.halfpel=config.halfpel;
        d.externalRefreshMask=options.refreshMask!=0;
        d.replayed=replayed;d.replayValid=replayValid;
        d.quantizerTableRequested=quantizerTableRequested;d.quantizerTableActive=tableQuantizer;d.fusedQuantizerActive=fused;
        d.submissionSeconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
        return d;
    }
};

LiveMpeg2Pipeline::LiveMpeg2Pipeline(ProcAddress loader,void* user,const std::string& directory,
                                   int width,int height,const Config& config):
    LiveMpeg2Pipeline(loader,user,directory,width,height,config,ProductionProfile::PreserveDiagnostics) {}
LiveMpeg2Pipeline::LiveMpeg2Pipeline(ProcAddress loader,void* user,const std::string& directory,
                                   int width,int height,const Config& config,ProductionProfile profile):
    impl_(std::make_unique<Impl>(loader,user,directory,width,height,config,profile)) {}
LiveMpeg2Pipeline::~LiveMpeg2Pipeline()=default;
bool LiveMpeg2Pipeline::quantizerTableActive()const noexcept {return impl_ && impl_->useQuantizerTable();}
std::string LiveMpeg2Pipeline::windowsKernelStatus() const {
    if(!impl_)throw std::logic_error("Pipeline was moved from.");
    const auto& s=*impl_;
    const bool native=!s.fuseInverse||s.config.nativeIdct;
    const auto pass=[&](int i)->std::string {
        if(!native||!s.parallelInverse[i])return "reference";
        return (s.fuseInverse?"fused":"parallel")+std::to_string(s.inverseLanes);
    };
    return "encoder="+pass(0)+" decoder="+pass(1)+" tile="+std::to_string(s.tiled)
        +" skip="+std::to_string(s.combinedSkip)+" compact="+std::to_string(s.compact);
}
std::string LiveMpeg2Pipeline::quantizerVariantStatus()const {
    if(!impl_)throw std::logic_error("Pipeline was moved from.");
    return impl_->selectedQuantizerStatus();
}
LiveMpeg2Pipeline::LiveMpeg2Pipeline(LiveMpeg2Pipeline&&) noexcept=default;
LiveMpeg2Pipeline& LiveMpeg2Pipeline::operator=(LiveMpeg2Pipeline&&) noexcept=default;
Diagnostics LiveMpeg2Pipeline::processTexture(UInt input,UInt output,const Parameters& parameters,const FrameOptions& options) {
    if(!impl_)throw std::logic_error("Pipeline was moved from.");
    return impl_->process(input,output,parameters,options);
}
Diagnostics LiveMpeg2Pipeline::processTexture(UInt input,UInt output,const Parameters& parameters,
                                            const FrameOptions& options,bool presentOutput) {
    if(!impl_)throw std::logic_error("Pipeline was moved from.");
    return impl_->process(input,output,parameters,options,presentOutput);
}
void LiveMpeg2Pipeline::configure(const Config& config) {
    if(!impl_)throw std::logic_error("Pipeline was moved from.");
    checkConfig(config);
    const char* epzsProgram=impl_->epzsProgramName(config.epzsLanes);
    if(!impl_->programs.count(epzsProgram))impl_->createProgram("",epzsProgram);
    if(config.motionEstimation!=impl_->config.motionEstimation ||
       config.isoCallbackPredictors!=impl_->config.isoCallbackPredictors ||
       config.nativeFdct!=impl_->config.nativeFdct ||
       config.nativeQuantizer!=impl_->config.nativeQuantizer ||
       config.nativeIdct!=impl_->config.nativeIdct ||
       config.nativeSad!=impl_->config.nativeSad) {
        impl_->latest=-1;impl_->latestDecoder=-1;impl_->frames=0;impl_->replayValid=false;
    }
    impl_->config=config;
    impl_->logQuantizerStatus();
}
void LiveMpeg2Pipeline::resize(int width,int height) {
    if(!impl_)throw std::logic_error("Pipeline was moved from.");
    checkDimensions(width,height);if(width==impl_->w&&height==impl_->h)return;
    ComputeState state(impl_->gl);impl_->allocate(width,height);state.restore();impl_->logQuantizerStatus();
}
void LiveMpeg2Pipeline::reset() {
    if(!impl_)throw std::logic_error("Pipeline was moved from.");
    impl_->latest=-1;impl_->latestDecoder=-1;impl_->frames=0;impl_->replayValid=false;
}
int LiveMpeg2Pipeline::width() const {return impl_?impl_->w:0;}
int LiveMpeg2Pipeline::height() const {return impl_?impl_->h:0;}
int LiveMpeg2Pipeline::codedWidth() const {return impl_?impl_->cw:0;}
int LiveMpeg2Pipeline::codedHeight() const {return impl_?impl_->ch:0;}
std::uint64_t LiveMpeg2Pipeline::frameCount() const {return impl_?impl_->frames:0;}
std::uint64_t LiveMpeg2Pipeline::allocatedBytes() const {return impl_?impl_->allocated:0;}
const std::string& LiveMpeg2Pipeline::renderer() const {
    if(!impl_)throw std::logic_error("Pipeline was moved from.");
    return impl_->renderer;
}
BufferView LiveMpeg2Pipeline::diagnosticBuffer(const std::string& name) const {
    if(!impl_)throw std::logic_error("Pipeline was moved from.");
    if(name=="fdct" && impl_->fusedRequested && impl_->quantizerTableAvailable)
        throw std::logic_error("FDCT intermediate omitted by the fused production profile.");
    if(impl_->productionProfile&&(name=="alpha"||name=="edited_coeff"||name=="epzs_trace"))
        throw std::logic_error("Diagnostic mirror omitted by the private production profile: "+name);
    if(name=="encoder_yuv"||name=="decoder_yuv") {
        if(impl_->latest<0)throw std::logic_error("No submitted live frame to inspect.");
        const auto b=name=="encoder_yuv"?impl_->encoder[impl_->latest]:impl_->decoder[impl_->latestDecoder];
        return {b.name,b.bytes};
    }
    const auto found=impl_->buffers.find(name);
    if(found==impl_->buffers.end())throw std::invalid_argument("Unknown diagnostic buffer "+name);
    return {found->second.name,found->second.bytes};
}

} // namespace ffglitch_shader
