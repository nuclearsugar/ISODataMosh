#include "SharedComputeContext.hpp"
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
#include <cstdint>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <stdexcept>
#include <string>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <map>
#else
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <cstdio>
#include <dlfcn.h>
#include <vector>
#endif

namespace iso::windows {
namespace {
#if defined(_WIN32)
using CreateContext = HGLRC (WINAPI*)(HDC,HGLRC,const int*);
constexpr int WglMajor=0x2091,WglMinor=0x2092,WglProfileMask=0x9126,WglCoreProfile=1;
constexpr const char* WindowClass="ISODataMosh.PrivateCompute.1";
struct ClassRegistration {unsigned users=0;bool owned=false;};
std::mutex classMutex;
std::map<HINSTANCE,ClassRegistration> classes;
std::string platformError(const char* operation) {
    return std::string(operation)+" (Win32 "+std::to_string(GetLastError())+")";
}
void acquireWindowClass(HINSTANCE module) {
    std::lock_guard<std::mutex> lock(classMutex);
    auto& record=classes[module];
    if(!record.users) {
        WNDCLASSA existing{};
        if(!GetClassInfoA(module,WindowClass,&existing)) {
            WNDCLASSA description{};description.style=CS_OWNDC;
            description.lpfnWndProc=DefWindowProcA;description.hInstance=module;
            description.lpszClassName=WindowClass;
            if(!RegisterClassA(&description)) {
                classes.erase(module);
                throw std::runtime_error(platformError("RegisterClass(private compute window)"));
            }
            record.owned=true;
        }
    }
    ++record.users;
}
void releaseWindowClass(HINSTANCE module) noexcept {
    std::lock_guard<std::mutex> lock(classMutex);
    const auto found=classes.find(module);if(found==classes.end())return;
    auto& record=found->second;
    if(record.users && --record.users==0) {
        if(record.owned)UnregisterClassA(WindowClass,module);
        classes.erase(found);
    }
}
bool compatiblePixelFormat(const PIXELFORMATDESCRIPTOR& a,const PIXELFORMATDESCRIPTOR& b) noexcept {
    constexpr DWORD flags=PFD_DRAW_TO_WINDOW|PFD_SUPPORT_OPENGL|PFD_DOUBLEBUFFER|PFD_STEREO;
    return (a.dwFlags&flags)==(b.dwFlags&flags) && a.iPixelType==b.iPixelType &&
        a.cColorBits==b.cColorBits && a.cRedBits==b.cRedBits && a.cGreenBits==b.cGreenBits &&
        a.cBlueBits==b.cBlueBits && a.cAlphaBits==b.cAlphaBits && a.cDepthBits==b.cDepthBits &&
        a.cStencilBits==b.cStencilBits && a.iLayerType==b.iLayerType;
}
#else
std::string platformError(const char* operation) {
    char code[16]{};std::snprintf(code,sizeof(code),"0x%04X",unsigned(eglGetError()));
    return std::string(operation)+" (EGL "+code+")";
}
#endif
} // namespace

struct SharedComputeContext::Impl {
    // Independent of the codec, compiler, and texture-ring locks. The
    // drawable and captured identity are immutable while a request is posted.
    std::mutex handoff;
    std::condition_variable completed;
    std::atomic<bool> pending{false};
    bool cancelled=false;
    enum class Result { Created, WrongHost, DriverError, BindingChanged };
    Result result=Result::WrongHost;
    unsigned long driverError=0;
#if defined(_WIN32)
    HGLRC host=nullptr,child=nullptr;
    HDC hostDc=nullptr,childDc=nullptr;
    HWND childWindow=nullptr;
    HINSTANCE module=nullptr;
    CreateContext create=nullptr;
    PIXELFORMATDESCRIPTOR hostFormat{};
    int format=0,monitorX=0,monitorY=0;
    bool classAcquired=false;
#else
    EGLDisplay display=EGL_NO_DISPLAY;
    EGLContext host=EGL_NO_CONTEXT,child=EGL_NO_CONTEXT;
    EGLSurface hostDraw=EGL_NO_SURFACE,hostRead=EGL_NO_SURFACE,childSurface=EGL_NO_SURFACE;
    EGLConfig config{};
    int format=0;
#endif
};
SharedComputeContext::SharedComputeContext():impl_(std::make_unique<Impl>()){}
// The worker owner joins before destroying this object. The module reference
// is released only on this host-side lifetime boundary, never on the worker.
SharedComputeContext::~SharedComputeContext(){clearHost();}

bool SharedComputeContext::captureHost(std::string& error) {
    auto& s=*impl_;error.clear();
    // Only before starting a new owner thread, never on a live retry.
    s.cancelled=false;
#if defined(_WIN32)
    if(s.child||s.childDc||s.childWindow){error="Cannot capture a new host before compute context cleanup";return false;}
    clearHost();
    s.host=wglGetCurrentContext();s.hostDc=wglGetCurrentDC();
    if(!s.host||!s.hostDc){error="No valid current FFGL host context";return false;}
    s.format=GetPixelFormat(s.hostDc);
    if(!s.format||!DescribePixelFormat(s.hostDc,s.format,sizeof(s.hostFormat),&s.hostFormat)) {
        error=platformError("Capture host pixel format");return false;
    }
    s.create=reinterpret_cast<CreateContext>(resolveProcedure("wglCreateContextAttribsARB"));
    if(!s.create){error="Host driver does not expose WGL_ARB_create_context";return false;}
    s.monitorX=s.monitorY=0;
    if(const auto window=WindowFromDC(s.hostDc)) {
        MONITORINFO info{};info.cbSize=sizeof(info);
        if(GetMonitorInfoA(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&info)) {
            s.monitorX=info.rcMonitor.left;s.monitorY=info.rcMonitor.top;
        }
    }
    if(!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
            reinterpret_cast<LPCSTR>(&acquireWindowClass),&s.module)) {
        error=platformError("Locate compute module");return false;
    }
#else
    if(s.child!=EGL_NO_CONTEXT||s.childSurface!=EGL_NO_SURFACE){error="Cannot capture a new host before compute context cleanup";return false;}
    s.display=eglGetCurrentDisplay();s.host=eglGetCurrentContext();
    s.hostDraw=eglGetCurrentSurface(EGL_DRAW);s.hostRead=eglGetCurrentSurface(EGL_READ);
    if(s.display==EGL_NO_DISPLAY||s.host==EGL_NO_CONTEXT){error="No valid current EGL host context";return false;}
    EGLint format=0;
    if(!eglQueryContext(s.display,s.host,EGL_CONFIG_ID,&format)) {error=platformError("Query EGL host config");return false;}
    s.format=format;
    EGLint count=0;
    if(!eglGetConfigs(s.display,nullptr,0,&count)||count<1) {error=platformError("Enumerate EGL host configs");return false;}
    std::vector<EGLConfig> configs(static_cast<std::size_t>(count));
    if(!eglGetConfigs(s.display,configs.data(),count,&count)) {error=platformError("Read EGL host configs");return false;}
    s.config={};
    for(EGLint i=0;i<count;++i) {
        EGLint id=0;if(eglGetConfigAttrib(s.display,configs[std::size_t(i)],EGL_CONFIG_ID,&id)&&id==format){s.config=configs[std::size_t(i)];break;}
    }
    if(!s.config){error="EGL host config was not found";return false;}
    EGLint surfaceTypes=0;
    if(!eglGetConfigAttrib(s.display,s.config,EGL_SURFACE_TYPE,&surfaceTypes)||!(surfaceTypes&EGL_PBUFFER_BIT)) {
        error="EGL host config does not support the private pbuffer drawable";return false;
    }
#endif
    return true;
}

