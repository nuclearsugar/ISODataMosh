#include "GpuLegacyMods.hpp"
#include "../GpuModCompiler.hpp"
#if !defined(__APPLE__) || defined(ISO_METAL_CODECS)
#include "../../ComputeAPI.hpp"
#endif
#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>
#include <vector>

#if defined(__APPLE__) && !defined(ISO_METAL_CODECS)
namespace iso {bool gpuLegacyModSupported(int)noexcept{return false;}std::unique_ptr<GpuModProvider> createGpuLegacyModProvider(bool){return {};}}
#else
namespace iso {
namespace {
const char* shaderSource=
#include "LegacyShader.inc"
;
constexpr std::array<int,52> implemented{{1,2,3,4,5,7,8,9,11,13,14,15,16,17,18,19,20,21,22,23,24,25,27,29,30,31,33,35,37,38,40,41,44,45,47,50,51,55,56,57,58,59,60,63,64,67,68,69,71,72,73,74}};
bool exists(int id){return std::find(implemented.begin(),implemented.end(),id)!=implemented.end();}
bool temporal(int id){return id==1||id==3||id==4||id==9||id==23||id==71||id==72;}
bool lengthControl(int id){return temporal(id)||id==27;}
int originalLength(int id){return id==1||id==23?10:id==27?5:20;}
bool parallelCells(int id){
    // These scripts have independent per-cell arithmetic. Their small ordered
    // history/gesture state is advanced once, before the parallel cell pass.
    switch(id){case 1:case 2:case 3:case 4:case 5:case 7:case 8:case 9:
    case 11:case 13:case 14:case 15:case 16:case 17:case 18:case 19:case 20:
    case 21:case 22:case 23:case 24:case 25:case 27:case 29:case 30:case 31:
    case 33:case 35:case 37:case 38:case 40:case 41:case 44:case 45:case 47:
    case 50:case 51:case 55:case 56:case 57:case 58:case 59:case 60:case 63:
    case 64:case 67:case 68:case 69:case 71:case 72:case 73:case 74:return true;
    default:return false;}
}
bool parallelReduction(int id){return id==3||id==4||id==5||id==14||id==71||id==72||id==73||id==74;}
struct Guard {
    GLint program=0,generic=0;std::array<GLint,8> names{};
    std::array<GLint64,8> starts{},sizes{};
    Guard(){glGetIntegerv(GL_CURRENT_PROGRAM,&program);glGetIntegerv(GL_SHADER_STORAGE_BUFFER_BINDING,&generic);
        for(GLuint i=0;i<8;++i){glGetIntegeri_v(GL_SHADER_STORAGE_BUFFER_BINDING,i,&names[i]);glGetInteger64i_v(GL_SHADER_STORAGE_BUFFER_START,i,&starts[i]);glGetInteger64i_v(GL_SHADER_STORAGE_BUFFER_SIZE,i,&sizes[i]);}}
    ~Guard(){for(GLuint i=0;i<8;++i){if(names[i]&&sizes[i]>0)glBindBufferRange(GL_SHADER_STORAGE_BUFFER,i,GLuint(names[i]),GLintptr(starts[i]),GLsizeiptr(sizes[i]));else glBindBufferBase(GL_SHADER_STORAGE_BUFFER,i,GLuint(names[i]));}
        glBindBuffer(GL_SHADER_STORAGE_BUFFER,GLuint(generic));glUseProgram(GLuint(program));}
};
void ensure(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
GLuint compile(){return buildGpuModProgram(gpuModProgramRequest(GpuModLegacyKey));}
GLuint buffer(std::size_t bytes){
    GLuint id=0;glGenBuffers(1,&id);
    // Consume the error belonging to this failed candidate allocation. Leaving
    // it latched would falsely fail the previous Mod's next healthy dispatch.
    if(!id){(void)glGetError();throw std::runtime_error("create GPU legacy history");}
    glBindBuffer(GL_SHADER_STORAGE_BUFFER,id);glBufferData(GL_SHADER_STORAGE_BUFFER,GLsizeiptr(bytes),nullptr,GL_DYNAMIC_COPY);
    const auto error=glGetError();
    if(error!=GL_NO_ERROR){glDeleteBuffers(1,&id);throw std::runtime_error("allocate GPU legacy history");}return id;
}
struct Bay {
    GpuModReset reset{};IsoScriptControls previous=iso_script_controls_default();bool haveControls=false;
    GLuint state=0,history=0,aux=0;int capacity=1;std::size_t historyAllocated=0,auxAllocated=0;
    void release(){if(state)glDeleteBuffers(1,&state);if(history)glDeleteBuffers(1,&history);if(aux)glDeleteBuffers(1,&aux);state=history=aux=0;historyAllocated=auxAllocated=0;haveControls=false;}
};
struct LegacyUniforms {
    GLint script_id=-1;
    GLint width=-1;
    GLint height=-1;
    GLint capacity=-1;
    GLint native_long32=-1;
    GLint seed=-1;
    GLint operation=-1;
    GLint previous_capacity=-1;
    GLint use_schedule=-1;
    GLint schedule_offset=-1;
    GLint customize=-1;
    GLint effect_active=-1;
    GLint held=-1;
    GLint deactivated=-1;
    GLint burst_frame=-1;
    GLint reverse_displacement=-1;
    GLint length_frames=-1;
    GLint automatic_epoch=-1;
    GLint gesture_epoch=-1;
    GLint trigger_press=-1;
    GLint amount=-1;
    GLint threshold=-1;
    GLint percent=-1;
    GLint feedback=-1;
    void cache(GLuint program){
        script_id=glGetUniformLocation(program,"script_id");
        width=glGetUniformLocation(program,"width");
        height=glGetUniformLocation(program,"height");
        capacity=glGetUniformLocation(program,"capacity");
        native_long32=glGetUniformLocation(program,"native_long32");
        seed=glGetUniformLocation(program,"seed");
        operation=glGetUniformLocation(program,"operation");
        previous_capacity=glGetUniformLocation(program,"previous_capacity");
        use_schedule=glGetUniformLocation(program,"use_schedule");
        schedule_offset=glGetUniformLocation(program,"schedule_offset");
        customize=glGetUniformLocation(program,"customize");
        effect_active=glGetUniformLocation(program,"effect_active");
        held=glGetUniformLocation(program,"held");
        deactivated=glGetUniformLocation(program,"deactivated");
        burst_frame=glGetUniformLocation(program,"burst_frame");
        reverse_displacement=glGetUniformLocation(program,"reverse_displacement");
        length_frames=glGetUniformLocation(program,"length_frames");
        automatic_epoch=glGetUniformLocation(program,"automatic_epoch");
        gesture_epoch=glGetUniformLocation(program,"gesture_epoch");
        trigger_press=glGetUniformLocation(program,"trigger_press");
        amount=glGetUniformLocation(program,"amount");
        threshold=glGetUniformLocation(program,"threshold");
        percent=glGetUniformLocation(program,"percent");
        feedback=glGetUniformLocation(program,"feedback");
    }
};
class Provider final:public GpuModProvider {
    GLuint program_=0;std::array<Bay,3> bays_,candidates_;std::array<GLuint,3> candidatePrograms_{};bool nativeLong32_,ownsProgram_=false,asynchronous_=false;
    LegacyUniforms uniforms_;std::array<LegacyUniforms,3> candidateUniforms_{};
    void integer(GLint location,int x){glUniform1i(location,x);}
    void unsignedInteger(GLint location,uint32_t x){glUniform1ui(location,x);}
    void real(GLint location,double x){glUniform1d(location,x);}
    void bind(Bay& b){glUseProgram(program_);
        // Reset/reload/reseed operations do not read the motion or schedule
        // branches, but Metal still validates every declared resource. Supply
        // owned, adequately sized placeholders when no frame is being encoded.
        // process() replaces these with actual fields before any effect pass.
        for(GLuint slot:{0u,1u,7u})glBindBufferBase(GL_SHADER_STORAGE_BUFFER,slot,b.state);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER,2,b.state);glBindBufferBase(GL_SHADER_STORAGE_BUFFER,3,b.history);glBindBufferBase(GL_SHADER_STORAGE_BUFFER,4,b.aux);
        integer(uniforms_.script_id,b.reset.scriptId);integer(uniforms_.width,b.reset.width);integer(uniforms_.height,b.reset.height);integer(uniforms_.capacity,b.capacity);integer(uniforms_.native_long32,nativeLong32_);unsignedInteger(uniforms_.seed,b.reset.seed);}
    void dispatch(int operation,GLuint groups=1){integer(uniforms_.operation,operation);glDispatchCompute(groups,1,1);glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);ensure(glGetError()==GL_NO_ERROR,"GPU legacy command failed");}
    std::size_t historyBytes(const Bay& b,int capacity)const{
        if(!temporal(b.reset.scriptId))return 8;
        std::size_t cells=b.reset.scriptId==3||b.reset.scriptId==4?1:std::size_t(b.reset.width)*b.reset.height;
        return cells*capacity*8*(b.reset.scriptId==23?2:1);
    }
    std::size_t auxBytes(const Bay& b)const{
        if(b.reset.scriptId==35||b.reset.scriptId==40)return std::size_t(b.reset.width)*b.reset.height*16;
        if(parallelReduction(b.reset.scriptId))return ((std::size_t(b.reset.width)*b.reset.height+63)/64)*24;
        return 8;
    }
    void resizeHistory(Bay& b,int capacity,bool preserve){
        if(capacity<=b.capacity)return;
        const auto bytes=historyBytes(b,capacity);
        ensure(bytes+auxBytes(b)+1536<=128u*1024u*1024u,"GPU legacy history exceeds the original 128 MiB per-bay budget");
        GLint64 maximum=0;glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE,&maximum);ensure(bytes<=uint64_t(maximum),"GPU legacy history exceeds this context's SSBO limit");
        GLuint fresh=buffer(bytes);
        if(preserve&&temporal(b.reset.scriptId)){
            bind(b);glBindBufferBase(GL_SHADER_STORAGE_BUFFER,4,fresh);integer(uniforms_.previous_capacity,b.capacity);integer(uniforms_.capacity,capacity);dispatch(4);
        }
        glDeleteBuffers(1,&b.history);b.history=fresh;b.capacity=capacity;b.historyAllocated=bytes;
    }
public:
    explicit Provider(bool nativeLong32):nativeLong32_(nativeLong32){}
    bool supports(int id)const noexcept override {
        return gpuLegacyModSupported(id);
    }
    bool collectsHistory(int id)const noexcept override{return temporal(id);}
    bool resetBay(unsigned bay,const GpuModReset& reset,std::string& error) override {
        try{
            ensure(bay<bays_.size(),"invalid GPU legacy bay");
            if(!reset.scriptId){bays_[bay].release();discardBay(bay);error.clear();return true;}
            ensure(exists(reset.scriptId)&&reset.width>0&&reset.height>0,"invalid GPU legacy reset");
#if !defined(ISO_METAL_CODECS)
            ensure(GLEW_VERSION_4_3&&glUniform1d,"GPU legacy Mods require OpenGL 4.3 double precision");
#endif
            Guard guard;
            if(!program_){ensure(!asynchronous_,"Legacy Mod activation requires a ready program");program_=compile();ownsProgram_=true;uniforms_.cache(program_);}
            Bay candidate;candidate.reset=reset;candidate.capacity=1;
            try{
                candidate.state=buffer(1536);candidate.history=buffer(8);candidate.historyAllocated=8;
                candidate.aux=buffer(auxBytes(candidate));candidate.auxAllocated=auxBytes(candidate);
                resizeHistory(candidate,temporal(reset.scriptId)?originalLength(reset.scriptId)+1:1,false);
                bind(candidate);dispatch(1);candidate.haveControls=false;
            }catch(...){candidate.release();throw;}
            bays_[bay].release();bays_[bay]=candidate;error.clear();return true;
        }catch(const std::exception& e){error=e.what();return false;}
    }
    bool stageBay(unsigned bay,const GpuModReset& reset,const IsoScriptControls& controls,uint32_t program,std::string& error) override {
        if(bay>=3||!program||!supports(reset.scriptId)){error="Invalid legacy Mod candidate";return false;}
        discardBay(bay);auto& b=candidates_[bay];const auto liveProgram=program_;const auto liveUniforms=uniforms_;
        try{
            Guard guard;program_=program;uniforms_.cache(program);b.reset=reset;b.capacity=1;
            b.state=buffer(1536);b.history=buffer(8);b.historyAllocated=8;b.aux=buffer(auxBytes(b));b.auxAllocated=auxBytes(b);
            const int length=std::max(originalLength(reset.scriptId),controls.customize?std::clamp(controls.lengthFrames,1,240):originalLength(reset.scriptId));
            resizeHistory(b,temporal(reset.scriptId)?length+1:1,false);
            bind(b);dispatch(1);unsignedInteger(uniforms_.seed,controls.seed);dispatch(3);
            b.previous=controls;b.haveControls=true;candidatePrograms_[bay]=program;candidateUniforms_[bay]=uniforms_;
            program_=liveProgram;uniforms_=liveUniforms;error.clear();return true;
        }catch(const std::exception& e){program_=liveProgram;uniforms_=liveUniforms;discardBay(bay);error=e.what();return false;}
    }
    void commitBay(unsigned bay) noexcept override {
        bays_[bay].release();bays_[bay]=candidates_[bay];candidates_[bay]=Bay{};
        if(ownsProgram_&&program_!=candidatePrograms_[bay])glDeleteProgram(program_);
        program_=candidatePrograms_[bay];uniforms_=candidateUniforms_[bay];candidateUniforms_[bay]={};candidatePrograms_[bay]=0;ownsProgram_=false;asynchronous_=true;
    }
    void discardBay(unsigned bay) noexcept override {if(bay<3){candidates_[bay].release();candidates_[bay]=Bay{};candidatePrograms_[bay]=0;candidateUniforms_[bay]={};}}
    bool updateBay(unsigned bay,const IsoScriptControls& controls,uint32_t,uint32_t,std::string& error) override {
        try{
            ensure(bay<bays_.size()&&bays_[bay].state,"GPU legacy bay is not initialized");
            Guard guard;auto& b=bays_[bay];bind(b);
            const bool full=b.haveControls&&b.previous.customize&&!controls.customize;
            const bool reload=b.haveControls&&controls.customize&&lengthControl(b.reset.scriptId)&&b.previous.lengthFrames!=controls.lengthFrames;
            b.reset.seed=controls.seed;unsignedInteger(uniforms_.seed,controls.seed);
            if(full)dispatch(1);else if(reload)dispatch(2);
            if(!b.haveControls||b.previous.seed!=controls.seed)dispatch(3);
            if(temporal(b.reset.scriptId))resizeHistory(b,(controls.customize?controls.lengthFrames:originalLength(b.reset.scriptId))+1,!full&&!reload);
            b.previous=controls;b.haveControls=true;error.clear();return true;
        }catch(const std::exception& e){error=e.what();return false;}
    }
    bool process(const GpuModInvocation& invocation,std::string& error) override {
        try{
            ensure(invocation.bay<bays_.size(),"invalid GPU legacy bay");auto& b=bays_[invocation.bay];
            ensure(b.state&&b.reset.scriptId==invocation.scriptId&&b.reset.width==invocation.width&&b.reset.height==invocation.height,"GPU legacy format or script mismatch");
            ensure(invocation.inputBuffer&&invocation.outputBuffer&&invocation.inputBuffer!=invocation.outputBuffer,"GPU legacy requires independent input/output fields");
            Guard guard;bind(b);glBindBufferBase(GL_SHADER_STORAGE_BUFFER,0,invocation.inputBuffer);glBindBufferBase(GL_SHADER_STORAGE_BUFFER,1,invocation.outputBuffer);
            integer(uniforms_.use_schedule,invocation.scheduleBuffer!=0);unsignedInteger(uniforms_.schedule_offset,invocation.scheduleOffset);
            if(invocation.scheduleBuffer)glBindBufferBase(GL_SHADER_STORAGE_BUFFER,7,invocation.scheduleBuffer);
            const auto& c=invocation.controls;
            integer(uniforms_.customize,c.customize);integer(uniforms_.effect_active,invocation.active);integer(uniforms_.held,c.triggerHeld);integer(uniforms_.deactivated,c.deactivated);
            integer(uniforms_.burst_frame,invocation.burstFrame);integer(uniforms_.reverse_displacement,c.reverseDisplacement);integer(uniforms_.length_frames,c.lengthFrames);
            unsignedInteger(uniforms_.automatic_epoch,invocation.automaticEpoch);unsignedInteger(uniforms_.gesture_epoch,invocation.gestureEpoch);unsignedInteger(uniforms_.trigger_press,c.triggerPress);
            real(uniforms_.amount,c.amount);real(uniforms_.threshold,c.threshold);real(uniforms_.percent,c.percent);real(uniforms_.feedback,c.feedback);
            if(parallelCells(invocation.scriptId)){
                const GLuint groups=GLuint((invocation.width*invocation.height+63)/64);
                if(parallelReduction(invocation.scriptId))dispatch(5,groups);
                dispatch(6);
                if(invocation.scriptId==14){dispatch(8,groups);dispatch(9);}
                dispatch(7,groups);
            }else dispatch(0);
            error.clear();return true;
        }catch(const std::exception& e){error=e.what();return false;}
    }
    void releaseGL()noexcept override {for(auto& b:bays_)b.release();for(auto& b:candidates_)b.release();candidatePrograms_={};if(program_&&ownsProgram_)glDeleteProgram(program_);program_=0;uniforms_={};candidateUniforms_={};ownsProgram_=false;asynchronous_=false;}
    uint64_t allocatedBytes()const noexcept override {uint64_t bytes=0;for(const auto* list:{&bays_,&candidates_})for(const auto& b:*list)bytes+=(b.state?1536u:0u)+b.historyAllocated+b.auxAllocated;return bytes;}
};
}
std::string gpuLegacyModSource(){return shaderSource;}
bool gpuLegacyModSupported(int id)noexcept {
    // Every listed ID passed the actual QuickJS/kernel/runtime, GPU scheduler,
    // Windows numeric profile, grid-edge and interleaved-instance gates.
    return exists(id);
}
std::unique_ptr<GpuModProvider> createGpuLegacyModProvider(bool nativeLong32){return std::make_unique<Provider>(nativeLong32);}
}
#endif
