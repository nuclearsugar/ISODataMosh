#include "Candidates.hpp"
#include "WindowsGpuWorker.hpp"
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
#include "WindowsGLDispatch.hpp"
#include "SharedComputeContext.hpp"
#include "CaptureLock.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <limits>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <utility>

namespace iso::windows {
namespace {
using Clock = std::chrono::steady_clock;
std::uint64_t stamp() noexcept {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count();
}
std::string glString(GLDispatch& gl, GLenum key) {
    const auto value = gl.GetString ? gl.GetString(key) : nullptr;
    return value ? reinterpret_cast<const char*>(value) : "unavailable";
}
std::string hexError(GLenum code) {
    char text[16]{}; std::snprintf(text,sizeof(text),"0x%04X",unsigned(code)); return text;
}

}

struct WindowsGpuWorker::Impl {
    enum class Stage { Empty, Allocating, Available, Capturing, Queued, Processing, Complete, Displayed, Retiring, Cancelled };
    struct Slot {
        Stage stage = Stage::Empty;
        GLuint input = 0, output = 0;
        GLsync producer = nullptr, completion = nullptr, retirement = nullptr;
        int width = 0, height = 0;
        std::uint64_t generation = 0, lease = 0;
        std::optional<Frame> frame;
        bool discarded = false, observed = false, releasedOriginal = false;
        GpuCodecResult result;
        Clock::time_point accepted{};
        std::uint64_t capture=0;
        size_t record=0;
    };
    explicit Impl(const Options& supplied) : options(supplied), holdCompletion(supplied.holdCompletion), refuseContext(supplied.refuseContext), failShader(supplied.failShader) {}
    Options options;
    // Allocated only in the opt-in profiler. No file IO in a host callback.
    std::vector<SerialTrace> timeline=iso::kernels::requested("ISO_GL_SERIAL_TRACE")?
        std::vector<SerialTrace>(16384):std::vector<SerialTrace>();
    size_t traceCount=0;
    struct Timer {GLuint q[2]{};size_t record=0;};
    std::array<Timer,12> timers{};
    PFNGLGENQUERIESPROC generate=nullptr;
    PFNGLDELETEQUERIESPROC removeQueries=nullptr;
    PFNGLQUERYCOUNTERPROC counter=nullptr;
    PFNGLGETQUERYOBJECTIVPROC available=nullptr;
    PFNGLGETQUERYOBJECTUI64VPROC result64=nullptr;
    bool queried=false;
    void collect(){
        if(!counter)return;
        for(auto& t:timers)if(t.record){
            GLint ready=0;available(t.q[1],GL_QUERY_RESULT_AVAILABLE,&ready);
            if(!ready)continue;
            GLuint64 a=0,b=0;
            result64(t.q[0],GL_QUERY_RESULT,&a);result64(t.q[1],GL_QUERY_RESULT,&b);
            std::lock_guard<std::mutex> lock(mutex);
            auto& row=timeline[t.record-1];row.gpuBegin=a;row.gpuEnd=b;t.record=0;
        }
    }
    Timer* beginTimer(size_t record){
        if(!record)return nullptr;
        if(!queried){
            queried=true;
            generate=reinterpret_cast<PFNGLGENQUERIESPROC>(resolveComputeFunction("glGenQueries"));
            removeQueries=reinterpret_cast<PFNGLDELETEQUERIESPROC>(resolveComputeFunction("glDeleteQueries"));
            available=reinterpret_cast<PFNGLGETQUERYOBJECTIVPROC>(resolveComputeFunction("glGetQueryObjectiv"));
            result64=reinterpret_cast<PFNGLGETQUERYOBJECTUI64VPROC>(resolveComputeFunction("glGetQueryObjectui64v"));
            if(generate&&removeQueries&&available&&result64)
                counter=reinterpret_cast<PFNGLQUERYCOUNTERPROC>(resolveComputeFunction("glQueryCounter"));
        }
        if(counter)for(auto& t:timers)if(!t.record){
            if(!t.q[0])generate(2,t.q);
            if(!t.q[0]||!t.q[1])return nullptr;
            counter(t.q[0],GL_TIMESTAMP);t.record=record;return &t;
        }
        return nullptr;
    }
    mutable std::mutex mutex;
    std::condition_variable wake;
    mutable std::mutex intentMutex;
    Parameters latestIntent;
    bool hasLatestIntent = false;
    std::thread worker;
    std::array<Slot,3> slots;
    std::atomic<bool> holdCompletion{false}, refuseContext{false}, failShader{false};
    std::atomic<bool> deferCompletion{false}, deferred{false};
    bool stopping = false, retry = false, releaseEngine = false;
    bool childReady = false, releasingEngine = false;
    bool attemptStarted = false;
    State state = State::Stopped;
    Failure failure = Failure::None;
    GpuFailure detail = GpuFailure::Unknown;
    std::string message;
    std::vector<std::string> diagnostics;
    SharedComputeContext context;
    std::string hostVersion, hostRenderer;
    int hostProfile = 0;
    int requestedWidth = 0, requestedHeight = 0;
    std::uint64_t generation = 0, lease = 0, latestSerial = 0;
    int displayed = -1;
    bool presented = false;
    std::uint64_t submitted = 0, delivered = 0, skipped = 0, stale = 0, engineBytes = 0;
    std::uint64_t directOutputFrames = 0, outputCopies = 0, outputCopyBytes = 0;
    ISOGpuSchedulerInfo scheduler{};
    GpuCodecEngine engine;
    std::shared_ptr<GpuModCompiler> modCompiler;
    std::atomic<bool> modPreparationEnabled{false};
    // Controls at activation delimit pending target taps from later ordered
    // active-Mod gestures. FIFO frames captured during preparation may arrive
    // after activation, but cannot resurrect a released pending hold.
    std::array<std::uint64_t, ModBayCount> modActivationRevisions{};
    std::array<std::uint64_t, ModBayCount> modActivationPress{};
    std::array<std::uint64_t, ModBayCount> modActivationDisable{};

