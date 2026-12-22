#include "GpuMotionLooper.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>

#if !defined(__APPLE__) || defined(ISO_METAL_CODECS)
#include "ComputeAPI.hpp"
#include "looper/EmbeddedGpuMotionLooper.hpp"

namespace iso {
namespace {
constexpr std::uint64_t CaptureLimit=128u*1024u*1024u;
constexpr GLsizeiptr StateBytes=128;
struct StateGuard {
    GLint program=0,generic=0,copyRead=0,copyWrite=0;
    std::array<GLint,4> names{};
    std::array<GLint64,4> starts{},sizes{};
    StateGuard(){
        glGetIntegerv(GL_CURRENT_PROGRAM,&program);
        glGetIntegerv(GL_SHADER_STORAGE_BUFFER_BINDING,&generic);
        glGetIntegerv(GL_COPY_READ_BUFFER_BINDING,&copyRead);
        glGetIntegerv(GL_COPY_WRITE_BUFFER_BINDING,&copyWrite);
        for(GLuint i=0;i<names.size();++i){
            glGetIntegeri_v(GL_SHADER_STORAGE_BUFFER_BINDING,i,&names[i]);
            glGetInteger64i_v(GL_SHADER_STORAGE_BUFFER_START,i,&starts[i]);
            glGetInteger64i_v(GL_SHADER_STORAGE_BUFFER_SIZE,i,&sizes[i]);
        }
    }
    ~StateGuard(){
        for(GLuint i=0;i<names.size();++i){
            if(names[i]&&sizes[i]>0)glBindBufferRange(GL_SHADER_STORAGE_BUFFER,i,GLuint(names[i]),GLintptr(starts[i]),GLsizeiptr(sizes[i]));
            else glBindBufferBase(GL_SHADER_STORAGE_BUFFER,i,GLuint(names[i]));
        }
        glBindBuffer(GL_SHADER_STORAGE_BUFFER,GLuint(generic));
        glBindBuffer(GL_COPY_READ_BUFFER,GLuint(copyRead));
        glBindBuffer(GL_COPY_WRITE_BUFFER,GLuint(copyWrite));
        glUseProgram(GLuint(program));
    }
};
float finite(float value,float fallback,float low,float high){
    return std::isfinite(value)?std::clamp(value,low,high):fallback;
}
void check(const char* operation){
    const auto error=glGetError();
    if(error!=GL_NO_ERROR)throw std::runtime_error(std::string(operation)+": OpenGL error "+std::to_string(error));
}
GLuint compile(const char* source){
    GLuint shader=glCreateShader(GL_COMPUTE_SHADER),program=0;
    if(!shader)throw std::runtime_error("Cannot create GPU Looper shader");
    try{
        glShaderSource(shader,1,&source,nullptr);glCompileShader(shader);
        GLint ok=0;glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
        if(!ok){GLint size=0;glGetShaderiv(shader,GL_INFO_LOG_LENGTH,&size);
            std::vector<char> log(size>0?size:1);glGetShaderInfoLog(shader,GLsizei(log.size()),nullptr,log.data());
            throw std::runtime_error(std::string("GPU Looper shader: ")+log.data());}
        program=glCreateProgram();if(!program)throw std::runtime_error("Cannot create GPU Looper program");
        glAttachShader(program,shader);glLinkProgram(program);glGetProgramiv(program,GL_LINK_STATUS,&ok);
        if(!ok){GLint size=0;glGetProgramiv(program,GL_INFO_LOG_LENGTH,&size);
            std::vector<char> log(size>0?size:1);glGetProgramInfoLog(program,GLsizei(log.size()),nullptr,log.data());
            throw std::runtime_error(std::string("GPU Looper program: ")+log.data());}
        glDeleteShader(shader);return program;
    }catch(...){glDeleteShader(shader);if(program)glDeleteProgram(program);throw;}
}
struct ControlUniforms {
    GLint phase=-1;
    GLint capture_token=-1;
    GLint playback_token=-1;
    GLint background_token=-1;
    GLint preserve_capture=-1;
    GLint active_frame=-1;
    GLint change_motion=-1;
    GLint geometry_active=-1;
    GLint finish_at_looper=-1;
    GLint requested_capacity=-1;
    GLint direction=-1;
    GLint donor_mix=-1;
    GLint loop_speed=-1;
    void cache(GLuint program) {
        phase=glGetUniformLocation(program,"phase");
        capture_token=glGetUniformLocation(program,"capture_token");
        playback_token=glGetUniformLocation(program,"playback_token");
        background_token=glGetUniformLocation(program,"background_token");
        preserve_capture=glGetUniformLocation(program,"preserve_capture");
        active_frame=glGetUniformLocation(program,"active_frame");
        change_motion=glGetUniformLocation(program,"change_motion");
        geometry_active=glGetUniformLocation(program,"geometry_active");
        finish_at_looper=glGetUniformLocation(program,"finish_at_looper");
        requested_capacity=glGetUniformLocation(program,"requested_capacity");
        direction=glGetUniformLocation(program,"direction");
        donor_mix=glGetUniformLocation(program,"donor_mix");
        loop_speed=glGetUniformLocation(program,"loop_speed");
    }
};
struct CaptureUniforms {
    GLint macroblocks=-1;
    GLint field_present=-1;
    GLint mode=-1;
    void cache(GLuint program) {
        macroblocks=glGetUniformLocation(program,"macroblocks");
        field_present=glGetUniformLocation(program,"field_present");
        mode=glGetUniformLocation(program,"mode");
    }
};
struct PlayUniforms {
    GLint macroblocks=-1;
    GLint field_present=-1;
    GLint donor_mix=-1;
    void cache(GLuint program) {
        macroblocks=glGetUniformLocation(program,"macroblocks");
        field_present=glGetUniformLocation(program,"field_present");
        donor_mix=glGetUniformLocation(program,"donor_mix");
    }
};
void integer(GLint location,int value){glUniform1i(location,value);}
void real(GLint location,double value){glUniform1d(location,value);}
void token(GLint location,std::uint64_t value){
    glUniform2ui(location,GLuint(value),GLuint(value>>32));
}
}

struct GpuMotionLooper::Impl {
    GLuint control=0,capture=0,play=0,state=0,captured=0,pinned=0;
    ControlUniforms controlUniforms;
    CaptureUniforms captureUniforms;
    PlayUniforms playUniforms;
    std::uint64_t capturedBytes=0,pinnedBytes=0,readbackBytes=0;
    GLint64 maxStorage=0;std::array<GLint,2> maxGroups{};
    int width=0,height=0,blocks=0;
    IsoMoshControls controls=iso_mosh_controls_defaults();
    bool active=false,changeMotion=false,clearPending=false,resetPending=false,preserveCapture=true,eventHistory=false;
    std::uint64_t resetCapture=0,resetPlayback=0,resetBackground=0,lastBackground=0;