bool SharedComputeContext::creationPending() const noexcept {
    return impl_->pending.load(std::memory_order_acquire);
}

void SharedComputeContext::cancelCreation() noexcept {
    auto& s=*impl_;
    // Latch cancellation even if the worker is still constructing its window.
    std::lock_guard<std::mutex> lock(s.handoff);
    s.cancelled=true;
    s.pending.store(false,std::memory_order_release);
    s.completed.notify_one();
}

bool SharedComputeContext::serviceHostCreation() noexcept {
    if(!creationPending())return false;
    auto& s=*impl_;
    std::unique_lock<std::mutex> lock(s.handoff,std::try_to_lock);
    if(!lock || !s.pending.load(std::memory_order_relaxed))return false;
    s.result=Impl::Result::WrongHost;
    if(matchesHost()) {
#if defined(_WIN32)
        const int attributes[]{WglMajor,4,WglMinor,3,WglProfileMask,WglCoreProfile,0};
        SetLastError(0);
        s.child=s.create(s.childDc,s.host,attributes);
        if(!s.child)s.driverError=GetLastError();
        const bool created=s.child!=nullptr;
#else
        const EGLint attributes[]{EGL_CONTEXT_MAJOR_VERSION_KHR,4,EGL_CONTEXT_MINOR_VERSION_KHR,3,
            EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR,EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT_KHR,EGL_NONE};
        s.child=eglCreateContext(s.display,s.config,s.host,attributes);
        if(s.child==EGL_NO_CONTEXT)s.driverError=eglGetError();
        const bool created=s.child!=EGL_NO_CONTEXT;
#endif
        s.result=!matchesHost()?Impl::Result::BindingChanged:
                 created?Impl::Result::Created:Impl::Result::DriverError;
    }
    s.pending.store(false,std::memory_order_release);
    s.completed.notify_one();
    return true;
}

