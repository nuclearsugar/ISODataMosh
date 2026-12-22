#include "GpuRefreshAnalysis.hpp"
#include "RefreshVariant.hpp"
#include "windows/Candidates.hpp"
#include "GpuOptimizationLog.hpp"
#if defined(ISO_METAL_CODECS) && defined(__APPLE__)
#include "metal/MetalProfile.hpp"
#endif
#include "RefreshPattern.hpp"
#include "ComputeAPI.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace iso {
namespace {
// Windows drivers must not lower dynamically indexed dvec accumulators here.
// Keep the canonical source stable for the generated Metal shader inventory.
const char* cutSource=
#if (defined(_WIN32) || defined(ISO_TEST_WINDOWS_GL_SHADERS)) && !defined(ISO_METAL_CODECS)
#include "../../shaders/windows/refresh_analysis.glsl.inc"
#else
#include "../../shaders/common/refresh_analysis.glsl.inc"
#endif
;
#if (defined(_WIN32) || defined(ISO_TEST_WINDOWS_GL_SHADERS)) && !defined(ISO_METAL_CODECS)
const char* parallelCutSource=
#include "../../shaders/windows/refresh_analysis_parallel.glsl.inc"
;
#endif
const char* maskSource=
#include "../../shaders/common/refresh_mask.glsl.inc"
;
const char* staleSource=
#include "../../shaders/common/stale_refresh.glsl.inc"
;
struct StateGuard {
    GLint program=0,generic=0;
    std::array<GLint,8> names{};
    std::array<GLint64,8> offsets{},sizes{};
    StateGuard() {
        glGetIntegerv(GL_CURRENT_PROGRAM,&program);
        glGetIntegerv(GL_SHADER_STORAGE_BUFFER_BINDING,&generic);
        for(GLuint i=0;i<8;++i) {
            glGetIntegeri_v(GL_SHADER_STORAGE_BUFFER_BINDING,i,&names[i]);
            glGetInteger64i_v(GL_SHADER_STORAGE_BUFFER_START,i,&offsets[i]);
            glGetInteger64i_v(GL_SHADER_STORAGE_BUFFER_SIZE,i,&sizes[i]);
        }
    }
    ~StateGuard() {
        for(GLuint i=0;i<8;++i)
            if(names[i] && sizes[i]>0)glBindBufferRange(GL_SHADER_STORAGE_BUFFER,i,GLuint(names[i]),offsets[i],sizes[i]);
            else glBindBufferBase(GL_SHADER_STORAGE_BUFFER,i,GLuint(names[i]));
        glBindBuffer(GL_SHADER_STORAGE_BUFFER,GLuint(generic));glUseProgram(GLuint(program));
    }
};
GLuint compile(const char* text,const char* name) {
    GLuint shader=glCreateShader(GL_COMPUTE_SHADER);
#if (defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)) && !defined(ISO_METAL_CODECS)
    if(shader && glObjectLabel)glObjectLabel(GL_SHADER,shader,-1,name);
#endif
    glShaderSource(shader,1,&text,nullptr);glCompileShader(shader);
    GLint okay=0;glGetShaderiv(shader,GL_COMPILE_STATUS,&okay);
    if(!okay) {
        GLint size=0;glGetShaderiv(shader,GL_INFO_LOG_LENGTH,&size);
        std::vector<char> log(std::max(size,1));glGetShaderInfoLog(shader,GLsizei(log.size()),nullptr,log.data());
        glDeleteShader(shader);throw std::runtime_error(std::string("GPU ")+name+" shader compile failed: "+log.data());
    }
    GLuint program=glCreateProgram();
#if (defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)) && !defined(ISO_METAL_CODECS)
    if(program && glObjectLabel)glObjectLabel(GL_PROGRAM,program,-1,name);
#endif
    glAttachShader(program,shader);glLinkProgram(program);glDeleteShader(shader);
    glGetProgramiv(program,GL_LINK_STATUS,&okay);
    if(!okay) {
        GLint size=0;glGetProgramiv(program,GL_INFO_LOG_LENGTH,&size);
        std::vector<char> log(std::max(size,1));
        glGetProgramInfoLog(program,GLsizei(log.size()),nullptr,log.data());
        glDeleteProgram(program);
        throw std::runtime_error(std::string("GPU ")+name+" shader link failed: "+log.data());
    }
    return program;
}
float safe(float v,float fallback,float lo,float hi) {return std::isfinite(v)?std::clamp(v,lo,hi):fallback;}
struct CutUniforms {
    GLint imageSize=-1;
    GLint codedSize=-1;
    GLint detectEnabled=-1;
    GLint resetBaseline=-1;
    GLint handoffAllowed=-1;
    GLint now=-1;
    GLint threshold=-1;
    GLint minimumCoverage=-1;
    GLint handoffDuration=-1;
    GLint motionThreshold=-1;
    GLint phase=-1;
    void cache(GLuint program) {
        imageSize=glGetUniformLocation(program,"imageSize");
        codedSize=glGetUniformLocation(program,"codedSize");
        detectEnabled=glGetUniformLocation(program,"detectEnabled");
        resetBaseline=glGetUniformLocation(program,"resetBaseline");
        handoffAllowed=glGetUniformLocation(program,"handoffAllowed");
        now=glGetUniformLocation(program,"now");
        threshold=glGetUniformLocation(program,"threshold");
        minimumCoverage=glGetUniformLocation(program,"minimumCoverage");
        handoffDuration=glGetUniformLocation(program,"handoffDuration");
        motionThreshold=glGetUniformLocation(program,"motionThreshold");
        phase=glGetUniformLocation(program,"phase");
    }
};
struct MaskUniforms {
    GLint imageSize=-1;
    GLint codedSize=-1;
    GLint lumaThreshold=-1;
    void cache(GLuint program) {
        imageSize=glGetUniformLocation(program,"imageSize");
        codedSize=glGetUniformLocation(program,"codedSize");
        lumaThreshold=glGetUniformLocation(program,"lumaThreshold");
    }
};
struct StaleUniforms {
    GLint imageSize=-1;
    GLint codedSize=-1;
    GLint resetBaseline=-1;
    GLint cleanBaseline=-1;
    GLint metadataStride=-1;
    GLint metadataIntraOffset=-1;
    GLint staleThreshold=-1;
    GLint staleDelay=-1;
    GLint staleFade=-1;
    GLint deltaSeconds=-1;
    void cache(GLuint program) {
        imageSize=glGetUniformLocation(program,"imageSize");
        codedSize=glGetUniformLocation(program,"codedSize");
        resetBaseline=glGetUniformLocation(program,"resetBaseline");
        cleanBaseline=glGetUniformLocation(program,"cleanBaseline");
        metadataStride=glGetUniformLocation(program,"metadataStride");
        metadataIntraOffset=glGetUniformLocation(program,"metadataIntraOffset");
        staleThreshold=glGetUniformLocation(program,"staleThreshold");
        staleDelay=glGetUniformLocation(program,"staleDelay");
        staleFade=glGetUniformLocation(program,"staleFade");
        deltaSeconds=glGetUniformLocation(program,"deltaSeconds");
    }
};
void integer(GLint location,int v){glUniform1i(location,v);}
void number(GLint location,double v){glUniform1d(location,v);}
}
struct GpuRefreshAnalysis::Impl {
    GLuint cut=0,mask=0,control=0,geometry=0,plan=0,current=0,previous=0;
    bool parallelCut=false;
    std::string cutVariantStatus="reference";
    std::string loggedCutVariantStatus;
    void createCutProgram() {
        parallelCut=false;
        cutVariantStatus="reference";
#if (defined(_WIN32) || defined(ISO_TEST_WINDOWS_GL_SHADERS)) && !defined(ISO_METAL_CODECS)
        const char* requested=std::getenv("ISO_WINDOWS_REFRESH_VARIANT");
        const auto variant=refreshVariantRequest(requested);
        if(variant==RefreshVariant::Parallel) {
            try {
                GLint shared=0,invocations=0,lanes=0;
                glGetIntegerv(GL_MAX_COMPUTE_SHARED_MEMORY_SIZE,&shared);
                glGetIntegerv(GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS,&invocations);
                glGetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_SIZE,0,&lanes);
                // Include conservative alignment headroom beyond 18632 bytes.
                if(shared<18656 || invocations<64 || lanes<64)
                    throw std::runtime_error("insufficient shared-memory or threadgroup limits");
                if(kernels::requested("ISO_GL_ORDERED_CUT")){
                    try{cut=compile(kernels::ordered,"refresh_analysis_parallel_ordered");}
                    catch(const std::exception& e){GpuOptimizationLog::reject("Detect Cut","ordered",e.what());iso::kernels::rejected=true;std::fprintf(stderr,"ISO_CUT fallback=parallel reason=%s\n",e.what());}
                }
                const bool ordered=cut!=0;
                if(!cut)cut=compile(parallelCutSource,"refresh_analysis_parallel");
                parallelCut=true;
                cutVariantStatus=ordered?"parallel (ordered loads)":requested?"parallel (explicit override)":"parallel (default)";
            } catch(const std::exception& e) {
                GpuOptimizationLog::reject("Detect Cut","parallel",e.what());
                cutVariantStatus=std::string("reference fallback: ")+e.what();
            }
        } else if(variant==RefreshVariant::Reference) {
            cutVariantStatus="reference (explicit override)";
        } else {
            GpuOptimizationLog::reject("Detect Cut","override","unknown ISO_WINDOWS_REFRESH_VARIANT");
            cutVariantStatus="reference fallback: unknown ISO_WINDOWS_REFRESH_VARIANT";
        }
#endif
        if(!cut)cut=compile(cutSource,"refresh_analysis");
#if (defined(_WIN32) || defined(ISO_TEST_WINDOWS_GL_SHADERS)) && !defined(ISO_METAL_CODECS)
        GpuOptimizationLog::select("Detect Cut",parallelCut ?
            (cutVariantStatus=="parallel (ordered loads)" ?
                "parallel ordered" : "parallel") : "reference");
        if(loggedCutVariantStatus!=cutVariantStatus) {
            std::fprintf(stderr,"ISO_REFRESH selected=%s requested=%s status=%s\n",parallelCut?"parallel":"reference",requested?requested:"parallel",cutVariantStatus.c_str());
            loggedCutVariantStatus=cutVariantStatus;
        }
#endif
    }
    GLuint stale=0,staleHistory=0,staleClock=0;
    int width=0,height=0,columns=0,rows=0;
    size_t planCapacity=0;uint64_t bytes=0;
    RefreshScheduler scheduler;
    Parameters parameters;
    double now=0,previousTime=0,motionElapsed=-1,motionThreshold=-1;
    bool intra=false,handoffAllowed=false;
    bool staleAllowed=false,staleValid=false;
    float staleThreshold=0,staleDelay=0,staleFade=DefaultStaleFadeSeconds;
    std::vector<int32_t> planWords,uploadedPlanWords;
    bool planUploadValid=false;
    CutUniforms cutUniforms;
    MaskUniforms maskUniforms;
    StaleUniforms staleUniforms;
    void invalidatePlan() noexcept {planUploadValid=false;}
    void release() noexcept {
        if(cut)glDeleteProgram(cut);if(mask)glDeleteProgram(mask);
        if(stale)glDeleteProgram(stale);
        for(GLuint b:{control,geometry,plan,current,previous,staleHistory,staleClock})if(b)glDeleteBuffers(1,&b);
        cut=mask=control=geometry=plan=current=previous=0;
        stale=staleHistory=staleClock=0;staleAllowed=staleValid=false;
        staleThreshold=staleDelay=0;staleFade=DefaultStaleFadeSeconds;
        width=height=columns=rows=0;planCapacity=0;bytes=0;
        scheduler.clear();motionElapsed=-1;
        planWords.clear();uploadedPlanWords.clear();invalidatePlan();
        cutUniforms={};maskUniforms={};staleUniforms={};
    }
    void allocate(GLuint& buffer,size_t size,const void* data=nullptr) {
        glGenBuffers(1,&buffer);if(!buffer)throw std::runtime_error("GPU refresh allocation failed");
        glBindBuffer(GL_SHADER_STORAGE_BUFFER,buffer);
        glBufferData(GL_SHADER_STORAGE_BUFFER,GLsizeiptr(size),data,GL_DYNAMIC_COPY);
        GLint64 actual=0;glGetBufferParameteri64v(GL_SHADER_STORAGE_BUFFER,GL_BUFFER_SIZE,&actual);
        if(actual!=GLint64(size))throw std::runtime_error("GPU refresh storage allocation failed");
        if(!data){const int zero=0;glClearBufferData(GL_SHADER_STORAGE_BUFFER,GL_R32I,GL_RED_INTEGER,GL_INT,&zero);}
        bytes+=size;
    }
};
GpuRefreshAnalysis::GpuRefreshAnalysis():impl_(std::make_unique<Impl>()){}
GpuRefreshAnalysis::~GpuRefreshAnalysis()=default;
bool GpuRefreshAnalysis::initialize(int w,int h,std::string& error) {
    try {
        auto& s=*impl_;if(s.width==w && s.height==h && s.cut){error.clear();return true;}
        if(w<16||h<16||w>8192||h>8192||(w&1)||(h&1)||int64_t(w)*h>16*1024*1024)
            throw std::runtime_error("Invalid GPU refresh dimensions");
        StateGuard guard;s.release();s.width=w;s.height=h;s.columns=(w+15)/16;s.rows=(h+15)/16;
        s.createCutProgram();s.mask=compile(maskSource,"refresh_mask");
        s.cutUniforms.cache(s.cut);s.maskUniforms.cache(s.mask);
        s.scheduler.resetForFrame(w,h);const int n=s.columns*s.rows;
        std::vector<int32_t> geo(size_t(n)*2);
        const auto& order=s.scheduler.randomOrder();
        for(int i=0;i<n;++i)geo[order[size_t(i)]*2]=i;
        for(int y=0;y<s.rows;++y)for(int x=0;x<s.columns;++x) {
            const double dx=(16.0*x+std::min(16*(x+1),w)-w)/32.0;
            const double dy=(16.0*y+std::min(16*(y+1),h)-h)/32.0;
            geo[(size_t(y)*s.columns+x)*2+1]=int(std::hypot(dx,dy));
        }
        s.allocate(s.control,64+size_t(n)*4);
        s.allocate(s.geometry,geo.size()*4,geo.data());
        s.planCapacity=size_t(std::max(s.columns,s.rows)+4)*4+16;
        s.allocate(s.plan,s.planCapacity*4);
        s.allocate(s.current,2304*16);s.allocate(s.previous,(2304+12)*16);
        glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT|GL_SHADER_STORAGE_BARRIER_BIT);
        if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("GPU refresh initialization failed");
        error.clear();return true;
    }catch(const std::exception& e){impl_->release();error=e.what();return false;}
}
bool GpuRefreshAnalysis::prepare(const Parameters& p,double now,double previous,double dt,
                                bool active,bool intra,bool replay,bool reset,bool newSlicePress,
                                std::string& error) {
    try {
        auto& s=*impl_;if(!s.cut)throw std::runtime_error("GPU refresh is not initialized");
        const float threshold=safe(p.staleThreshold,0,0,1);
        const float delay=safe(p.staleDelaySeconds,0,0,MaxStaleSeconds);
        const float fade=safe(p.staleFadeSeconds,DefaultStaleFadeSeconds,0,MaxStaleSeconds);
        if(threshold!=s.staleThreshold || delay!=s.staleDelay || fade!=s.staleFade)
            s.staleValid=false;
        s.staleThreshold=threshold;s.staleDelay=delay;s.staleFade=fade;
        s.staleAllowed=threshold>0 && active && !replay;
        if(!s.staleAllowed || reset)s.staleValid=false;
        s.parameters=p;s.now=now;s.previousTime=previous;s.intra=intra;
        const bool allowed=active && !intra && !replay;
        s.handoffAllowed=allowed && now>=previous;
        if(reset || !active)s.scheduler.cancelManual();
        s.scheduler.prepare(safe(p.sliceRefreshSeconds,0,0,12),safe(p.randomRefresh,0,0,1),dt,
            p.refreshPattern,p.patternDirection,allowed,p.sliceTriggerMode,
            newSlicePress && active && !reset,(p.sliceTriggerState&1u)!=0 && active,
            safe(p.sliceOffset,0,0,1),safe(p.sliceDelaySeconds,1,0,12),true,&p.sliceTurns);
        const auto& plan=s.scheduler.plan();s.planWords.assign(8+plan.bands.size(),0);
        s.planWords[0]=int(plan.bands.size());s.planWords[1]=int(plan.randomStart);
        s.planWords[2]=int(plan.randomCount);s.planWords[3]=plan.all?1:0;
        s.planWords[4]=int(p.refreshPattern);s.planWords[5]=allowed?1:0;
        s.planWords[6]=p.refreshMask==RefreshMaskMode::Bright?1:p.refreshMask==RefreshMaskMode::Dark?2:0;
        std::copy(plan.bands.begin(),plan.bands.end(),s.planWords.begin()+8);
        if(s.planWords.size()>s.planCapacity)throw std::runtime_error("GPU refresh control plan exceeds allocation");
        // The scheduler above always advances. Only an exact byte-for-byte
        // repeat for this allocation can reuse the read-only GPU plan.
        const bool uploadPlan=!s.planUploadValid || s.planWords!=s.uploadedPlanWords;
        if(uploadPlan) {
            StateGuard guard;glBindBuffer(GL_SHADER_STORAGE_BUFFER,s.plan);
            glBufferSubData(GL_SHADER_STORAGE_BUFFER,0,GLsizeiptr(s.planWords.size()*sizeof(int32_t)),s.planWords.data());
            glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT|GL_SHADER_STORAGE_BARRIER_BIT);
        }
        const double sense=safe(p.motionSense,0,0,1);s.motionThreshold=-1;
        if(!allowed || sense==0)s.motionElapsed=-1;
        else {
            const double interval=safe(p.motionIntervalSeconds,0,0,30),seconds=now-previous;
            bool tick=true;
            if(interval==0 || s.motionElapsed<0 || seconds<0)s.motionElapsed=0;
            else {
                s.motionElapsed+=seconds;
                const double ticks=std::floor(s.motionElapsed/interval+1e-9);
                if(ticks<1)tick=false;
                else s.motionElapsed=std::max(0.0,s.motionElapsed-ticks*interval);
            }
            if(tick) {
                const double speed=.5*(1-sense)*(1-sense);
                const double displacement=speed*s.height*std::max(0.0,seconds);
                s.motionThreshold=std::max(1.0,displacement*displacement);
            }
        }
        if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("GPU refresh control upload failed");
        // Publish cache validity only after the upload/barrier/error boundary.
        if(uploadPlan){s.uploadedPlanWords=s.planWords;s.planUploadValid=true;}
        error.clear();return true;
    }catch(const std::exception& e){impl_->invalidatePlan();error=e.what();return false;}
}
bool GpuRefreshAnalysis::analyze(uint32_t source,int cw,int ch,std::string& error) {
    try {
        auto& s=*impl_;if(!source || cw!=s.columns*16 || ch!=s.rows*16)
            throw std::runtime_error("Invalid GPU refresh source view");
        StateGuard guard;
        for(const auto& pair:std::array<std::pair<GLuint,GLuint>,6>{{
                {0,source},{1,s.geometry},{2,s.control},{3,s.plan},{4,s.current},{5,s.previous}}})
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER,pair.first,pair.second);
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        glUseProgram(s.cut);
        glUniform2i(s.cutUniforms.imageSize,s.width,s.height);
        glUniform2i(s.cutUniforms.codedSize,cw,ch);
        integer(s.cutUniforms.detectEnabled,s.parameters.detectCut?1:0);
        integer(s.cutUniforms.resetBaseline,s.intra || s.now<s.previousTime?1:0);
        integer(s.cutUniforms.handoffAllowed,s.handoffAllowed?1:0);
        const double sense=safe(s.parameters.cutSensitivity,1,0,1);
        number(s.cutUniforms.now,s.now);number(s.cutUniforms.threshold,.32-.24*sense);
        number(s.cutUniforms.minimumCoverage,.70-.20*sense);
        number(s.cutUniforms.handoffDuration,safe(s.parameters.cutHandoffSeconds,DefaultCutHandoffSeconds,0,MaxCutHandoffSeconds));
        number(s.cutUniforms.motionThreshold,s.motionThreshold);
        // With detection disabled phase 0 returns before every load/store.
        // Phase 1 must still clear flags and publish motion thresholds.
        if(s.parameters.detectCut) {
            integer(s.cutUniforms.phase,0);
            glDispatchCompute(GLuint((std::min(64,s.width)*std::min(36,s.height)+63)/64),1,1);
            glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        }
        integer(s.cutUniforms.phase,1);glDispatchCompute(1,1,1);glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        glUseProgram(s.mask);
        glUniform2i(s.maskUniforms.imageSize,s.width,s.height);
        glUniform2i(s.maskUniforms.codedSize,cw,ch);
        number(s.maskUniforms.lumaThreshold,16.0+219.0*safe(s.parameters.maskThreshold,.25f,0,1));
        glDispatchCompute(GLuint((s.columns*s.rows+63)/64),1,1);glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("GPU source analysis dispatch failed");
        error.clear();return true;
    }catch(const std::exception& e){impl_->invalidatePlan();error=e.what();return false;}
}
bool GpuRefreshAnalysis::refreshStale(uint32_t source,uint32_t decoded,uint32_t metadata,
                                     int metadataStride,int metadataIntraOffset,
                                     int cw,int ch,std::string& error) {
    try {
        auto& s=*impl_;
        // Off, idle and an explicit Freeze All submit no stale GPU work and
        // allocate no stale resources. Resuming starts a fresh comparison.
        if(!s.staleAllowed){s.staleValid=false;return true;}
        if(!source || !decoded || !metadata || cw!=s.columns*16 || ch!=s.rows*16 ||
           metadataStride<1 || metadataIntraOffset<0 || metadataIntraOffset>=metadataStride)
            throw std::runtime_error("Invalid GPU stale refresh picture view");
        StateGuard guard;
        if(!s.stale) {
            const char* selectedStale="reference";
#if (defined(_WIN32) || defined(ISO_TEST_WINDOWS_GL_SHADERS)) && !defined(ISO_METAL_CODECS)
            const bool shortSum=kernels::requested("ISO_GL_STALE","short");
            if(shortSum || kernels::requested("ISO_GL_STALE","cache")){
                try{
                    const auto code=kernels::define(kernels::stale,shortSum?"#define ISO_SHORT 1\n":"");
                    s.stale=compile(code.c_str(),"stale_refresh_cached");
                    selectedStale=shortSum?"short":"cache";
                    std::fprintf(stderr,"ISO_STALE selected=%s\n",shortSum?"short":"cache");
                }catch(const std::exception& e){GpuOptimizationLog::reject("Stale Refresh",shortSum?"short":"cache",e.what());iso::kernels::rejected=true;std::fprintf(stderr,"ISO_STALE fallback=reference reason=%s\n",e.what());}
            }
#elif defined(ISO_METAL_CODECS) && defined(__APPLE__)
            const auto route=metal::experiment("ISO_METAL_STALE","simd");
            for(const char* key:{"stale_simd","stale_cache"}){
                if(s.stale || (route!="simd" && (route!="cache" || !std::strcmp(key,"stale_simd"))))continue;
                try{
                    s.stale=compile(metal::variantSource(key),key);
                    selectedStale=key;
                    std::fprintf(stderr,"ISO_STALE selected=%s\n",key);
                }catch(const std::exception& e){
                    GpuOptimizationLog::reject("Stale Refresh",key,e.what());
                    std::fprintf(stderr,"ISO_STALE rejected=%s reason=%s\n",key,e.what());
                }
            }
#endif
            if(!s.stale)s.stale=compile(staleSource,"stale_refresh");
            GpuOptimizationLog::select("Stale Refresh",selectedStale);
            s.staleUniforms.cache(s.stale);
            s.allocate(s.staleHistory,size_t(cw)*ch*6);
            s.allocate(s.staleClock,size_t(s.columns)*s.rows*4*sizeof(double));
            glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT|GL_SHADER_STORAGE_BARRIER_BIT);
        }
        for(const auto& pair:std::array<std::pair<GLuint,GLuint>,6>{{
                {0,source},{1,decoded},{2,s.control},{3,s.staleHistory},{4,s.staleClock},{5,metadata}}})
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER,pair.first,pair.second);
        glUseProgram(s.stale);
        glUniform2i(s.staleUniforms.imageSize,s.width,s.height);
        glUniform2i(s.staleUniforms.codedSize,cw,ch);
        integer(s.staleUniforms.resetBaseline,!s.staleValid || s.intra || s.now<s.previousTime?1:0);
        integer(s.staleUniforms.cleanBaseline,s.intra?1:0);
        integer(s.staleUniforms.metadataStride,metadataStride);
        integer(s.staleUniforms.metadataIntraOffset,metadataIntraOffset);
        number(s.staleUniforms.staleThreshold,s.staleThreshold);
        number(s.staleUniforms.staleDelay,s.staleDelay);
        number(s.staleUniforms.staleFade,s.staleFade);
        number(s.staleUniforms.deltaSeconds,std::max(0.0,s.now-s.previousTime));
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        glDispatchCompute(GLuint(s.columns),GLuint(s.rows),1);
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("GPU stale refresh dispatch failed");
        s.staleValid=true;error.clear();return true;
    }catch(const std::exception& e){impl_->invalidatePlan();error=e.what();return false;}
}
uint32_t GpuRefreshAnalysis::controlBuffer()const noexcept{return impl_->control;}
uint64_t GpuRefreshAnalysis::allocatedBytes()const noexcept{return impl_->bytes;}
const char* GpuRefreshAnalysis::selectedVariant()const noexcept{return impl_->parallelCut?"parallel":"reference";}
const std::string& GpuRefreshAnalysis::variantStatus()const noexcept{return impl_->cutVariantStatus;}
GpuRefreshAnalysis::DiagnosticBuffers GpuRefreshAnalysis::diagnosticBuffers()const noexcept {
    const auto& s=*impl_;
    return {s.current,s.previous,s.control,std::min(64,s.width)*std::min(36,s.height),s.columns*s.rows};
}
void GpuRefreshAnalysis::releaseGL()noexcept{impl_->release();}
} // namespace iso