    ~Impl(){release();}
    void release() noexcept{
        for(GLuint program:{control,capture,play})if(program)glDeleteProgram(program);
        for(GLuint buffer:{state,captured,pinned})if(buffer)glDeleteBuffers(1,&buffer);
        control=capture=play=state=captured=pinned=0;
        controlUniforms={};captureUniforms={};playUniforms={};
        capturedBytes=pinnedBytes=0;width=height=blocks=0;lastBackground=0;eventHistory=false;
    }
    void barrier(){glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT|GL_BUFFER_UPDATE_BARRIER_BIT);}
    void dispatch(std::uint64_t count){
        if(!count)return;
        const auto groups=(count+63)/64;
        const auto x=std::min(groups,std::uint64_t(maxGroups[0]));
        const auto y=(groups+x-1)/x;
        if(y>std::uint64_t(maxGroups[1]))throw std::runtime_error("GPU Looper dispatch exceeds driver workgroup limits");
        glDispatchCompute(GLuint(x),GLuint(y),1);barrier();
    }
    void phase(int value){
        glUseProgram(control);integer(controlUniforms.phase,value);
        glDispatchCompute(1,1,1);barrier();
    }
    void bind(){
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER,1,state);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER,2,captured);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER,3,pinned);
    }
    void allocate(GLuint& buffer,std::uint64_t& current,std::uint64_t bytes,bool preserve){
        if(current>=bytes)return;
        if(bytes>CaptureLimit||bytes>std::uint64_t(maxStorage))
            throw std::runtime_error("GPU Looper recording exceeds the native 128-MiB or driver SSBO limit");
        GLuint next=0;glGenBuffers(1,&next);
        try{
            if(!next)throw std::runtime_error("Cannot allocate GPU Looper buffer");
            glBindBuffer(GL_COPY_WRITE_BUFFER,next);
            glBufferData(GL_COPY_WRITE_BUFFER,GLsizeiptr(bytes),nullptr,GL_DYNAMIC_COPY);
            GLint64 actual=0;glGetBufferParameteri64v(GL_COPY_WRITE_BUFFER,GL_BUFFER_SIZE,&actual);
            if(actual!=GLint64(bytes))throw std::runtime_error("Incomplete GPU Looper allocation");
            if(preserve&&buffer&&current>4){
                glBindBuffer(GL_COPY_READ_BUFFER,buffer);
                glCopyBufferSubData(GL_COPY_READ_BUFFER,GL_COPY_WRITE_BUFFER,0,0,GLsizeiptr(std::min(current,bytes)));
            }
            check("Allocate GPU Looper storage");
        }catch(...){if(next)glDeleteBuffers(1,&next);throw;}
        if(buffer)glDeleteBuffers(1,&buffer);
        buffer=next;current=bytes;barrier();
    }
    void dropStorage(){
        for(GLuint buffer:{captured,pinned})if(buffer)glDeleteBuffers(1,&buffer);
        captured=pinned=0;capturedBytes=pinnedBytes=0;
        allocate(captured,capturedBytes,4,false);allocate(pinned,pinnedBytes,4,false);
        bind();
    }
};