bool SharedComputeContext::createChild(std::string& error) {
    auto& s=*impl_;error.clear();
    try {
#if defined(_WIN32)
        if(!s.host||!s.hostDc||!s.create)throw std::runtime_error("Host WGL identity was not captured");
        if(s.child||s.childWindow||s.childDc)throw std::runtime_error("Private WGL context already exists");
        acquireWindowClass(s.module);s.classAcquired=true;
        s.childWindow=CreateWindowExA(0,WindowClass,"ISO DataMosh compute",WS_POPUP,
            s.monitorX,s.monitorY,1,1,nullptr,nullptr,s.module,nullptr);
        if(!s.childWindow)throw std::runtime_error(platformError("CreateWindow(private compute drawable)"));
        s.childDc=GetDC(s.childWindow);if(!s.childDc)throw std::runtime_error(platformError("GetDC(private compute drawable)"));
        PIXELFORMATDESCRIPTOR format{};
        if(!DescribePixelFormat(s.childDc,s.format,sizeof(format),&format))
            throw std::runtime_error(platformError("DescribePixelFormat(shared implementation)"));
        if(!compatiblePixelFormat(s.hostFormat,format))
            throw std::runtime_error("Private drawable pixel format differs from host; sharing rejected");
        if(!SetPixelFormat(s.childDc,s.format,&format))throw std::runtime_error(platformError("SetPixelFormat(private compute drawable)"));
#else
        if(s.display==EGL_NO_DISPLAY||s.host==EGL_NO_CONTEXT||!s.config)
            throw std::runtime_error("Host EGL identity was not captured");
        if(s.child!=EGL_NO_CONTEXT||s.childSurface!=EGL_NO_SURFACE)throw std::runtime_error("Private EGL context already exists");
        if(!eglBindAPI(EGL_OPENGL_API))throw std::runtime_error(platformError("Bind worker OpenGL API"));
        const EGLint dimensions[]{EGL_WIDTH,1,EGL_HEIGHT,1,EGL_NONE};
        s.childSurface=eglCreatePbufferSurface(s.display,s.config,dimensions);
        if(s.childSurface==EGL_NO_SURFACE)throw std::runtime_error(platformError("Create worker EGL pbuffer"));
#endif
        {
            std::unique_lock<std::mutex> lock(s.handoff);
            if(!s.cancelled) {
                s.pending.store(true,std::memory_order_release);
                s.completed.wait(lock,[&]{return !s.pending.load(std::memory_order_relaxed);});
            }
            if(s.cancelled)throw std::runtime_error("Private context creation cancelled during teardown");
            if(s.result==Impl::Result::WrongHost)
                throw std::runtime_error("Cannot create shared child on a different host context or drawable");
            if(s.result==Impl::Result::BindingChanged)
                throw std::runtime_error("Host binding changed during shared context creation");
            if(s.result==Impl::Result::DriverError) {
#if defined(_WIN32)
                throw std::runtime_error("wglCreateContextAttribsARB(4.3 core, host share) (Win32 "+
                                         std::to_string(s.driverError)+")");
#else
                throw std::runtime_error("Create shared EGL context (EGL "+std::to_string(s.driverError)+")");
#endif
            }
        }
        // Only this worker activates the child, outside the handoff lock.
#if defined(_WIN32)
        if(!wglMakeCurrent(s.childDc,s.child))throw std::runtime_error(platformError("wglMakeCurrent(private compute context)"));
#else
        if(!eglMakeCurrent(s.display,s.childSurface,s.childSurface,s.child))
            throw std::runtime_error(platformError("Make worker EGL context current"));
#endif
        return true;
    }catch(const std::exception& failure){error=failure.what();destroyChild();return false;}
}

