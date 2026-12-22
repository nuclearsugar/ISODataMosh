#include "GpuMotionController.hpp"
#include "GpuMotionLooper.hpp"
#include "mods/GpuModRuntime.hpp"
#include "mods/GpuModCoordinator.hpp"
#include "mods/GpuNativeMods.hpp"
#include "mods/legacy/GpuLegacyMods.hpp"
#if !defined(__APPLE__) || defined(ISO_METAL_CODECS)
#include "ComputeAPI.hpp"
#endif
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

#if defined(__APPLE__) && !defined(ISO_METAL_CODECS)
namespace iso {
struct GpuMotionController::Impl {};
GpuMotionController::GpuMotionController():impl_(std::make_unique<Impl>()) {}
GpuMotionController::~GpuMotionController() = default;
void GpuMotionController::setModCompiler(std::shared_ptr<GpuModCompiler>) {}
Parameters GpuMotionController::resolveMods(const Parameters& p,int,int,std::uint64_t,bool,const GpuModIntentValidator&){return p;}
GpuModDelivery GpuMotionController::modStatus()const noexcept{return {};}
std::vector<std::string> GpuMotionController::takeModDiagnostics(){return {};}
bool GpuMotionController::initialize(std::string& error) {
    error="GPU motion preview requires OpenGL 4.3; use the compatible CPU engine on macOS";return false;
}
bool GpuMotionController::process(const GpuMotionView&,const Parameters&,double,std::string& error) {return initialize(error);}
bool GpuMotionController::supports(const Parameters&,std::string* reason) {
    if(reason)*reason="GPU motion preview requires OpenGL 4.3";return false;
}
void GpuMotionController::reset() noexcept {}
void GpuMotionController::restart(bool) noexcept {}
int GpuMotionController::recordedCountForControlEvent(std::string& error) {error.clear();return 0;}
uint64_t GpuMotionController::allocatedBytes() const noexcept {return 0;}
void GpuMotionController::releaseGL() noexcept {}
}
#else
namespace iso {
namespace {
const char* coreSource =
#include "../../shaders/common/motion_core.glsl.inc"
;
const char* driftSource =
#include "../../shaders/common/motion_drift.glsl.inc"
;
const char* handoffSource =
#include "../../shaders/common/motion_handoff.glsl.inc"
;
const char* geometrySource =
#include "../../shaders/common/motion_geometry.glsl.inc"
;

// This controller may be initialized outside a backend's GL state guard.
// Restore indexed ranges as well as names: restoring just glBindBufferBase
// would silently widen a host's glBindBufferRange binding.
struct StorageState {
    GLint program=0, generic=0;
    std::array<GLint,8> names{};
    std::array<GLint64,8> starts{}, sizes{};
    StorageState() {
        glGetIntegerv(GL_CURRENT_PROGRAM,&program);
        glGetIntegerv(GL_SHADER_STORAGE_BUFFER_BINDING,&generic);
        for(GLuint i=0;i<names.size();++i) {
            glGetIntegeri_v(GL_SHADER_STORAGE_BUFFER_BINDING,i,&names[i]);
            glGetInteger64i_v(GL_SHADER_STORAGE_BUFFER_START,i,&starts[i]);
            glGetInteger64i_v(GL_SHADER_STORAGE_BUFFER_SIZE,i,&sizes[i]);
        }
    }
    ~StorageState() {
        for(GLuint i=0;i<names.size();++i) {
            if(names[i] && sizes[i]>0)
                glBindBufferRange(GL_SHADER_STORAGE_BUFFER,i,GLuint(names[i]),GLintptr(starts[i]),GLsizeiptr(sizes[i]));
            else glBindBufferBase(GL_SHADER_STORAGE_BUFFER,i,GLuint(names[i]));
        }
        glBindBuffer(GL_SHADER_STORAGE_BUFFER,GLuint(generic));
        glUseProgram(GLuint(program));
    }
};
float safe(float value,float fallback,float low,float high) {
    return std::isfinite(value)?std::clamp(value,low,high):fallback;
}
GLuint compile(const char* source) {
    const GLuint shader=glCreateShader(GL_COMPUTE_SHADER);
    if(!shader)throw std::runtime_error("Cannot create common GPU motion shader");
    glShaderSource(shader,1,&source,nullptr);glCompileShader(shader);
    GLint ok=0;glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
    if(!ok) {
        GLint size=0;glGetShaderiv(shader,GL_INFO_LOG_LENGTH,&size);
        std::vector<char> log(size>0?size:1);glGetShaderInfoLog(shader,GLsizei(log.size()),nullptr,log.data());
        glDeleteShader(shader);throw std::runtime_error(std::string("GPU motion shader: ")+log.data());
    }
    const GLuint program=glCreateProgram();
    if(!program){glDeleteShader(shader);throw std::runtime_error("Cannot create common GPU motion program");}
    glAttachShader(program,shader);glLinkProgram(program);glDeleteShader(shader);
    glGetProgramiv(program,GL_LINK_STATUS,&ok);
    if(!ok) {
        GLint size=0;glGetProgramiv(program,GL_INFO_LOG_LENGTH,&size);
        std::vector<char> log(size>0?size:1);glGetProgramInfoLog(program,GLsizei(log.size()),nullptr,log.data());
        glDeleteProgram(program);throw std::runtime_error(std::string("GPU motion program: ")+log.data());
    }
    return program;
}
struct AffineUniforms {
    GLint macroblocks=-1;
    GLint mbWidth=-1;
    GLint imageSize=-1;
    GLint density=-1;
    GLint driftPixels=-1;
    GLint scaleStep=-1;
    GLint rotation=-1;
    GLint anchor=-1;
    void cache(GLuint program) {
        macroblocks=glGetUniformLocation(program,"macroblocks");
        mbWidth=glGetUniformLocation(program,"mbWidth");
        imageSize=glGetUniformLocation(program,"imageSize");
        density=glGetUniformLocation(program,"density");
        driftPixels=glGetUniformLocation(program,"driftPixels");
        scaleStep=glGetUniformLocation(program,"scaleStep");
        rotation=glGetUniformLocation(program,"rotation");
        anchor=glGetUniformLocation(program,"anchor");
    }
};
struct CoreUniforms : AffineUniforms {
    GLint codec=-1;
    GLint clearHistory=-1;
    GLint driftFirst=-1;
    GLint freezeMotion=-1;
    GLint hasAnalysis=-1;
    GLint handoffEligible=-1;
    GLint amount=-1;
    GLint historyWeight=-1;
    void cache(GLuint program) {
        AffineUniforms::cache(program);
        codec=glGetUniformLocation(program,"codec");
        clearHistory=glGetUniformLocation(program,"clearHistory");
        driftFirst=glGetUniformLocation(program,"driftFirst");
        freezeMotion=glGetUniformLocation(program,"freezeMotion");
        hasAnalysis=glGetUniformLocation(program,"hasAnalysis");
        handoffEligible=glGetUniformLocation(program,"handoffEligible");
        amount=glGetUniformLocation(program,"amount");
        historyWeight=glGetUniformLocation(program,"historyWeight");
    }
};
struct GeometryUniforms {
    GLint codec=-1;
    GLint macroblocks=-1;
    GLint mbWidth=-1;
    GLint mbHeight=-1;
    GLint grid=-1;
    GLint aggregation=-1;
    GLint fcode=-1;
    GLint deadZone=-1;
    GLint motionStep=-1;
    void cache(GLuint program) {
        codec=glGetUniformLocation(program,"codec");
        macroblocks=glGetUniformLocation(program,"macroblocks");
        mbWidth=glGetUniformLocation(program,"mbWidth");
        mbHeight=glGetUniformLocation(program,"mbHeight");
        grid=glGetUniformLocation(program,"grid");
        aggregation=glGetUniformLocation(program,"aggregation");
        fcode=glGetUniformLocation(program,"fcode");
        deadZone=glGetUniformLocation(program,"deadZone");
        motionStep=glGetUniformLocation(program,"motionStep");
    }
};
struct HandoffUniforms {
    GLint phase=-1;
    GLint slots=-1;
    GLint resetState=-1;
    GLint eligible=-1;
    GLint hasAnalysis=-1;
    GLint now=-1;
    GLint seconds=-1;
    void cache(GLuint program) {
        phase=glGetUniformLocation(program,"phase");
        slots=glGetUniformLocation(program,"slots");
        resetState=glGetUniformLocation(program,"resetState");
        eligible=glGetUniformLocation(program,"eligible");
        hasAnalysis=glGetUniformLocation(program,"hasAnalysis");
        now=glGetUniformLocation(program,"now");
        seconds=glGetUniformLocation(program,"seconds");
    }
};
void integer(GLint location,int value) {glUniform1i(location,value);}
void real(GLint location,float value) {glUniform1f(location,value);}
void pair(GLint location,double x,double y) {glUniform2d(location,x,y);}
}

struct GpuMotionController::Impl {
    GLuint core=0,geometry=0,drift=0,handoff=0;
    CoreUniforms coreUniforms;
    AffineUniforms driftUniforms;
    GeometryUniforms geometryUniforms;
    HandoffUniforms handoffUniforms;
    GLuint work=0,history=0,handoffState=0,anchorField=0;
    int width=0,height=0,codedWidth=0,codedHeight=0;
    Codec codec=Codec::MPEG4;
    bool resetPending=true;
    size_t capacity=0;
    // The provider must outlive the non-owning reference in the runtime.
    std::unique_ptr<GpuModProvider> legacy=createGpuLegacyModProvider();
    GpuModRuntime mods;
    GpuModCoordinator coordinator{gpuModProgramRequest};
    GpuMotionLooper looper;
    Impl(){mods.setLegacyProvider(legacy.get());}
    void release() noexcept {
        mods.releaseGL();looper.releaseGL();
        for(GLuint program:{core,geometry,drift,handoff})if(program)glDeleteProgram(program);
        for(GLuint buffer:{work,history,handoffState,anchorField})if(buffer)glDeleteBuffers(1,&buffer);
        core=geometry=drift=handoff=work=history=handoffState=anchorField=0;
        coreUniforms={};driftUniforms={};geometryUniforms={};handoffUniforms={};
        capacity=0;width=height=codedWidth=codedHeight=0;resetPending=true;
    }
};

GpuMotionController::GpuMotionController():impl_(std::make_unique<Impl>()) {}
GpuMotionController::~GpuMotionController() = default;

void GpuMotionController::setModCompiler(std::shared_ptr<GpuModCompiler> compiler) {
    impl_->coordinator.setCompiler(std::move(compiler));
}
Parameters GpuMotionController::resolveMods(const Parameters& p,int w,int h,
                                          std::uint64_t resetToken,bool enabled,const GpuModIntentValidator& stillWanted) {
    return impl_->coordinator.resolve(p,w,h,resetToken,enabled,
        [this,&stillWanted](unsigned bay,const ModSettings& setting,int width,int height,
               std::uint32_t program,std::uint32_t mix,std::uint32_t gate,std::string& error){
            return impl_->mods.activateBay(bay,setting,width,height,program,mix,gate,error,stillWanted);
        });
}
GpuModDelivery GpuMotionController::modStatus() const noexcept{return impl_->coordinator.status();}
std::vector<std::string> GpuMotionController::takeModDiagnostics(){return impl_->coordinator.takeDiagnostics();}

bool GpuMotionController::initialize(std::string& error) {
    if(impl_->core && impl_->geometry && impl_->drift && impl_->handoff){error.clear();return true;}
    try {
#if !defined(ISO_METAL_CODECS)
        if(!GLEW_VERSION_4_3 || !glDispatchCompute || !glUniform2d)
            throw std::runtime_error("GPU motion requires OpenGL 4.3 with double-precision shader arithmetic");
#endif
        StorageState state;
        impl_->core=compile(coreSource);impl_->geometry=compile(geometrySource);
        impl_->drift=compile(driftSource);impl_->handoff=compile(handoffSource);
        impl_->coreUniforms.cache(impl_->core);impl_->geometryUniforms.cache(impl_->geometry);
        impl_->driftUniforms.cache(impl_->drift);impl_->handoffUniforms.cache(impl_->handoff);
        error.clear();return true;
    } catch(const std::exception& e) {impl_->release();error=e.what();return false;}
}

bool GpuMotionController::supports(const Parameters& p,std::string* reason) {
    for(unsigned bay=0;bay<ModBayCount;++bay){
        const int id=p.mod(bay).experiment;
        if(id && !(id>=100?gpuNativeModSupported(id):gpuLegacyModSupported(id))){
            if(reason)*reason="Selected GPU Mod has not passed the compatibility gate";
            return false;
        }
    }
    if(reason)reason->clear();return true;
}

bool GpuMotionController::process(const GpuMotionView& v,const Parameters& p,
                                  double dt,std::string& error) {
    try {
        if(!supports(p,&error) || !initialize(error))return false;
        if((v.codec!=Codec::MPEG4 && v.codec!=Codec::MPEG2) || !v.sourceBuffer || !v.destinationBuffer ||
           v.sourceBuffer==v.destinationBuffer || (v.codec==Codec::MPEG2 && !v.metadataBuffer) ||
           v.width<16 || v.height<16 || v.width>8192 || v.height>8192 ||
           (v.width&1) || (v.height&1) || int64_t(v.width)*v.height>16*1024*1024 ||
           v.codedWidth!=((v.width+15)/16)*16 || v.codedHeight!=((v.height+15)/16)*16)
            throw std::runtime_error("Invalid GPU motion view");
        StorageState state;
        const int mw=v.codedWidth/16,mh=v.codedHeight/16,mb=mw*mh;
        const size_t bytes=size_t(mb)*4*4*sizeof(int32_t);
        auto& s=*impl_;
        for(GLuint* buffer:{&s.work,&s.history,&s.handoffState,&s.anchorField}){
            if(!*buffer)glGenBuffers(1,buffer);
            if(!*buffer)throw std::runtime_error("Cannot allocate common GPU motion buffers");
        }
        if(s.capacity<bytes) {
            GLint64 maximum=0;glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE,&maximum);
            if(bytes+64>size_t(maximum))throw std::runtime_error("GPU motion field exceeds the driver's storage buffer limit");
            for(GLuint buffer:{s.work,s.history,s.handoffState,s.anchorField}){
                glBindBuffer(GL_SHADER_STORAGE_BUFFER,buffer);
                const GLsizeiptr size=GLsizeiptr(bytes+(buffer==s.handoffState?64:0));
                glBufferData(GL_SHADER_STORAGE_BUFFER,size,nullptr,GL_DYNAMIC_COPY);
                GLint64 actual=0;glGetBufferParameteri64v(GL_SHADER_STORAGE_BUFFER,GL_BUFFER_SIZE,&actual);
                if(actual!=size)throw std::runtime_error("Incomplete common GPU motion storage");
            }
            if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("Cannot allocate common GPU motion storage");
            s.capacity=bytes;s.resetPending=true;
        }
        if(s.width!=v.width || s.height!=v.height || s.codedWidth!=v.codedWidth ||
           s.codedHeight!=v.codedHeight || s.codec!=v.codec || v.intra)s.resetPending=true;
        s.width=v.width;s.height=v.height;s.codedWidth=v.codedWidth;s.codedHeight=v.codedHeight;s.codec=v.codec;
        if(v.resetLoop)s.looper.reset(p.mosh.captureLoopState,p.mosh.playbackLoopState,true,p.mosh.captureOnlyState);
        if(!s.mods.prepare(p,mw,mh,s.resetPending,error) ||
           !s.looper.prepare(p.mosh,v.width,v.height,v.active,v.changeMotion,error))return false;
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER,0,v.sourceBuffer);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER,1,v.metadataBuffer?v.metadataBuffer:v.sourceBuffer);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER,2,s.work);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER,3,s.history);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER,4,v.destinationBuffer);
        // No analysis read occurs when hasAnalysis is false; bind an owned
        // sufficiently large buffer anyway so the block is always complete.
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER,5,v.analysisControlBuffer?v.analysisControlBuffer:s.work);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER,6,s.handoffState);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER,7,s.anchorField);
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        if(!std::isfinite(dt))dt=1.0/30.0;
        dt=std::clamp(dt,1.0/240.0,.25);
        const float hold=v.changeMotion?safe(p.motionHold,.35f,0,1):0;
        const float weight=hold<=0?0:hold>=1?1:std::pow(hold,float(dt*30.0));
        const float dx=v.changeMotion?float(safe(p.driftX,0,-2,2)*v.width*dt):0;
        const float dy=v.changeMotion?float(safe(p.driftY,0,-2,2)*v.height*dt):0;
        constexpr double ln2=.6931471805599453094;
        const double sx=v.changeMotion?std::expm1(-safe(p.scaleDriftX,0,-4,4)*ln2*dt):0;
        const double sy=v.changeMotion?std::expm1(-safe(p.scaleDriftY,0,-4,4)*ln2*dt):0;
        const double angle=v.changeMotion?safe(p.rotationDegreesPerSecond,0,-360,360)*.01745329251994329577*dt:0;
        const auto& route=SignalRoutes[p.signalOrder<SignalRoutes.size()?p.signalOrder:0].stages;
        const GLuint groups=GLuint((mb*4+63)/64);
        glUseProgram(s.handoff);
        integer(s.handoffUniforms.phase,0);integer(s.handoffUniforms.slots,mb*4);
        integer(s.handoffUniforms.resetState,s.resetPending?1:0);integer(s.handoffUniforms.eligible,v.handoffEligible?1:0);
        integer(s.handoffUniforms.hasAnalysis,v.analysisControlBuffer?1:0);
        glUniform1d(s.handoffUniforms.now,v.timestampSeconds);
        const double handoffSeconds=p.detectCut?safe(p.motionHandoffSeconds,0,0,MaxMotionHandoffSeconds):0;
        glUniform1d(s.handoffUniforms.seconds,handoffSeconds);
        glDispatchCompute(1,1,1);glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        // Phase 0 always clears/updates the controller. At zero effective
        // duration it also clears the anchor-copy flag, making phase 1 empty.
        if(handoffSeconds>0){
            integer(s.handoffUniforms.phase,1);glDispatchCompute(groups,1,1);glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        }
        const auto affine=[&](const AffineUniforms& uniforms){
            integer(uniforms.macroblocks,mb);integer(uniforms.mbWidth,mw);
            glUniform2i(uniforms.imageSize,v.width,v.height);
            real(uniforms.density,v.changeMotion?safe(p.density,1,0,1):0);
            pair(uniforms.driftPixels,dx,dy);pair(uniforms.scaleStep,sx,sy);
            pair(uniforms.rotation,std::cos(angle)-1.0,std::sin(angle));
            pair(uniforms.anchor,(1.0+safe(p.driftAnchorX,0,-1,1))*(.5*v.width),
                                   (1.0+safe(p.driftAnchorY,0,-1,1))*(.5*v.height));
        };
        glUseProgram(s.core);affine(s.coreUniforms);
        integer(s.coreUniforms.codec,int(v.codec));integer(s.coreUniforms.clearHistory,s.resetPending?1:0);
        integer(s.coreUniforms.driftFirst,route.front()==SignalStage::Drift?1:0);
        integer(s.coreUniforms.freezeMotion,v.changeMotion&&p.freezeMotion?1:0);
        integer(s.coreUniforms.hasAnalysis,v.analysisControlBuffer?1:0);
        integer(s.coreUniforms.handoffEligible,v.handoffEligible?1:0);
        real(s.coreUniforms.amount,v.changeMotion?safe(p.motionAmount,1.5f,-8,8):1);real(s.coreUniforms.historyWeight,weight);
        glDispatchCompute(groups,1,1);glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        const bool lateDrift=route.front()!=SignalStage::Drift && v.changeMotion &&
            safe(p.density,1,0,1)>0 && (dx || dy || sx || sy || angle);
        for(const auto stage:route){
            if(stage==SignalStage::Drift && lateDrift){
                glUseProgram(s.drift);affine(s.driftUniforms);
                glDispatchCompute(groups,1,1);glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
            }else if(stage==SignalStage::Mods && v.changeMotion && p.hasActiveMod()){
                if(!s.mods.process(s.work,!v.intra,error,true))return false;
            }else if(stage==SignalStage::Looper){
                if(!s.looper.process(s.work,!v.intra,route.back()==SignalStage::Looper,error))return false;
            }
        }
        glUseProgram(s.geometry);
        integer(s.geometryUniforms.codec,int(v.codec));integer(s.geometryUniforms.macroblocks,mb);
        integer(s.geometryUniforms.mbWidth,mw);integer(s.geometryUniforms.mbHeight,mh);
        integer(s.geometryUniforms.grid,v.changeMotion?std::clamp(p.mosh.motionGrid,1,8):1);
        integer(s.geometryUniforms.aggregation,std::clamp(p.mosh.gridAggregation,0,2));
        integer(s.geometryUniforms.fcode,std::clamp(v.fcode,1,7));
        glUniform1d(s.geometryUniforms.deadZone,v.changeMotion?safe(p.mosh.deadZone,0,0,32):0);
        glUniform1d(s.geometryUniforms.motionStep,v.changeMotion?safe(p.mosh.motionStep,0,0,32):0);
        glDispatchCompute(groups,1,1);glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("Common GPU motion dispatch failed");
        s.resetPending=false;error.clear();return true;
    } catch(const std::exception& e) {impl_->resetPending=true;error=e.what();return false;}
}

void GpuMotionController::reset() noexcept {impl_->resetPending=true;impl_->mods.reset();}
void GpuMotionController::restart(bool preserveLooper) noexcept {reset();if(!preserveLooper)impl_->looper.clear();}
void GpuMotionController::releaseGL() noexcept {impl_->release();}
int GpuMotionController::recordedCountForControlEvent(std::string& error){return impl_->looper.recordedCountForControlEvent(error);}
uint64_t GpuMotionController::allocatedBytes()const noexcept {
    return (impl_->capacity?uint64_t(impl_->capacity)*4+64:0)+impl_->mods.allocatedBytes()+impl_->looper.allocatedBytes();
}

} // namespace iso
#endif // !__APPLE__