    // Called under mutex. The worker reads only controls from a processing
    // Frame. Its host source pin can be dropped independently as soon as the
    // result becomes ineligible. Transport fences still protect worker pixels.
    void discardCandidates() noexcept {
        for(auto& slot:slots) {
            if(slot.stage==Stage::Queued) {
                slot.frame.reset();
                slot.stage=Stage::Cancelled;
            } else if(slot.stage==Stage::Processing) {
                slot.frame->temporal={};
                slot.discarded=true;
            } else if(slot.stage==Stage::Complete) {
                slot.frame.reset();
                // Available with a completion fence cannot be acquired or
                // reallocated until a zero-timeout poll reports completion.
                slot.stage=Stage::Available;
                ++stale;
            }
        }
    }
    // Only examine transport fences owned by the queue. Processing and
    // allocating slots may be in use by the worker outside this lock.
    bool drained() const noexcept {
        if(!childReady || stopping || retry || releaseEngine || releasingEngine ||
           state==State::Failed || state==State::Stopped)return false;
        for(const auto& slot:slots){
            if(slot.stage==Stage::Displayed || slot.stage==Stage::Empty)continue;
            if(slot.stage!=Stage::Available || slot.completion)return false;
        }
        return true;
    }

    void diagnostic(std::string text) {
        std::lock_guard<std::mutex> lock(mutex);
        // Startup and transition events are bounded even under pathological edits.
        if (diagnostics.size() < 512) diagnostics.push_back(std::move(text));
    }
    static void shaderTrace(void* opaque,const char* operation,unsigned object,double seconds,
                            const char* label,const char* infoLog,bool failed) {
        auto& self=*static_cast<Impl*>(opaque);
        char line[512]{};
        std::snprintf(line,sizeof(line),"Windows compute shader %s name=%s object=%u elapsed=%.6fs status=%s",
                      operation,label,object,seconds,failed?"failed":"passed");
        self.diagnostic(line);
        if(failed && infoLog && *infoLog)self.diagnostic(std::string("Driver ")+operation+" info log ("+label+"): "+infoLog);
    }
    void fail(Failure reason, std::string text, GpuFailure cause=GpuFailure::Unknown) {
        std::lock_guard<std::mutex> lock(mutex);
        if (state != State::Failed) {
            message = std::move(text); failure = reason; detail=cause; state = State::Failed;
            discardCandidates();
            if (diagnostics.size()<512) diagnostics.push_back("Windows compute failure: "+message);
        }
        wake.notify_all();
    }
    void check(GLDispatch& gl,const char* operation,GpuFailure stage=GpuFailure::Transfer) {
        const auto error = gl.GetError();
        if (error != GL_NO_ERROR) {
            if(error==GL_CONTEXT_LOST)fail(Failure::ContextLost,std::string(operation)+" failed with OpenGL "+hexError(error));
            throw GpuFault(error==GL_OUT_OF_MEMORY ? GpuFailure::Memory : stage, std::string(operation)+" failed with OpenGL "+hexError(error));
        }
    }
    bool transportFunctions(GLDispatch& gl) const {
        return gl.FenceSync && gl.WaitSync && gl.ClientWaitSync && gl.DeleteSync && gl.Flush &&
               gl.CopyImageSubData && gl.GetIntegerv && gl.GetIntegeri_v && gl.GetInteger64v &&
               gl.GenTextures && gl.DeleteTextures && gl.BindTexture && gl.TexImage2D;
    }
    bool createChild() {
        const auto begin = Clock::now();
        try {
            if (refuseContext.load()) {
                fail(Failure::ShareGroup,"Injected shared-context creation refusal"); return false;
            }
            std::string error;
            if (!context.createChild(error)) throw std::runtime_error(error);
            forgetComputeDispatch();
            auto& gl = computeDispatch();
            GLint profile = 0;
            if (gl.GetIntegerv) gl.GetIntegerv(GL_CONTEXT_PROFILE_MASK,&profile);
            const auto renderer = glString(gl,GL_RENDERER);
            if (renderer != hostRenderer)
                throw std::runtime_error("Child GL renderer does not match host renderer; sharing rejected (host="+
                                         hostRenderer+", child="+renderer+")");
            if (!gl.version43 || !transportFunctions(gl) || !GpuCodecEngine::contextSupported()) {
                fail(Failure::Capability,"Private context lacks required OpenGL 4.3 compute/texture/sync capability");
                return false;
            }
            GLint bindings = 0, blocks = 0, invocations = 0, sizeX = 0, sizeY = 0;
            gl.GetIntegerv(GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS,&bindings);
            gl.GetIntegerv(GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS,&blocks);
            gl.GetIntegerv(GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS,&invocations);
            gl.GetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_SIZE,0,&sizeX);
            gl.GetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_SIZE,1,&sizeY);
            if (bindings<8 || blocks<8 || invocations<256 || sizeX<64 || sizeY<16) {
                fail(Failure::Capability,"Private context compute limits are insufficient (8 SSBO bindings, 256 invocations required)");
                return false;
            }
            check(gl,"shared-context capability query",GpuFailure::Initialization);
            engine.setModCompiler(modCompiler);
            engine.setModIntentValidator([this](unsigned bay,int id,std::uint64_t serial) {
                std::lock_guard<std::mutex> guard(intentMutex);
                return !hasLatestIntent || (latestIntent.mod(bay).experiment==id &&
                    latestIntent.mod(bay).script.resetSerial==serial);
            });
            engine.setModPreparationEnabled(false);
            std::ostringstream text;
            text<<"Windows shared compute context: host GL "<<hostVersion<<" profile="<<hostProfile
                <<"; child GL "<<glString(gl,GL_VERSION)<<" profile="<<profile<<"; renderer="<<renderer
                <<"; pixel format="<<context.pixelFormat()<<"; creation=host/private DC; worker thread="<<std::this_thread::get_id()
                <<"; setup="<<std::chrono::duration<double>(Clock::now()-begin).count()<<"s";
            diagnostic(text.str());
            const char* tracing=std::getenv("ISO_DATAMOSH_DIAGNOSTICS");
            setTraceSink(&shaderTrace,this,options.traceShaders || (tracing && *tracing && *tracing!='0'));
            return true;
        } catch(const GpuFault& error) {
            fail(Failure::ShareGroup,error.what(),error.reason); return false;
        } catch(const std::exception& error) {
            fail(Failure::ShareGroup,error.what()); return false;
        }
    }
    void validateDimensions(GLDispatch& gl,int width,int height) {
        GLint maxTexture = 0, maxGroupsX = 0, maxGroupsY = 0;
        GLint64 maxBlock = 0;
        gl.GetIntegerv(GL_MAX_TEXTURE_SIZE,&maxTexture);
        gl.GetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE,&maxBlock);
        gl.GetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_COUNT,0,&maxGroupsX);
        gl.GetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_COUNT,1,&maxGroupsY);
        const auto mb = (std::uint64_t(width)+15)/16*((std::uint64_t(height)+15)/16);
        const auto minimumBlock = mb*416*4; // MPEG-4 records, larger than MPEG-2 equivalent.
        if(width<=0 || height<=0 || width>maxTexture || height>maxTexture ||
           minimumBlock>std::uint64_t(maxBlock) || maxGroupsX<1 || maxGroupsY<1 ||
           mb>std::uint64_t(maxGroupsX)*std::uint64_t(maxGroupsY))
            throw GpuFault(GpuFailure::Initialization,"Effective dimensions exceed private-context texture, SSBO block, or compute-grid limits");
    }
    void allocate(Slot& slot,int width,int height) {
        auto& gl = computeDispatch();
        validateDimensions(gl,width,height);
        if(slot.width==width && slot.height==height && slot.input && slot.output) return;
        if(slot.input)gl.DeleteTextures(1,&slot.input);
        if(slot.output)gl.DeleteTextures(1,&slot.output);
        slot.input=slot.output=0;
        gl.BindBuffer(GL_PIXEL_UNPACK_BUFFER,0);
        auto texture=[&](GLuint& name) {
            gl.GenTextures(1,&name);
            gl.BindTexture(GL_TEXTURE_2D,name);
            gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            gl.TexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
            GLint actual=0;gl.GetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&actual);
            if(!name||actual!=width)throw GpuFault(GpuFailure::Memory,"Shared transport texture allocation failed");
        };
        texture(slot.input);texture(slot.output);
        slot.width=width;slot.height=height;
        check(gl,"allocate shared transport textures",GpuFailure::Initialization);
        // Object creation must be flushed before another context first binds it.
        slot.completion=gl.FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
        if(!slot.completion)throw GpuFault(GpuFailure::Transfer,"Cannot fence shared texture allocation");
        gl.Flush();
    }
    bool fenceComplete(GLDispatch& gl, GLsync& fence) {
        if(!fence)return true;
        const auto state=gl.ClientWaitSync(fence,0,0);
        if(state==GL_WAIT_FAILED)throw GpuFault(GpuFailure::Transfer,"Shared transport fence poll failed");
        if(state!=GL_ALREADY_SIGNALED && state!=GL_CONDITION_SATISFIED)return false;
        gl.DeleteSync(fence);fence=nullptr;return true;
    }
    void cleanup() noexcept {
        setTraceSink(nullptr,nullptr);
        std::string rebindError;
        const bool bound=context.childCurrent()||context.makeChildCurrent(rebindError);
        if(bound) {
            auto& gl=computeDispatch();
            if(removeQueries)for(auto& t:timers)if(t.q[0])removeQueries(2,t.q);
            engine.releaseGL();
            for(auto& slot:slots) {
                // Host has retired display/capture leases before retry or stop.
                // Server waits preserve both contexts' last use without CPU waits.
                for(GLsync* fence:{&slot.producer,&slot.completion,&slot.retirement}) {
                    if(*fence && gl.WaitSync && gl.DeleteSync) {
                        gl.WaitSync(*fence,0,GL_TIMEOUT_IGNORED);gl.DeleteSync(*fence);*fence=nullptr;
                    }
                }
                if(slot.input && gl.DeleteTextures)gl.DeleteTextures(1,&slot.input);
                if(slot.output && gl.DeleteTextures)gl.DeleteTextures(1,&slot.output);
            }
            if(gl.Flush)gl.Flush();
        }
        else {
            // Never run codec-private deletion pointers in a different context.
            // This frees all CPU metadata; shareable driver objects may survive
            // until share-group teardown after an unrecoverable device loss.
            if(engine.allocatedBytes())diagnostic("Windows compute context lost during cleanup: "+rebindError+
                "; freeing CPU metadata; shared driver objects may remain until share-group teardown");
            LostContextCleanup lost;
            engine.releaseGL();
        }
        // Context-local objects retire when this child is destroyed. Never issue
        // driver calls into an unrelated context after a failed rebind.
        context.destroyChild();
        forgetComputeDispatch();
        std::lock_guard<std::mutex> lock(mutex);
        for(auto& t:timers)t=Timer{};
        queried=false;counter=nullptr;removeQueries=nullptr;
        for(auto& slot:slots)slot=Slot{};
        displayed=-1;presented=false;engineBytes=0;scheduler={};
        childReady=false;releasingEngine=false;
        modActivationRevisions={};modActivationPress={};modActivationDisable={};
    }
    void process(unsigned index) {
        const auto start=timeline.empty()?0:stamp();
        auto& slot=slots[index];
        auto& gl=computeDispatch();
        if(!context.childCurrent()) {
            fail(Failure::ContextLost,"Compute worker lost its owning GL context");
            throw std::runtime_error("Compute worker lost its owning GL context");
        }
        if(slot.producer){gl.WaitSync(slot.producer,0,GL_TIMEOUT_IGNORED);gl.DeleteSync(slot.producer);slot.producer=nullptr;}
        // Receiving-context rebind follows the producer synchronization command.
        if(!gl.IsTexture(slot.input))throw GpuFault(GpuFailure::Transfer,"Host input texture is absent from child share group");
        gl.ActiveTexture(GL_TEXTURE0);gl.BindTexture(GL_TEXTURE_2D,slot.input);
        check(gl,"receive shared input");
        Timer* timer=beginTimer(slot.record);
        GpuCodecResult result;
        std::string error;
        iso::kernels::asyncRoute=true;
        const auto& frame=*slot.frame;
        Parameters effectiveRequest = frame.parameters;
        const auto activeMods = engine.modStatus();
        {
            std::lock_guard<std::mutex> lock(intentMutex);
            if (hasLatestIntent) {
                for (unsigned bay = 0; bay < ModBayCount; ++bay) {
                    const auto& queued = frame.parameters.mod(bay);
                    const auto& latest = latestIntent.mod(bay);
                    effectiveRequest.mod(bay) = latest;
                    // Retain ordered control edges only when they address this
                    // exact target request. Superseded frames never resurrect
                    // an old selection or send its trigger to a new algorithm.
                    if (queued.experiment == latest.experiment &&
                        queued.script.resetSerial == latest.script.resetSerial &&
                        activeMods.ids[bay] == latest.experiment) {
                        auto& controls = effectiveRequest.mod(bay).script;
                        if (queued.script.triggerPress > modActivationPress[bay]) {
                            controls.triggerPress = queued.script.triggerPress;
                            controls.triggerHeld = queued.script.triggerHeld;
                        }
                        if (queued.script.disableSerial > modActivationDisable[bay]) {
                            controls.disableSerial = queued.script.disableSerial;
                            controls.deactivated = queued.script.deactivated;
                        }
                    }
                }
            }
        }
        engine.setModPreparationEnabled(modPreparationEnabled.load(std::memory_order_acquire));
        if(failShader.load())throw GpuFault(GpuFailure::Shader,"Injected codec shader link failure");
        if(options.knownTexture){result.texture=slot.input;result.active=true;result.clean=true;result.frame=frame.serial;}
        else {
            const bool success=engine.process(slot.input,slot.width,slot.height,effectiveRequest,frame.timestamp,
                frame.trigger,frame.reset,frame.triggerAfterReset,result,error,frame.initialActive,
                frame.initialControlState.valid?&frame.initialControlState:nullptr,
                options.copyCodecOutputForTest?0:slot.output);
            // Forward even a failed initialization before retiring this worker.
            for (auto& line : engine.takeOptimizationDiagnostics()) diagnostic(std::move(line));
            if(!success) throw GpuFault(engine.lastFailure(),error.empty()?"GPU codec returned no output":error);
        }
        for (unsigned bay = 0; bay < ModBayCount; ++bay) {
            if (result.mods.revisions[bay] == modActivationRevisions[bay]) continue;
            modActivationRevisions[bay] = result.mods.revisions[bay];
            modActivationPress[bay] = effectiveRequest.mod(bay).script.triggerPress;
            modActivationDisable[bay] = effectiveRequest.mod(bay).script.disableSerial;
        }
        for (const auto& line : engine.takeModDiagnostics()) diagnostic(line);
        if(!result.texture)throw GpuFault(GpuFailure::Processing,"GPU codec returned an empty output texture");
        gl.MemoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT|GL_TEXTURE_FETCH_BARRIER_BIT|GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        const bool copiedOutput=result.texture!=slot.output;
        if(copiedOutput) {
            // Inactive and known-texture diagnostic paths still return input.
            // Active codec conversion writes directly to this leased slot.
            gl.CopyImageSubData(result.texture,GL_TEXTURE_2D,0,0,0,0,
                               slot.output,GL_TEXTURE_2D,0,0,0,0,slot.width,slot.height,1);
        }
        check(gl,"publish codec output in independent shared slot");
        result.texture=slot.output;
        // Qualification only. Delay the worker itself before publication,
        // independently of the host's poll-suppression injection. The wait
        // releases the queue lock, and shutdown/retry always cancels it.
        if(deferCompletion.load(std::memory_order_acquire)) {
            std::unique_lock<std::mutex> lock(mutex);
            deferred.store(true,std::memory_order_release);
            wake.wait(lock,[&]{return !deferCompletion.load() || stopping || retry;});
            deferred.store(false,std::memory_order_release);
        }
        if(timer)counter(timer->q[1],GL_TIMESTAMP);
        auto completion=gl.FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
        const auto fenceStamp=slot.record?stamp():0;
        if(!completion)throw GpuFault(GpuFailure::Transfer,"Cannot fence shared output publication");
        gl.Flush();
        {
            std::lock_guard<std::mutex> lock(mutex);
            if(slot.record){
                auto& row=timeline[slot.record-1];row.start=start;row.fence=fenceStamp;
            }
            slot.result=result;slot.completion=completion;
            if(slot.discarded || slot.generation!=generation || slot.frame->serial<=latestSerial) {
                slot.frame.reset();slot.stage=Stage::Available;++stale;
            } else slot.stage=Stage::Complete;
            engineBytes=engine.allocatedBytes();
            if(copiedOutput){++outputCopies;outputCopyBytes+=std::uint64_t(slot.width)*slot.height*4;}
            else ++directOutputFrames;
        }
    }
    bool service() {
        if(!timeline.empty()&&context.childCurrent())collect();
        int job=-1, allocation=-1;
        int width=0,height=0;std::uint64_t epoch=0;
        bool release=false;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if(stopping||retry||state==State::Failed)return false;
            release=std::exchange(releaseEngine,false);
            releasingEngine=release;
        }
        if(release)engine.releaseGL();
        auto& gl=computeDispatch();
        // All these polls are zero-timeout. Holding the lock never encloses a
        // shader call, allocation, codec processing or server-side wait.
        {
            std::lock_guard<std::mutex> lock(mutex);
            if(release){
                releasingEngine=false;
                modActivationRevisions={};modActivationPress={};modActivationDisable={};
                engineBytes=engine.allocatedBytes();
            }
            for(auto& slot:slots) {
                if(slot.stage==Stage::Retiring && fenceComplete(gl,slot.retirement))slot.stage=Stage::Available;
                if(slot.stage==Stage::Available && slot.completion && !fenceComplete(gl,slot.completion))continue;
                if(slot.stage==Stage::Cancelled && fenceComplete(gl,slot.producer))slot.stage=Stage::Available;
            }
            for(unsigned i=0;i<slots.size();++i) {
                auto& slot=slots[i];
                if(slot.stage==Stage::Queued && (job<0||slot.frame->serial<slots[unsigned(job)].frame->serial))job=int(i);
            }
            if(job>=0)slots[unsigned(job)].stage=Stage::Processing;
            else if(requestedWidth>0&&requestedHeight>0) {
                for(unsigned i=0;i<slots.size();++i) {
                    auto& slot=slots[i];
                    if(slot.stage==Stage::Empty || (slot.stage==Stage::Available && !slot.completion &&
                        (slot.generation!=generation||slot.width!=requestedWidth||slot.height!=requestedHeight))) {
                        allocation=int(i);slot.stage=Stage::Allocating;width=requestedWidth;height=requestedHeight;epoch=generation;break;
                    }
                }
            }
        }
        if(job>=0){process(unsigned(job));return true;}
        if(allocation>=0) {
            auto& slot=slots[unsigned(allocation)];allocate(slot,width,height);
            std::lock_guard<std::mutex> lock(mutex);slot.generation=epoch;slot.stage=Stage::Available;
            return true;
        }
        std::unique_lock<std::mutex> lock(mutex);
        wake.wait_for(lock,std::chrono::milliseconds(2),[&]{
            if(stopping||retry)return true;
            for(const auto& slot:slots)if(slot.stage==Stage::Queued)return true;
            return false;
        });
        return true;
    }
    void run() noexcept {
        for(;;) {
            bool ready=false;
            try {
                ready=createChild();
                if(ready){
                    { std::lock_guard<std::mutex> lock(mutex);childReady=true; }
                    while(service()){}
                }
            } catch(const GpuFault& error) {fail(Failure::ShaderOrRuntime,error.what(),error.reason);}
              catch(const std::exception& error) {fail(Failure::ShaderOrRuntime,error.what());}
              catch(...) {fail(Failure::ShaderOrRuntime,"Unknown private compute worker failure");}
            {
                std::unique_lock<std::mutex> lock(mutex);
                discardCandidates();
                if(!stopping && !retry)wake.wait(lock,[&]{return stopping||retry;});
            }
            cleanup();
            {
                std::lock_guard<std::mutex> lock(mutex);
                if(stopping)break;
                retry=false;releaseEngine=false;failure=Failure::None;detail=GpuFailure::Unknown;message.clear();state=State::Preparing;
            }
        }
        std::lock_guard<std::mutex> lock(mutex);state=State::Stopped;
    }
    void retireCaptures(GLDispatch& gl) {
        for(auto& slot:slots)if(slot.stage==Stage::Capturing) {
            slot.retirement=gl.FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
            if(slot.retirement){gl.Flush();slot.stage=Stage::Retiring;}
            else {state=State::Failed;failure=Failure::Transport;message="Cannot fence abandoned host capture";}
        }
    }
    void retireDisplayed(GLDispatch& gl) {
        if(displayed<0)return;
        auto& old=slots[unsigned(displayed)];
        if(old.stage==Stage::Displayed) {
            old.retirement=gl.FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
            if(old.retirement){gl.Flush();old.stage=Stage::Retiring;}
            else {state=State::Failed;failure=Failure::Transport;message="Cannot fence host output retirement";}
        }
        displayed=-1;presented=false;scheduler={};
    }
};