bool SharedComputeContext::matchesHost() const noexcept {
    const auto& s=*impl_;
#if defined(_WIN32)
    return s.host&&wglGetCurrentContext()==s.host&&wglGetCurrentDC()==s.hostDc&&GetPixelFormat(s.hostDc)==s.format;
#else
    return s.host!=EGL_NO_CONTEXT&&eglGetCurrentDisplay()==s.display&&eglGetCurrentContext()==s.host&&
        eglGetCurrentSurface(EGL_DRAW)==s.hostDraw&&eglGetCurrentSurface(EGL_READ)==s.hostRead;
#endif
}
bool SharedComputeContext::childCurrent() const noexcept {
    const auto& s=*impl_;
#if defined(_WIN32)
    return s.child&&wglGetCurrentContext()==s.child&&wglGetCurrentDC()==s.childDc;
#else
    return s.child!=EGL_NO_CONTEXT&&eglGetCurrentDisplay()==s.display&&eglGetCurrentContext()==s.child;
#endif
}
bool SharedComputeContext::makeChildCurrent(std::string& error) noexcept {
    try {
        auto& s=*impl_;error.clear();
        if(childCurrent())return true;
#if defined(_WIN32)
        if(!s.child||!s.childDc){error="Private WGL context is unavailable during teardown";return false;}
        if(!wglMakeCurrent(s.childDc,s.child)) {error=platformError("Restore private WGL context for teardown");return false;}
#else
        if(s.display==EGL_NO_DISPLAY||s.child==EGL_NO_CONTEXT||s.childSurface==EGL_NO_SURFACE) {
            error="Private EGL context is unavailable during teardown";return false;
        }
        if(!eglBindAPI(EGL_OPENGL_API)||!eglMakeCurrent(s.display,s.childSurface,s.childSurface,s.child)) {
            error=platformError("Restore private EGL context for teardown");return false;
        }
#endif
        return true;
    }catch(...){return false;}
}
void SharedComputeContext::destroyChild() noexcept {
    auto& s=*impl_;
#if defined(_WIN32)
    if(s.child) {
        if(wglGetCurrentContext()==s.child)wglMakeCurrent(nullptr,nullptr);
        wglDeleteContext(s.child);s.child=nullptr;
    }
    if(s.childDc&&s.childWindow){ReleaseDC(s.childWindow,s.childDc);s.childDc=nullptr;}
    if(s.childWindow){DestroyWindow(s.childWindow);s.childWindow=nullptr;}
    if(s.classAcquired){releaseWindowClass(s.module);s.classAcquired=false;}
#else
    if(s.child!=EGL_NO_CONTEXT) {
        if(eglGetCurrentContext()==s.child)eglMakeCurrent(s.display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
        eglDestroyContext(s.display,s.child);s.child=EGL_NO_CONTEXT;
    }
    if(s.childSurface!=EGL_NO_SURFACE){eglDestroySurface(s.display,s.childSurface);s.childSurface=EGL_NO_SURFACE;}
    // The display belongs to the host; terminating it would break other effects.
#endif
}
void SharedComputeContext::clearHost() noexcept {
    auto& s=*impl_;
#if defined(_WIN32)
    // A context still owned by a running worker cannot relinquish the module.
    // WindowsGpuWorker calls this only after stop() has joined that worker.
    if(s.child||s.childDc||s.childWindow)return;
    const auto module=s.module;s.module=nullptr;
    s.host=nullptr;s.hostDc=nullptr;s.create=nullptr;s.format=0;
    if(module)FreeLibrary(module);
#else
    s.host=EGL_NO_CONTEXT;s.display=EGL_NO_DISPLAY;s.hostDraw=s.hostRead=EGL_NO_SURFACE;s.config={};s.format=0;
#endif
}
int SharedComputeContext::pixelFormat() const noexcept{return impl_->format;}
void* SharedComputeContext::currentContext() noexcept {
#if defined(_WIN32)
    return reinterpret_cast<void*>(wglGetCurrentContext());
#else
    return reinterpret_cast<void*>(eglGetCurrentContext());
#endif
}
void* SharedComputeContext::resolveProcedure(const char* name) noexcept {
#if defined(_WIN32)
    auto address=wglGetProcAddress(name);const auto n=reinterpret_cast<std::uintptr_t>(address);
    if(n<=3||n==static_cast<std::uintptr_t>(-1)) {
        const auto module=GetModuleHandleA("opengl32.dll");address=module?GetProcAddress(module,name):nullptr;
    }
    return reinterpret_cast<void*>(address);
#else
    const auto address=eglGetProcAddress(name);if(address)return reinterpret_cast<void*>(address);
    // A few EGL implementations expose only extensions through eglGetProcAddress.
    static void* glModule=dlopen("libGL.so.1",RTLD_LAZY|RTLD_LOCAL);
    return glModule?dlsym(glModule,name):nullptr;
#endif
}
} // namespace iso::windows
#endif