GpuMotionLooper::GpuMotionLooper():impl_(std::make_unique<Impl>()){}
GpuMotionLooper::~GpuMotionLooper()=default;
bool GpuMotionLooper::initialize(std::string& error){
    if(impl_->state){error.clear();return true;}
    try{
#if !defined(ISO_METAL_CODECS)
        if(!GLEW_VERSION_4_3||!glDispatchCompute||!glUniform1d)
            throw std::runtime_error("GPU Motion Looper requires OpenGL 4.3");
#endif
        StateGuard guard;auto& s=*impl_;
        glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE,&s.maxStorage);
        glGetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_COUNT,0,&s.maxGroups[0]);
        glGetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_COUNT,1,&s.maxGroups[1]);
        if(s.maxStorage<StateBytes||s.maxGroups[0]<1||s.maxGroups[1]<1)
            throw std::runtime_error("Invalid GPU Looper storage/workgroup limits");
        s.control=compile(looper_shaders::control);s.capture=compile(looper_shaders::capture);s.play=compile(looper_shaders::play);
        s.controlUniforms.cache(s.control);s.captureUniforms.cache(s.capture);s.playUniforms.cache(s.play);
        glGenBuffers(1,&s.state);if(!s.state)throw std::runtime_error("Cannot allocate GPU Looper state");
        const std::array<std::uint32_t,StateBytes/4> zero{};
        glBindBuffer(GL_COPY_WRITE_BUFFER,s.state);glBufferData(GL_COPY_WRITE_BUFFER,StateBytes,zero.data(),GL_DYNAMIC_COPY);
        s.allocate(s.captured,s.capturedBytes,4,false);s.allocate(s.pinned,s.pinnedBytes,4,false);
        check("Initialize GPU Looper");error.clear();return true;
    }catch(const std::exception& e){impl_->release();error=e.what();return false;}
}
bool GpuMotionLooper::prepare(const IsoMoshControls& controls,int width,int height,bool active,
                             bool changeMotion,std::string& error){
    try{
        if(width<1||height<1||width>8192||height>8192||std::uint64_t(width)*height>16u*1024u*1024u)
            throw std::runtime_error("Invalid GPU Looper field dimensions");
        if(!initialize(error))return false;
        auto& s=*impl_;
        if(s.width!=width||s.height!=height){
            s.width=width;s.height=height;s.blocks=((width+15)/16)*((height+15)/16);s.clearPending=true;
        }
        // A steady preparation changes only CPU controls. Preserve the full
        // guard (including copy bindings) around initialization/reset work.
        if(s.clearPending||s.resetPending){
            StateGuard guard;s.bind();
            if(s.clearPending){s.phase(3);s.dropStorage();s.clearPending=false;}
            if(s.resetPending){
                glUseProgram(s.control);token(s.controlUniforms.capture_token,s.resetCapture);
                token(s.controlUniforms.playback_token,s.resetPlayback);token(s.controlUniforms.background_token,s.resetBackground);
                integer(s.controlUniforms.preserve_capture,s.preserveCapture?1:0);s.phase(2);
                if(!s.preserveCapture)s.dropStorage();
                s.lastBackground=s.resetBackground;s.resetPending=false;
            }
        }
        s.controls=controls;
        s.controls.motionGrid=std::clamp(controls.motionGrid,1,8);
        s.controls.motionStep=finite(controls.motionStep,0,0,32);
        s.controls.deadZone=finite(controls.deadZone,0,0,32);
        s.controls.motionLoopLength=std::clamp(controls.motionLoopLength,1,120);
        s.controls.motionLoopSpeed=finite(controls.motionLoopSpeed,1,0,4);
        s.controls.motionLoopDirection=std::clamp(controls.motionLoopDirection,0,2);
        s.controls.motionDonorMix=finite(controls.motionDonorMix,1,0,1);
        s.active=active;s.changeMotion=changeMotion;
        check("Prepare GPU Looper");error.clear();return true;
    }catch(const std::exception& e){error=e.what();return false;}
}
bool GpuMotionLooper::process(std::uint32_t fieldBuffer,bool hasForwardFeature,bool finishAtLooper,std::string& error){
    try{
        auto& s=*impl_;
        if(!s.state||s.blocks<1)throw std::runtime_error("GPU Looper frame was not prepared");
        if(hasForwardFeature&&(!fieldBuffer||!glIsBuffer(fieldBuffer)))throw std::runtime_error("Invalid GPU Looper field");
        StateGuard guard;
        const auto& c=s.controls;
        const bool pinPossible=iso_mosh_loop_press(c.captureOnlyState)!=iso_mosh_loop_press(s.lastBackground);
        s.eventHistory=s.eventHistory||c.captureLoopState||c.captureOnlyState||c.playbackLoopState;
        if(s.eventHistory||s.capturedBytes>4){
            const auto bytes=std::uint64_t(s.blocks)*4*4*std::uint64_t(c.motionLoopLength);
            s.allocate(s.captured,s.capturedBytes,bytes,true);
            if(pinPossible)s.allocate(s.pinned,s.pinnedBytes,s.capturedBytes,true);
        }
        s.bind();glBindBufferBase(GL_SHADER_STORAGE_BUFFER,0,hasForwardFeature?fieldBuffer:s.state);
        glUseProgram(s.control);
        integer(s.controlUniforms.active_frame,s.active?1:0);integer(s.controlUniforms.change_motion,s.changeMotion?1:0);
        integer(s.controlUniforms.geometry_active,c.motionGrid>1||c.motionStep>0||c.deadZone>0);
        integer(s.controlUniforms.finish_at_looper,finishAtLooper?1:0);
        integer(s.controlUniforms.requested_capacity,c.motionLoopLength);
        integer(s.controlUniforms.direction,c.motionLoopDirection);
        real(s.controlUniforms.donor_mix,c.motionDonorMix);real(s.controlUniforms.loop_speed,c.motionLoopSpeed);
        token(s.controlUniforms.capture_token,c.captureLoopState);token(s.controlUniforms.playback_token,c.playbackLoopState);
        token(s.controlUniforms.background_token,c.captureOnlyState);s.phase(0);
        // With no event history and only the initial four-byte placeholders,
        // no capture or donor can exist. Keep both control phases: they publish
        // tokens, commands and draw state even when the data kernels are empty.
        const bool dataMayBeNeeded=s.eventHistory || s.capturedBytes>4 || s.pinnedBytes>4 || pinPossible;
        if(dataMayBeNeeded){
            glUseProgram(s.capture);integer(s.captureUniforms.macroblocks,s.blocks);integer(s.captureUniforms.field_present,hasForwardFeature?1:0);
            if(pinPossible){integer(s.captureUniforms.mode,0);s.dispatch(s.capturedBytes/4);}
            integer(s.captureUniforms.mode,1);s.dispatch(std::uint64_t(s.blocks)*4);
        }
        s.phase(1);
        if(dataMayBeNeeded){
            glUseProgram(s.play);integer(s.playUniforms.macroblocks,s.blocks);integer(s.playUniforms.field_present,hasForwardFeature?1:0);
            real(s.playUniforms.donor_mix,c.motionDonorMix);s.dispatch(std::uint64_t(s.blocks)*4);
        }
        s.lastBackground=c.captureOnlyState;
        check("Process GPU Looper");error.clear();return true;
    }catch(const std::exception& e){error=e.what();return false;}
}
void GpuMotionLooper::clear() noexcept{impl_->clearPending=true;}
void GpuMotionLooper::reset(std::uint64_t capture,std::uint64_t playback,bool preserveCapture,std::uint64_t captureOnly) noexcept{
    auto& s=*impl_;s.resetPending=true;s.preserveCapture=preserveCapture;
    s.resetCapture=capture;s.resetPlayback=playback;s.resetBackground=captureOnly;
}
void GpuMotionLooper::releaseGL() noexcept{impl_->release();}
int GpuMotionLooper::recordedCountForControlEvent(std::string& error){
    if(!impl_->state||impl_->clearPending||(impl_->resetPending&&!impl_->preserveCapture)){error.clear();return 0;}
    try{
        StateGuard guard;GLint count=0;
        glBindBuffer(GL_COPY_READ_BUFFER,impl_->state);
        glGetBufferSubData(GL_COPY_READ_BUFFER,4,4,&count);
        impl_->readbackBytes+=4;
        check("Read GPU Looper control state");error.clear();return count;
    }catch(const std::exception& e){error=e.what();return -1;}
}
std::uint64_t GpuMotionLooper::controlReadbackBytes()const noexcept{return impl_->readbackBytes;}
std::uint32_t GpuMotionLooper::stateBuffer()const noexcept{return impl_->state;}
std::uint64_t GpuMotionLooper::allocatedBytes()const noexcept{return (impl_->state?StateBytes:0)+impl_->capturedBytes+impl_->pinnedBytes;}
}
#else
namespace iso {
struct GpuMotionLooper::Impl{};
GpuMotionLooper::GpuMotionLooper():impl_(std::make_unique<Impl>()){}
GpuMotionLooper::~GpuMotionLooper()=default;
bool GpuMotionLooper::initialize(std::string& e){e="GPU Motion Looper requires OpenGL 4.3";return false;}
bool GpuMotionLooper::prepare(const IsoMoshControls&,int,int,bool,bool,std::string& e){return initialize(e);}
bool GpuMotionLooper::process(std::uint32_t,bool,bool,std::string& e){return initialize(e);}
void GpuMotionLooper::clear()noexcept{}
void GpuMotionLooper::reset(std::uint64_t,std::uint64_t,bool,std::uint64_t)noexcept{}
void GpuMotionLooper::releaseGL()noexcept{}
int GpuMotionLooper::recordedCountForControlEvent(std::string& e){initialize(e);return -1;}
std::uint64_t GpuMotionLooper::controlReadbackBytes()const noexcept{return 0;}
std::uint32_t GpuMotionLooper::stateBuffer()const noexcept{return 0;}
std::uint64_t GpuMotionLooper::allocatedBytes()const noexcept{return 0;}
}
#endif