WindowsGpuWorker::WindowsGpuWorker() : WindowsGpuWorker(Options{}) {}
WindowsGpuWorker::WindowsGpuWorker(const Options& options) : impl_(std::make_unique<Impl>(options)) {}
WindowsGpuWorker::~WindowsGpuWorker(){stop();}
bool WindowsGpuWorker::start(std::string& error) {
    auto& s=*impl_;
    std::lock_guard<std::mutex> lock(s.mutex);
    if(s.attemptStarted){error=s.message;return s.state!=State::Failed;}
    s.modPreparationEnabled.store(false,std::memory_order_release);
    if(!s.context.captureHost(error)) {
        s.message=error;s.failure=Failure::HostContext;s.state=State::Failed;s.attemptStarted=true;return false;
    }
    auto& gl=computeDispatch();
    if(!gl.FenceSync||!gl.Flush||!gl.ClientWaitSync||!gl.DeleteSync) {
        error="Host context lacks shared texture synchronization";s.message=error;s.failure=Failure::Capability;s.state=State::Failed;s.attemptStarted=true;return false;
    }
    s.hostVersion=glString(gl,GL_VERSION);s.hostRenderer=glString(gl,GL_RENDERER);
    gl.GetIntegerv(GL_CONTEXT_PROFILE_MASK,&s.hostProfile);
    s.state=State::Preparing;s.failure=Failure::None;s.detail=GpuFailure::Unknown;s.message.clear();s.stopping=false;s.retry=false;s.attemptStarted=true;
    try {s.worker=std::thread([&s]{s.run();});}
    catch(const std::exception& failure){error=failure.what();s.message=error;s.failure=Failure::HostContext;s.state=State::Failed;return false;}
    error.clear();return true;
}
bool WindowsGpuWorker::serviceHostCreation() noexcept {return impl_->context.serviceHostCreation();}
bool WindowsGpuWorker::matchesCurrentHost() const noexcept {
    const auto& s=*impl_;
    return s.context.matchesHost();
}
void WindowsGpuWorker::setModCompiler(std::shared_ptr<GpuModCompiler> compiler) {
    auto& s=*impl_;std::lock_guard<std::mutex> lock(s.mutex);
    // This is lifetime configuration, never a live owner handoff.
    if(!s.attemptStarted)s.modCompiler=std::move(compiler);
}
void WindowsGpuWorker::setModPreparationEnabled(bool enabled) noexcept {
    impl_->modPreparationEnabled.store(enabled,std::memory_order_release);
}
void WindowsGpuWorker::requestRetry() noexcept {
    auto& s=*impl_;
    if(!matchesCurrentHost())return;
    auto& gl=computeDispatch();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.retireDisplayed(gl);s.retireCaptures(gl);s.discardCandidates();
    ++s.generation;s.latestSerial=0;
    if(!s.worker.joinable()){s.attemptStarted=false;s.state=State::Stopped;return;}
    s.retry=true;s.state=State::Preparing;s.message.clear();s.failure=Failure::None;s.detail=GpuFailure::Unknown;s.wake.notify_all();
}
bool WindowsGpuWorker::drainPending() noexcept {
    auto& s=*impl_;
    if(!matchesCurrentHost())return false;
    std::unique_lock<std::mutex> lock(s.mutex,std::try_to_lock);
    if(!lock || s.stopping || s.retry || s.state==State::Failed || s.state==State::Stopped)return false;
    // Release only presentation pins. The worker continues to own and
    // poll producer, completion and retirement fences until they signal.
    s.discardCandidates();
    s.wake.notify_one();
    return s.drained();
}
bool WindowsGpuWorker::restartCodec(std::uint64_t generation) noexcept {
    auto& s=*impl_;
    if(!matchesCurrentHost())return false;
    std::unique_lock<std::mutex> lock(s.mutex,std::try_to_lock);
    if(!lock || !s.drained() || s.generation==generation)return false;
    s.generation=generation;s.latestSerial=0;s.releaseEngine=true;
    s.state=State::Preparing;
    s.modPreparationEnabled.store(false,std::memory_order_release);
    s.wake.notify_one();
    return true;
}
bool WindowsGpuWorker::acquireInput(int width,int height,std::uint64_t generation,Input& input) {
    input={};auto& s=*impl_;
    if(!matchesCurrentHost()){s.fail(Failure::ContextLost,"FFGL host context changed during compute attempt");return false;}
    std::unique_lock<std::mutex> lock(s.mutex,std::try_to_lock);
    if(!lock.owns_lock() && !retryCaptureLock(lock))return false;
    if(s.state==State::Failed||s.state==State::Stopped||s.retry||s.stopping)return false;
    s.requestedWidth=width;s.requestedHeight=height;
    if(s.generation!=generation){s.retireDisplayed(computeDispatch());s.discardCandidates();s.generation=generation;s.latestSerial=0;}
    s.wake.notify_one();
    auto& gl=computeDispatch();
    for(unsigned i=0;i<s.slots.size();++i) {
        auto& slot=s.slots[i];
        if(slot.stage!=Impl::Stage::Available||slot.width!=width||slot.height!=height||slot.generation!=generation)continue;
        try {if(!s.fenceComplete(gl,slot.completion))continue;}
        catch(const std::exception& error){s.state=State::Failed;s.failure=Failure::Transport;s.message=error.what();return false;}
        slot.capture=s.timeline.empty()?0:stamp();
        slot.stage=Impl::Stage::Capturing;slot.lease=++s.lease;
        input={slot.input,i,slot.lease,generation,width,height};return true;
    }
    ++s.skipped;return false;
}
bool WindowsGpuWorker::submit(const Input& input,const Frame& frame,std::string& error) {
    auto& s=*impl_;
    if(!matchesCurrentHost()){error="Host context changed before shared input submission";s.fail(Failure::ContextLost,error);return false;}
    std::lock_guard<std::mutex> lock(s.mutex);
    if(input.slot>=s.slots.size()){error="Invalid input slot";return false;}
    auto& slot=s.slots[input.slot];
    if(slot.stage!=Impl::Stage::Capturing||slot.lease!=input.lease||slot.generation!=frame.generation||
       slot.generation!=s.generation||s.state==State::Failed||s.stopping||s.retry) {
        error="Input lease expired before submission";return false;
    }
    auto& gl=computeDispatch();slot.producer=gl.FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
    if(!slot.producer){error="Cannot fence host input publication";s.state=State::Failed;s.failure=Failure::Transport;s.message=error;return false;}
    slot.record=0;
    if(s.traceCount<s.timeline.size()){
        slot.record=++s.traceCount;
        s.timeline[slot.record-1]={frame.serial,frame.generation,slot.capture,stamp()};
    }
    gl.Flush();slot.frame=frame;slot.discarded=false;slot.observed=false;slot.releasedOriginal=false;
    slot.accepted=Clock::now();slot.stage=Impl::Stage::Queued;++s.submitted;s.wake.notify_one();error.clear();return true;
}
void WindowsGpuWorker::cancelInput(const Input& input) noexcept {
    auto& s=*impl_;if(!matchesCurrentHost())return;
    std::lock_guard<std::mutex> lock(s.mutex);
    if(input.slot>=s.slots.size())return;
    auto& slot=s.slots[input.slot];
    if(slot.stage!=Impl::Stage::Capturing||slot.lease!=input.lease)return;
    auto& gl=computeDispatch();slot.retirement=gl.FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);gl.Flush();
    if(slot.retirement)slot.stage=Impl::Stage::Retiring;
    else {s.state=State::Failed;s.failure=Failure::Transport;s.message="Cannot fence cancelled input capture";}
    s.wake.notify_one();
}
bool WindowsGpuWorker::poll(std::uint64_t generation,Delivery& delivery,
        bool (*eligible)(const Frame&,void*),void* opaque) {
    struct Compatibility { bool (*callback)(const Frame&,void*); void* user; } state{eligible,opaque};
    const auto adapter=[](const Frame& frame,const GpuCodecResult&,void* context) {
        const auto& call=*static_cast<Compatibility*>(context);
        return !call.callback || call.callback(frame,call.user);
    };
    return pollEffective(generation,delivery,adapter,&state);
}
void WindowsGpuWorker::publishModIntent(const Parameters& parameters) {
    auto& s=*impl_;
    std::lock_guard<std::mutex> lock(s.intentMutex);
    s.latestIntent=parameters;s.hasLatestIntent=true;
}
bool WindowsGpuWorker::pollEffective(std::uint64_t generation,Delivery& delivery,
        bool (*eligible)(const Frame&,const GpuCodecResult&,void*),void* opaque,PollInfo* info) {
    if(info){
        info->completed=info->late=0;
        info->reserved=info->pending=info->processing=0;
        info->inspected=false;
    }
    auto& s=*impl_;if(!matchesCurrentHost())return false;
    std::unique_lock<std::mutex> lock(s.mutex,std::try_to_lock);
    if(!lock.owns_lock()||generation!=s.generation||s.state==State::Failed||s.stopping||s.retry)return false;
    const bool hold=s.holdCompletion.load();
    if(!info && hold)return false;
    if(info)info->inspected=true;
    auto& gl=computeDispatch();int chosen=-1,reserved=-1;
    auto drop=[&](Impl::Slot& slot){
        slot.frame.reset();slot.stage=Impl::Stage::Available;++s.stale;
    };
    for(unsigned i=0;i<s.slots.size();++i) {
        auto& slot=s.slots[i];
        if(slot.stage!=Impl::Stage::Complete && slot.stage!=Impl::Stage::Queued &&
           slot.stage!=Impl::Stage::Processing)continue;
        auto& key=slot.frame->temporal;
        const bool current=info && slot.generation==generation && !slot.discarded &&
            (!info->stream || info->stream==key.stream) && (!info->revision || info->revision==key.revision);
        if(current && slot.stage==Impl::Stage::Processing)info->processing=key.source;
        // The worker uses private input/output textures. Once behind the
        // committed display it cannot need this GL history lease again.
        // Keep the frame metadata and let ordered codec processing finish.
        if(current && key.source && key.source<info->visible){
            key.pin.reset();
            slot.releasedOriginal=true;
        }
        auto pending=[&]{
            if(current && key.pin && key.source && key.source>=info->visible &&
               (!info->pending || key.source<info->pending))info->pending=key.source;
        };
        if(slot.stage!=Impl::Stage::Complete || hold){pending();continue;}
        try {
            auto* r=slot.record?&s.timeline[slot.record-1]:nullptr;
            if(!s.fenceComplete(gl,slot.completion)){
                if(r)r->lastPending=stamp();
                pending();
                continue;
            }
            if(r&&!r->firstReady)r->firstReady=stamp();
        }
        catch(const std::exception& error){s.state=State::Failed;s.failure=Failure::Transport;s.message=error.what();return false;}
        if(!slot.observed){
            slot.observed=true;
            if(info)++info->completed;
        }
        if(slot.generation!=generation||slot.frame->serial<=s.latestSerial||(eligible&&!eligible(*slot.frame,slot.result,opaque))) {
            drop(slot);continue;
        }
        if(slot.releasedOriginal || (info && key.source<info->visible)){
            if(current && key.source<info->visible)++info->late;
            drop(slot);continue;
        }
        if(info && key.source>info->latest) {
            // Leave at most one early result in Complete, owning both the
            // texture and its original. Revalidate all controls on every
            // subsequent poll. Never advance the displayed serial here.
            if(reserved<0 || key.source<info->reserved){
                if(reserved>=0)drop(s.slots[unsigned(reserved)]);
                reserved=int(i);info->reserved=key.source;
            }else drop(slot);
            continue;
        }
        if(chosen<0||slot.frame->serial>s.slots[unsigned(chosen)].frame->serial)chosen=int(i);
    }
    // Poll precedes input capture. Waking the worker on either poll outcome
    // races the host for the input lock. Submit and allocation still wake it.
    if(chosen<0)return false;
    auto& slot=s.slots[unsigned(chosen)];
    // Shared objects are rebound in the receiving context after completion.
    // Restore host binding exactly; the wrapper subsequently binds for its draw.
    GLint active=0,bound=0;gl.GetIntegerv(GL_ACTIVE_TEXTURE,&active);gl.ActiveTexture(GL_TEXTURE0);
    gl.GetIntegerv(GL_TEXTURE_BINDING_2D,&bound);
    const bool shared=gl.IsTexture(slot.output)!=GL_FALSE;
    if(shared)gl.BindTexture(GL_TEXTURE_2D,slot.output);
    gl.BindTexture(GL_TEXTURE_2D,GLuint(bound));gl.ActiveTexture(GLenum(active));
    if(!shared){s.state=State::Failed;s.failure=Failure::ShareGroup;s.detail=GpuFailure::Transfer;s.message="Worker output is absent from host share group";return false;}
    s.retireDisplayed(gl);if(s.state==State::Failed)return false;
    slot.stage=Impl::Stage::Displayed;s.displayed=chosen;s.presented=false;s.latestSerial=slot.frame->serial;
    s.state=State::Active;s.scheduler=slot.result.scheduler;++s.delivered;
    s.modPreparationEnabled.store(true,std::memory_order_release);
    delivery.result=slot.result;delivery.frame=std::move(*slot.frame);delivery.slot=unsigned(chosen);
    slot.frame.reset(); // Only the host delivery/display now owns the source.
    if(slot.record)s.timeline[slot.record-1].accept=stamp();
    delivery.latencySeconds=std::chrono::duration<double>(Clock::now()-slot.accepted).count();
    for(auto& old:s.slots)if(old.stage==Impl::Stage::Complete&&old.frame->serial<=s.latestSerial){
        if(reserved>=0 && &old==&s.slots[unsigned(reserved)])info->reserved=0;
        drop(old);
    }
    return true;
}
void WindowsGpuWorker::markPresented() noexcept {
    auto& s=*impl_;std::lock_guard<std::mutex> lock(s.mutex);
    if(!s.presented&&s.displayed>=0){
        auto i=s.slots[unsigned(s.displayed)].record;
        if(i)s.timeline[i-1].display=stamp();
    }
    s.presented=true;
}
std::vector<WindowsGpuWorker::SerialTrace> WindowsGpuWorker::serialTrace() const {
    auto& s=*impl_;std::lock_guard<std::mutex> lock(s.mutex);
    return {s.timeline.begin(),s.timeline.begin()+s.traceCount};
}
void WindowsGpuWorker::discardDelivery() noexcept {
    auto& s=*impl_;if(!matchesCurrentHost())return;
    std::lock_guard<std::mutex> lock(s.mutex);s.retireDisplayed(computeDispatch());s.wake.notify_one();
}
void WindowsGpuWorker::invalidate(std::uint64_t generation,bool releaseEngine) noexcept {
    auto& s=*impl_;const bool host=matchesCurrentHost();
    std::lock_guard<std::mutex> lock(s.mutex);
    if(host){s.retireDisplayed(computeDispatch());s.retireCaptures(computeDispatch());}
    s.generation=generation;s.latestSerial=0;s.releaseEngine=s.releaseEngine||releaseEngine;
    if(releaseEngine)s.modPreparationEnabled.store(false,std::memory_order_release);
    s.discardCandidates();
    if(s.state==State::Active)s.state=State::Preparing;
    s.wake.notify_one();
}
void WindowsGpuWorker::stop() noexcept {
    if(!impl_)return;auto& s=*impl_;
    const bool host=matchesCurrentHost();
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        if(host){s.retireDisplayed(computeDispatch());s.retireCaptures(computeDispatch());}
        s.discardCandidates();
        s.stopping=true;s.modPreparationEnabled.store(false,std::memory_order_release);s.wake.notify_all();
    }
    s.context.cancelCreation();
    if(s.worker.joinable())s.worker.join();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.attemptStarted=false;s.state=State::Stopped;s.context.clearHost();
}
WindowsGpuWorker::Status WindowsGpuWorker::status() const {
    const auto& s=*impl_;std::lock_guard<std::mutex> lock(s.mutex);Status result;
    result.state=s.state;result.failure=s.failure;result.detail=s.detail;result.message=s.message;result.submitted=s.submitted;
    result.delivered=s.delivered;result.skipped=s.skipped;result.stale=s.stale;result.allocatedBytes=s.engineBytes;
    result.directOutputFrames=s.directOutputFrames;result.outputCopies=s.outputCopies;result.outputCopyBytes=s.outputCopyBytes;
    for(const auto& slot:s.slots){if(slot.stage!=Impl::Stage::Empty&&slot.stage!=Impl::Stage::Available)++result.occupiedSlots;if(slot.stage!=Impl::Stage::Allocating)result.allocatedBytes+=std::uint64_t(slot.width)*slot.height*8;}
    return result;
}
std::vector<std::string> WindowsGpuWorker::takeDiagnostics() {
    auto& s=*impl_;std::lock_guard<std::mutex> lock(s.mutex);auto result=std::move(s.diagnostics);s.diagnostics.clear();return result;
}
std::int32_t WindowsGpuWorker::schedulerInfo(ISOGpuSchedulerInfo& output,std::uint32_t flags) const noexcept {
    if(output.struct_size!=sizeof(output)||output.abi_version!=ISO_GPU_DIAGNOSTICS_ABI_VERSION||output.reserved||
       (flags&~std::uint32_t(ISO_GPU_DIAGNOSTICS_READ_GUARD)))return ISO_GPU_DIAGNOSTICS_INVALID_ARGUMENT;
    auto& s=*impl_;std::lock_guard<std::mutex> lock(s.mutex);
    if(!s.scheduler.frame_id)return ISO_GPU_DIAGNOSTICS_NO_FRAME;
    if(flags&ISO_GPU_DIAGNOSTICS_READ_GUARD)return ISO_GPU_DIAGNOSTICS_READBACK_FAILED;
    output=s.scheduler;return ISO_GPU_DIAGNOSTICS_OK;
}
void WindowsGpuWorker::setHoldCompletionForTest(bool hold) noexcept {impl_->holdCompletion.store(hold);impl_->wake.notify_one();}
void WindowsGpuWorker::setDeferCompletionForTest(bool defer) noexcept {
    auto& s=*impl_;
    std::lock_guard<std::mutex> lock(s.mutex);
    s.deferCompletion.store(defer,std::memory_order_release);s.wake.notify_one();
}
bool WindowsGpuWorker::deferredForTest() const noexcept {
    return impl_->deferred.load(std::memory_order_acquire);
}
void WindowsGpuWorker::setFailureInjectionForTest(bool refuse,bool shader) noexcept {impl_->refuseContext.store(refuse);impl_->failShader.store(shader);}
} // namespace iso::windows
#endif
