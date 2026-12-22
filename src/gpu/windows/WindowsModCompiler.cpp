#include "WindowsModCompiler.hpp"
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
#include "SharedComputeContext.hpp"
#include "WindowsGLDispatch.hpp"
#include "../mods/GpuModTrace.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>

namespace iso::windows {
namespace {
using Clock = std::chrono::steady_clock;
constexpr std::size_t MaxDemand = 5; // three targets and two dependencies
constexpr std::size_t MaxPrograms = 94;
std::string contextText(GLDispatch& gl, GLenum key) {
    const auto* value = gl.GetString ? gl.GetString(key) : nullptr;
    return value ? reinterpret_cast<const char*>(value) : "unavailable";
}
}
struct WindowsModCompiler::Impl {
    struct Record {
        GpuModProgramState state = GpuModProgramState::Missing;
        std::shared_ptr<const GpuModProgramRequest> request;
        GLuint program = 0;
        GLsync fence = nullptr;
        std::uint64_t retryToken = 0;
        std::string error;
        Clock::time_point started{};
        bool slowReported = false;
    };
    explicit Impl(const Options& o) : options(o), hold(o.holdCompletion), failKey(o.failKey) {
        // Capture only. First demand starts the compiler, which requests
        // creation on a subsequent host callback and binds the child itself.
        if (!context.captureHost(contextError)) return;
        auto& gl = computeDispatch();
        hostRenderer = contextText(gl, GL_RENDERER);
    }
    Options options;
    SharedComputeContext context;
    std::string hostRenderer, contextError;
    mutable std::mutex mutex;
    std::condition_variable wake;
    std::thread thread;
    std::map<int, Record> records;
    std::array<int, MaxDemand> demand{};
    std::size_t demandCount = 0, rotation = 0;
    bool stopping = false, started = false;
    std::atomic<bool> hold{false};
    std::atomic<int> failKey{0};
    std::atomic<std::uint64_t> builds{0};
    std::vector<std::string> diagnostics;
    void diagnostic(std::string line) {
        std::lock_guard<std::mutex> guard(mutex);
        if (diagnostics.size() < 256) diagnostics.push_back(std::move(line));
    }
    void preparationTraceLocked(const char* stage,const GpuModProgramRequest& request) noexcept {
        if(!gpuModTraceEnabled() || diagnostics.size()>=256)return;
        try {
            diagnostics.push_back(gpuModTraceLine(stage,request.traceSession,request.bay,
                request.modId,request.requestSerial,0,request.key));
        } catch(...) {} // Optional diagnostics must not fail preparation.
    }
    void preparationTrace(const char* stage,const GpuModProgramRequest& request) noexcept {
        if(!gpuModTraceEnabled())return;
        try {
            std::lock_guard<std::mutex> guard(mutex);
            preparationTraceLocked(stage,request);
        } catch(...) {}
    }
    static void trace(void* opaque,const char* operation,unsigned object,double seconds,
                      const char* label,const char* log,bool failed) {
        auto& s=*static_cast<Impl*>(opaque);
        char line[512];
        std::snprintf(line,sizeof(line),"Mod compiler %s label=%s object=%u elapsed=%.6fs status=%s",
                      operation,label,object,seconds,failed?"failed":"passed");
        s.diagnostic(line);
        if (failed && log && *log) s.diagnostic(std::string("Mod compiler driver log: ")+log);
    }
    std::shared_ptr<const GpuModProgramRequest> next() {
        std::unique_lock<std::mutex> lock(mutex);
        wake.wait(lock,[&] {
            if(stopping)return true;
            for(std::size_t i=0;i<demandCount;++i)
                if(records.at(demand[i]).state==GpuModProgramState::Queued)return true;
            return false;
        });
        if(stopping)return {};
        // Dependencies first. Remaining selected variants rotate fairly even
        // if repeated edits keep one bay at the front of the demand vector.
        for (int common : {GpuModMixKey,GpuModGateKey}) {
            const auto found=records.find(common);
            if(found!=records.end()&&found->second.state==GpuModProgramState::Queued) {
                found->second.state=GpuModProgramState::Building;
                found->second.started=Clock::now();found->second.slowReported=false;
                return found->second.request;
            }
        }
        for(std::size_t offset=0;offset<demandCount;++offset) {
            const auto index=(rotation+offset)%demandCount;
            auto& entry=records.at(demand[index]);
            if(entry.state!=GpuModProgramState::Queued)continue;
            rotation=(index+1)%demandCount;
            entry.state=GpuModProgramState::Building;entry.started=Clock::now();entry.slowReported=false;
            return entry.request;
        }
        return {};
    }
    void publish(const GpuModProgramRequest& request,GLuint program,GLsync fence,std::string error) {
        std::lock_guard<std::mutex> guard(mutex);
        auto& record=records.at(request.key);
        record.program=program;record.fence=fence;record.error=std::move(error);
        record.state=record.error.empty()?GpuModProgramState::Waiting:GpuModProgramState::Failed;
    }
    void run() noexcept {
        bool valid=false;
        try {
            if(options.refuseContext) throw std::runtime_error("Injected compiler sharing refusal");
            if(!contextError.empty())throw std::runtime_error(contextError);
            std::string error;
            if(!context.createChild(error))throw std::runtime_error(error);
            forgetComputeDispatch();
            auto& gl=computeDispatch();
            if(!gl.version43 || !gl.FenceSync || !gl.Flush || !gl.ClientWaitSync ||
               !gl.DeleteSync || !gl.CreateShader || !gl.CreateProgram || !gl.GetProgramiv)
                throw std::runtime_error("Compiler child lacks OpenGL 4.3 shader/sync entry points");
            if(contextText(gl,GL_RENDERER)!=hostRenderer)
                throw std::runtime_error("Compiler renderer differs from host; sharing rejected");
            const char* timing=std::getenv("ISO_DATAMOSH_DIAGNOSTICS");
            setTraceSink(&trace,this,timing&&*timing&&*timing!='0');
            diagnostic("Mod compiler ready: renderer="+hostRenderer+"; OpenGL="+contextText(gl,GL_VERSION)+
                       "; pixel format="+std::to_string(context.pixelFormat()));
            valid=true;
        } catch(const std::exception& error) {contextError=error.what();diagnostic("Mod compiler unavailable: "+contextError);}
          catch(...) {contextError="Unknown compiler context failure";diagnostic(contextError);}
        for(;;) {
            auto request=next();
            if(!request) {std::lock_guard<std::mutex> guard(mutex);if(stopping)break;continue;}
            GLuint program=0;GLsync fence=nullptr;std::string error;
            const auto begin=Clock::now();
            preparationTrace("build-start",*request);
            try {
                if(!valid)throw std::runtime_error(contextError);
                // A receiving-context validation failure retains its artifact
                // here. Delete only in the compiler's known owning share group;
                // an incompatible consumer may have unrelated numeric names.
                GLuint retiredProgram=0;GLsync retiredFence=nullptr;
                {
                    std::lock_guard<std::mutex> guard(mutex);
                    auto& record=records.at(request->key);
                    retiredProgram=std::exchange(record.program,0);
                    retiredFence=std::exchange(record.fence,nullptr);
                }
                auto& ownerGl=computeDispatch();
                if(retiredFence)ownerGl.DeleteSync(retiredFence);
                if(retiredProgram)ownerGl.DeleteProgram(retiredProgram);
                if(retiredFence||retiredProgram) {
                    const auto retirementError=ownerGl.GetError();
                    if(retirementError==GL_CONTEXT_LOST)throw std::runtime_error("Compiler context lost while retiring a failed candidate");
                }
                if(failKey.load(std::memory_order_acquire)==request->key)
                    throw std::runtime_error("Injected requested-program compile failure");
                builds.fetch_add(1,std::memory_order_relaxed);
                program=buildGpuModProgram(*request);
                if(!program)throw std::runtime_error("Requested-program builder returned no program");
                auto& gl=computeDispatch();
                fence=gl.FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
                if(!fence)throw std::runtime_error("Cannot fence requested-program publication");
                gl.Flush();
            } catch(const std::exception& failure) {error=failure.what();}
              catch(...) {error="Unknown requested-program preparation failure";}
            if(!error.empty()&&valid) {
                auto& gl=computeDispatch();if(fence)gl.DeleteSync(fence);if(program)gl.DeleteProgram(program);
                fence=nullptr;program=0;
            }
            const auto elapsed=std::chrono::duration<double>(Clock::now()-begin).count();
            preparationTrace("build-end",*request);
            char line[768];
            std::snprintf(line,sizeof(line),"Mod preparation bay=B%u id=%d key=%d request=%llu label=%s elapsed=%.6fs status=%s%s%s",
                request->bay+1,request->modId,request->key,
                static_cast<unsigned long long>(request->requestSerial),request->label.c_str(),elapsed,
                error.empty()?"published":"failed",error.empty()?"":" error=",error.c_str());
            diagnostic(line);
            if(elapsed>2.0)diagnostic("Mod compiler driver call exceeded 2 seconds; no frame-thread wait was issued");
            publish(*request,program,fence,std::move(error));
        }
        setTraceSink(nullptr,nullptr);
        // Only final destruction reaches this join/cleanup boundary. All owner
        // engines have released program references before wrapper destruction.
        if(valid && context.childCurrent()) {
            auto& gl=computeDispatch();
            for(auto& item:records) {
                auto& record=item.second;
                if(record.fence)gl.DeleteSync(record.fence);
                if(record.program)gl.DeleteProgram(record.program);
                record.program=0;record.fence=nullptr;
            }
            gl.Flush();
        }
        context.destroyChild();forgetComputeDispatch();
    }
};
WindowsModCompiler::WindowsModCompiler():WindowsModCompiler(Options{}){}
WindowsModCompiler::WindowsModCompiler(const Options& options):impl_(std::make_unique<Impl>(options)){}
WindowsModCompiler::~WindowsModCompiler() {
    if(!impl_)return;auto& s=*impl_;
    {std::lock_guard<std::mutex> guard(s.mutex);s.stopping=true;s.demandCount=0;s.wake.notify_all();}
    s.context.cancelCreation();
    if(s.thread.joinable())s.thread.join();
    s.context.clearHost();
}
void WindowsModCompiler::setDemand(const std::vector<GpuModProgramRequest>& requests) {
    auto& s=*impl_;
    std::lock_guard<std::mutex> guard(s.mutex);
    if(s.stopping)return;
    s.demandCount=0;
    for(const auto& request:requests) {
        if(!request.key || s.demandCount==MaxDemand)continue;
        if(std::find(s.demand.begin(),s.demand.begin()+s.demandCount,request.key)!=s.demand.begin()+s.demandCount)continue;
        auto found=s.records.find(request.key);
        if(found==s.records.end()) {
            if(s.records.size()==MaxPrograms)continue;
            found=s.records.emplace(request.key,Impl::Record{}).first;
        }
        auto& record=found->second;
        s.demand[s.demandCount++]=request.key;
        if(record.state==GpuModProgramState::Ready || record.state==GpuModProgramState::Waiting ||
           record.state==GpuModProgramState::Building)continue;
        if((record.state==GpuModProgramState::Failed || record.state==GpuModProgramState::Queued) &&
           record.retryToken==request.retryToken)continue;
        record.request=std::make_shared<GpuModProgramRequest>(request);
        record.retryToken=request.retryToken;record.error.clear();record.state=GpuModProgramState::Queued;
        s.preparationTraceLocked("queue-admission",request);
    }
    for(auto& item:s.records) {
        auto& record=item.second;
        if(record.state==GpuModProgramState::Queued &&
           std::find(s.demand.begin(),s.demand.begin()+s.demandCount,item.first)==s.demand.begin()+s.demandCount) {
            record.state=GpuModProgramState::Missing;record.request.reset();
        }
    }
    bool miss=false;
    for(std::size_t i=0;i<s.demandCount;++i)if(s.records.at(s.demand[i]).state==GpuModProgramState::Queued)miss=true;
    if(miss&&!s.started) {
        try {s.thread=std::thread([&s]{s.run();});s.started=true;}
        catch(const std::exception& error) {
            for(std::size_t i=0;i<s.demandCount;++i){auto& record=s.records.at(s.demand[i]);record.state=GpuModProgramState::Failed;record.error=error.what();}
        }
    }
    s.wake.notify_one();
}
void WindowsModCompiler::poll() {
    auto& s=*impl_;
    {
        std::lock_guard<std::mutex> guard(s.mutex);
        const auto now=Clock::now();
        for(auto& item:s.records) {
            auto& record=item.second;
            if(record.state==GpuModProgramState::Building && !record.slowReported &&
               now-record.started>std::chrono::seconds(2)) {
                record.slowReported=true;
                if(s.diagnostics.size()<256)s.diagnostics.push_back("Mod compiler still preparing key="+
                    std::to_string(item.first)+" after 2 seconds; frame owner continues without waiting");
            }
        }
    }
    if(s.hold.load(std::memory_order_acquire))return;
    struct Pending {int key;GLuint program;GLsync fence;};
    std::array<Pending,MaxPrograms> pending{};std::size_t count=0;
    {
        std::lock_guard<std::mutex> guard(s.mutex);
        for(const auto& item:s.records)if(item.second.state==GpuModProgramState::Waiting)
            pending[count++]={item.first,item.second.program,item.second.fence};
    }
    auto& gl=computeDispatch();
    for(std::size_t i=0;i<count;++i) {
        const auto& value=pending[i];
        const GLenum ready=gl.ClientWaitSync ? gl.ClientWaitSync(value.fence,0,0) : GL_WAIT_FAILED;
        // Consume only each candidate operation's error, even on a failed
        // result. Leaving it latched would falsely fail the live Mod's next
        // healthy dispatch. A lost live context remains a fatal engine error.
        const GLenum waitError=gl.GetError ? gl.GetError() : GL_INVALID_OPERATION;
        if(waitError==GL_CONTEXT_LOST)throw std::runtime_error("GPU context lost while polling a Mod candidate");
        if(ready!=GL_ALREADY_SIGNALED && ready!=GL_CONDITION_SATISFIED &&
           ready!=GL_WAIT_FAILED && waitError==GL_NO_ERROR)continue;
        std::string error;
        if(ready==GL_WAIT_FAILED || waitError!=GL_NO_ERROR)error="Requested-program receiving-context fence poll failed";
        else {
            // A successful shared fence must also expose an actually linked
            // program in the consuming context. No binding or uniform changes.
            GLint linked=0;gl.GetProgramiv(value.program,GL_LINK_STATUS,&linked);
            const GLenum programError=gl.GetError();
            if(programError==GL_CONTEXT_LOST)throw std::runtime_error("GPU context lost while validating a Mod candidate");
            if(!linked || programError!=GL_NO_ERROR)error="Requested program is unavailable in the receiving share group";
        }
        bool fenceDeleted=false;
        if(error.empty()) {
            gl.DeleteSync(value.fence);
            const GLenum deleteError=gl.GetError();
            if(deleteError==GL_CONTEXT_LOST)throw std::runtime_error("GPU context lost while adopting a Mod candidate");
            fenceDeleted=deleteError==GL_NO_ERROR;
            if(!fenceDeleted)error="Requested-program receiving-context fence disposal failed";
        }
        std::lock_guard<std::mutex> guard(s.mutex);
        auto& record=s.records.at(value.key);
        if(fenceDeleted)record.fence=nullptr;
        // Failed artifacts stay bounded in this key's slot. The compiler child
        // disposes them on an explicit retry or final teardown; never delete an
        // unvalidated numeric program name in the receiving context.
        record.error=std::move(error);
        record.state=record.error.empty()?GpuModProgramState::Ready:GpuModProgramState::Failed;
        if(record.error.empty() && record.request)s.preparationTraceLocked("consumer-ready",*record.request);
        if(!record.error.empty()&&s.diagnostics.size()<256)s.diagnostics.push_back(record.error);
    }
}
GpuModProgramView WindowsModCompiler::lookup(int key) const {
    const auto& s=*impl_;std::lock_guard<std::mutex> guard(s.mutex);
    const auto found=s.records.find(key);if(found==s.records.end())return {};
    return {found->second.state,found->second.state==GpuModProgramState::Ready?found->second.program:0,found->second.error};
}
void WindowsModCompiler::suspend() noexcept {
    auto& s=*impl_;std::lock_guard<std::mutex> guard(s.mutex);s.demandCount=0;
    for(auto& item:s.records)if(item.second.state==GpuModProgramState::Queued){item.second.state=GpuModProgramState::Missing;item.second.request.reset();}
    s.wake.notify_one();
}
std::vector<std::string> WindowsModCompiler::takeDiagnostics() {
    auto& s=*impl_;std::lock_guard<std::mutex> guard(s.mutex);std::vector<std::string> result;result.swap(s.diagnostics);return result;
}
bool WindowsModCompiler::serviceHostCreation() noexcept {return impl_->context.serviceHostCreation();}
bool WindowsModCompiler::matchesCurrentHost() const noexcept{return impl_->context.matchesHost();}
void WindowsModCompiler::setHoldCompletionForTest(bool hold) noexcept{impl_->hold.store(hold,std::memory_order_release);}
void WindowsModCompiler::setFailureKeyForTest(int key) noexcept{impl_->failKey.store(key,std::memory_order_release);}
std::uint64_t WindowsModCompiler::buildCountForTest() const noexcept{return impl_->builds.load(std::memory_order_relaxed);}
std::shared_ptr<WindowsModCompiler> makeWindowsModCompiler(){return std::make_shared<WindowsModCompiler>();}
} // namespace iso::windows
#endif
