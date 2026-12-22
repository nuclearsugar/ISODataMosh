#include "GpuCodecEngine.hpp"
#include "ProcessingGeometry.hpp"
#include "GpuScheduler.hpp"
#include "ComputeAPI.hpp"
#if defined(ISO_GPU_TEST_ACCESS)
#include "regression/GpuCodecTestAccess.hpp"
#include <cstring>
#endif
#if defined(ISO_METAL_CODECS)
#include "metal/MetalDevice.hpp"
#endif
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <stdexcept>
#if !defined(_WIN32) && !defined(__APPLE__)
#include <dlfcn.h>
#endif

#if defined(ISO_GPU_CODECS)
#include "GpuMotionController.hpp"
#include "GpuRefreshAnalysis.hpp"
#include "windows/Candidates.hpp"
#include "mpeg4/include/mp4gpu.h"
#include "mpeg4/include/mp4gpu_private.hpp"
#include "mpeg2/LiveMpeg2Pipeline.hpp"
#endif

namespace iso {
const char* gpuSupportLabel(GpuSupport status) noexcept {
    switch (status) {
    #if defined(ISO_METAL_CODECS)
    case GpuSupport::Ready: return "GPU engine active (Metal)";
#else
    case GpuSupport::Ready: return "GPU engine active (OpenGL)";
#endif
    case GpuSupport::Compatibility: return "CPU engine active";
    case GpuSupport::Mods: return "Fallback to CPU: Unsupported Mod";
    case GpuSupport::CutDetection: return "Fallback to CPU: Detect Cut";
    case GpuSupport::BlockRefresh: return "Fallback to CPU: Blocks refresh";
    case GpuSupport::SliceRefresh: return "Fallback to CPU: Slice refresh";
    case GpuSupport::MotionRefresh: return "Fallback to CPU: Detect Motion";
    case GpuSupport::RefreshMask: return "Fallback to CPU: Mask Refresh";
    case GpuSupport::FreezeAll: return "Fallback to CPU: Freeze All";
    case GpuSupport::MotionLooper: return "Fallback to CPU: Motion Looper";
    #if defined(ISO_METAL_CODECS)
    case GpuSupport::UnsupportedContext: return "Fallback to CPU: Metal unavailable";
#else
    case GpuSupport::UnsupportedContext: return "Fallback to CPU: OpenGL 4.3 required";
#endif
    case GpuSupport::Failed: return gpuFailureLabel(GpuFailure::Unknown);
    case GpuSupport::ResetRequired: return "Fallback to CPU: Reset Mosh to enable GPU";
    }
    return "GPU status error";
}

GpuSupport gpuSupport(const Parameters& p) noexcept {
#if defined(ISO_GPU_CODECS)
    if (!GpuMotionController::supports(p)) return GpuSupport::Mods;
#else
    (void)p;
#endif
    return GpuSupport::Ready;
}

#if defined(ISO_GPU_CODECS)
namespace {
void* resolveGL(const char* name, void*) {
#if defined(ISO_METAL_CODECS)
    return metal::resolve(name);
#elif defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
    return windows::resolveComputeFunction(name);
#else
    using Resolver = void* (*)(const unsigned char*);
    auto resolver = reinterpret_cast<Resolver>(dlsym(RTLD_DEFAULT, "glXGetProcAddressARB"));
    void* address = resolver ? resolver(reinterpret_cast<const unsigned char*>(name)) : nullptr;
    return address ? address : dlsym(RTLD_DEFAULT, name);
#endif
}
int quantizer(CodecDetail detail) {
    return detail == CodecDetail::Low ? 16 : detail == CodecDetail::Medium ? 8 : 4;
}
int motionRange(MotionQuality quality) {
    return quality == MotionQuality::Fast ? 16 : quality == MotionQuality::Balanced ? 64 : 0;
}
#if defined(ISO_METAL_CODECS)
class RetiringModCompiler final : public GpuModCompiler {
public:
    void setDemand(const std::vector<GpuModProgramRequest>&)override{}
    void poll()override{}
    GpuModProgramView lookup(int)const override{return {GpuModProgramState::Failed,0,"Previous graphics compiler is still retiring"};}
    void suspend()noexcept override{}
};
#endif
}

struct GpuCodecEngine::Impl {
#if defined(ISO_METAL_CODECS)
    metal::Device metal; // First member: outlives every scheduler resource.
#endif
    mp4gpu_context* mpeg4 = nullptr;
    std::unique_ptr<ffglitch_shader::LiveMpeg2Pipeline> mpeg2;
    GpuMotionController motion;
    GpuRefreshAnalysis refreshAnalysis;
    GLuint output = 0;
    int width = 0, height = 0;
    Codec codec = Codec::MPEG4;
    MotionQuality quality = MotionQuality::Full;
    CodecDetail detail = CodecDetail::Full;
    Parameters current;
    bool active = false, initialized = false, clean = true;
    bool bloomActive = false, activeBeforeBloom = false, needsBloomSeed = true;
    bool didReset = false, handoffEligible = false;
    Behavior behavior = Behavior::Continuous;
    std::uint64_t trigger = 0, reset = 0, frame = 0, slicePress = 0;
    std::uint64_t codecFrame = 0; // Native fallback time resets with codec resources.
    std::uint64_t freezeToken = 0, captureToken = 0, playbackToken = 0;
    double previousTime = 0, currentTime = 0, lastRefresh = 0, dt = 1.0/30.0;
    std::string callbackError;
    int epzsLanesOverride = 0;
    ISOGpuSchedulerInfo scheduler{};
    GLuint schedulerGuardBuffer = 0;
    std::uint64_t schedulerGuardByteOffset = 0;

    ~Impl() {
#if defined(ISO_METAL_CODECS)
        metal::Scope scope(metal);
#endif
        release();
    }
    void releaseCodec() noexcept {
        if (mpeg4) mp4gpu_destroy(mpeg4);
        mpeg4 = nullptr;
        mpeg2.reset();
        refreshAnalysis.releaseGL();
        if (output) glDeleteTextures(1, &output);
        output = 0;
        initialized = false;
        scheduler = {};
        schedulerGuardBuffer = 0;
        schedulerGuardByteOffset = 0;
    }
    void release() noexcept {releaseCodec();motion.releaseGL();}
    static void analyzeSource(void* opaque,std::uint32_t source,int codedWidth,int codedHeight) {
        auto& s=*static_cast<Impl*>(opaque);
        (void)s.refreshAnalysis.analyze(source,codedWidth,codedHeight,s.callbackError);
    }
    static void feedback4(void* opaque,std::uint32_t source,std::uint32_t decoded,
                          std::uint32_t records,int codedWidth,int codedHeight) {
        auto& s=*static_cast<Impl*>(opaque);
        if(!s.callbackError.empty())return;
        (void)s.refreshAnalysis.refreshStale(source,decoded,records,416,6,
                                            codedWidth,codedHeight,s.callbackError);
    }
    static void feedback2(void* opaque,std::uint32_t source,std::uint32_t decoded,
                          std::uint32_t metadata,int codedWidth,int codedHeight) {
        auto& s=*static_cast<Impl*>(opaque);
        if(!s.callbackError.empty())return;
        (void)s.refreshAnalysis.refreshStale(source,decoded,metadata,4,0,
                                            codedWidth,codedHeight,s.callbackError);
    }
    static void edit4(void* opaque, const mp4gpu_motion_frame* view) {
        auto& s = *static_cast<Impl*>(opaque);
        if (!view || !s.callbackError.empty()) return;
        GpuMotionView v;
        v.codec = Codec::MPEG4;
        v.sourceBuffer = view->records_buffer;
        v.metadataBuffer = view->records_buffer;
        v.destinationBuffer = view->vectors_buffer;
        v.width = s.width; v.height = s.height;
        v.codedWidth = (s.width + 15) & ~15; v.codedHeight = (s.height + 15) & ~15;
        v.fcode = view->f_code; v.intra = view->intra != 0;
        v.active=s.active;v.changeMotion=s.active&&!s.clean;v.resetLoop=s.didReset;
        v.analysisControlBuffer=s.refreshAnalysis.controlBuffer();
        v.handoffEligible=s.handoffEligible&&!v.intra;v.timestampSeconds=s.currentTime;
        (void)s.motion.process(v, s.current, s.dt, s.callbackError);
    }
    static void edit2(void* opaque, std::uint32_t source, std::uint32_t metadata,
                      std::uint32_t, std::uint32_t destination,
                      int codedWidth, int codedHeight, bool intra) {
        auto& s = *static_cast<Impl*>(opaque);
        if (!s.callbackError.empty()) return;
        GpuMotionView v;
        v.codec = Codec::MPEG2;
        v.sourceBuffer = source; v.metadataBuffer = metadata; v.destinationBuffer = destination;
        v.width = s.width; v.height = s.height;
        v.codedWidth = codedWidth; v.codedHeight = codedHeight;
        v.fcode = 5; v.intra = intra;
        v.active=s.active;v.changeMotion=s.active&&!s.clean;v.resetLoop=s.didReset;
        v.analysisControlBuffer=s.refreshAnalysis.controlBuffer();
        v.handoffEligible=s.handoffEligible&&!v.intra;v.timestampSeconds=s.currentTime;
        (void)s.motion.process(v, s.current, s.dt, s.callbackError);
    }

    void create(int w, int h, const Parameters& p, bool nativeTransform,bool preserveLooper) {
        releaseCodec();motion.restart(preserveLooper);
        codecFrame=0;
        width = w; height = h; codec = p.codec; quality = p.motionQuality; detail = p.codecDetail;
        if (!motion.initialize(callbackError)) throw std::runtime_error(callbackError);
        if (!refreshAnalysis.initialize(w,h,callbackError)) throw std::runtime_error(callbackError);
        if (codec == Codec::MPEG4) {
            mp4gpu_config config; mp4gpu_default_config(&config);
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
            // The codec keeps its own table; resolve it on the same owning
            // context as refresh, motion and Mods, with no global GLEW writes.
            config.get_proc_address = &resolveGL;
#endif
            config.width = w; config.height = h;
            config.native_fdct = nativeTransform ? 1 : 0;
            config.native_idct = nativeTransform ? 1 : 0;
            config.native_sad = nativeTransform ? 1 : 0;
            config.native_quantizer = nativeTransform ? 1 : 0;
            config.native_mc = nativeTransform ? 1 : 0;
            config.epzs_lanes = epzsLanesOverride ? epzsLanesOverride : 32;
            char error[2048]{};
            mpeg4 = mp4gpu_create_production(&config, error, sizeof(error));
            if (!mpeg4) throw std::runtime_error(error);
            mp4gpu_trust_vector_editor(mpeg4,&Impl::edit4,this);
        } else {
            ffglitch_shader::Config config;
            config.qscale = quantizer(p.codecDetail);
            config.motionRange = motionRange(p.motionQuality);
            config.halfpel = p.motionQuality != MotionQuality::Fast;
            config.isoCallbackPredictors = true;
            config.epzsLanes = epzsLanesOverride ? epzsLanesOverride : 32;
            config.nativeFdct = nativeTransform;
            config.nativeQuantizer = nativeTransform;
            config.nativeIdct = nativeTransform;
            config.nativeSad = nativeTransform;
            mpeg2 = std::make_unique<ffglitch_shader::LiveMpeg2Pipeline>(&resolveGL, nullptr, "", w, h, config,
                ffglitch_shader::ProductionProfile::OpaquePlugin);
            // The MPEG-2 host accepts a caller-owned opaque destination.
            GLint active = 0, texture = 0, unpack = 0;
            glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
            glActiveTexture(GL_TEXTURE0);
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
            glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpack);
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
            glGenTextures(1, &output);
            glBindTexture(GL_TEXTURE_2D, output);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            GLint actual = 0; glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &actual);
            glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(texture));
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, static_cast<GLuint>(unpack));
            glActiveTexture(static_cast<GLenum>(active));
            if (!output || actual != w) throw std::runtime_error("GPU output texture allocation failed");
        }
        initialized = true;
    }
};

GpuCodecEngine::GpuCodecEngine(bool nativeTransform) : nativeTransform_(nativeTransform) {}
GpuCodecEngine::~GpuCodecEngine() { releaseGL(); }
void GpuCodecEngine::setModCompiler(std::shared_ptr<GpuModCompiler> compiler) {
    if(modCompiler_==compiler)return;
    releaseGL();modCompiler_=std::move(compiler);
}
void GpuCodecEngine::setModPreparationEnabled(bool enabled) noexcept {
    modPreparationEnabled_=enabled;
    if(!enabled&&modCompiler_)modCompiler_->suspend();
}
GpuModDelivery GpuCodecEngine::modStatus() const noexcept {return impl_?impl_->motion.modStatus():GpuModDelivery{};}
std::vector<std::string> GpuCodecEngine::takeModDiagnostics(){return impl_?impl_->motion.takeModDiagnostics():std::vector<std::string>{};}
bool GpuCodecEngine::contextSupported() noexcept {
#if defined(ISO_METAL_CODECS)
    return metal::Device::contextSupported();
#else
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major); glGetIntegerv(GL_MINOR_VERSION, &minor);
    return (major > 4 || (major == 4 && minor >= 3)) && glDispatchCompute && glMemoryBarrier;
#endif
}

bool GpuCodecEngine::supportsCurrentContext() const noexcept {
#if defined(ISO_METAL_CODECS)
    if(impl_) {
        metal::Scope backendScope(impl_->metal);
        return metal::Device::contextSupported();
    }
#endif
    return contextSupported();
}

bool GpuCodecEngine::process(std::uint32_t input, int w, int h, const Parameters& p,
                            double now, std::uint64_t trigger, std::uint64_t reset,
                            bool triggerAfterReset, GpuCodecResult& result, std::string& error, int initialActive,
                            const CodecControlState* initialControlState,
                            std::uint32_t destinationTexture) {
    lastFailure_ = GpuFailure::Unknown;
    auto stage = GpuFailure::Initialization;
    result = {};
    if (const char* invalidSize = exactWorkingSizeError(w, h, p.codec)) { error = invalidSize; return false; }
    if (gpuSupport(p) != GpuSupport::Ready) { error = gpuSupportLabel(gpuSupport(p)); return false; }
    if (!supportsCurrentContext()) { error = gpuSupportLabel(GpuSupport::UnsupportedContext); return false; }
    GpuOptimizationLog::Scope logging(optimizationLog_);
    const auto releaseOnFailure=[this,input] {
#if defined(__APPLE__) && defined(ISO_METAL_CODECS)
        // Input zero denotes a staged IOSurface. Its owner must poll the
        // command and GL retirement fence before destroying the device.
        if(!input)return;
#else
        (void)input;
#endif
        releaseGL();
    };
#if defined(ISO_METAL_CODECS)
    optimizationLog_.initialize("Metal", int(p.codec));
#else
    optimizationLog_.initialize("OpenGL", int(p.codec));
#endif
    try {
        if (!impl_) {
            const int requestedLanes=epzsLaneOverride(std::getenv("ISO_DATAMOSH_EPZS_LANES"));
            impl_ = std::make_unique<Impl>();
            impl_->epzsLanesOverride=requestedLanes;
        }
        auto& s = *impl_;
#if defined(ISO_METAL_CODECS)
        metal::Scope backendScope(s.metal);
        const auto hostInput = input;
#if defined(__APPLE__)
        s.metal.traceFrame(s.frame+1);
        if(s.metal.parityReplay())now=double(s.frame)/60.0;
#endif
        stage = GpuFailure::Transfer;
        input = s.metal.beginFrame(input, w, h);
        stage = GpuFailure::Initialization;
#if defined(__APPLE__)
        if(deferredModRetirement_)modRetirement_.retire(deferredModRetirement_);
        if(!modCompiler_||modCompilerUnavailable_){
            if(!deferredModRetirement_&&modRetirement_.canAdmit()){
                modCompiler_=metal::createMetalModCompiler(s.metal);modCompilerUnavailable_=false;
            }else if(!modCompiler_){
                modCompiler_=std::make_shared<RetiringModCompiler>();modCompilerUnavailable_=true;
            }
        }
#endif
#endif
        s.motion.setModCompiler(modCompiler_);
        const bool formatFresh = !s.initialized || w != s.width || h != s.height;
        const bool profileFresh = s.codec != p.codec || s.quality != p.motionQuality || s.detail != p.codecDetail;
        const bool fresh = formatFresh || profileFresh;
        const bool codecChanged=s.codec!=p.codec;
        const auto* handoff=formatFresh&&initialControlState&&initialControlState->valid?initialControlState:nullptr;
        const bool controlFormatFresh=handoff?(handoff->width!=w||handoff->height!=h):formatFresh;
        const bool controlProfileFresh=handoff?(handoff->codec!=p.codec||handoff->motionQuality!=p.motionQuality||handoff->codecDetail!=p.codecDetail):profileFresh;
        const bool controlCodecChanged=handoff?handoff->codec!=p.codec:codecChanged;
        const bool controlFresh=controlFormatFresh||controlProfileFresh;
        if(handoff){
            s.active=handoff->active;s.bloomActive=handoff->freezeActive;s.activeBeforeBloom=handoff->activeBeforeFreeze;
            s.behavior=handoff->behavior;s.trigger=handoff->triggerSerial;s.reset=handoff->resetSerial;
            s.freezeToken=handoff->freezeAllState;s.captureToken=handoff->captureLoopState;
            s.playbackToken=handoff->playbackLoopState;s.slicePress=handoff->slicePressSerial;
        }
        const bool previousActive=s.active,wasBloom=s.bloomActive,wasActiveBeforeBloom=s.activeBeforeBloom;
        if(fresh)s.create(w,h,p,nativeTransform_,codecChanged&&!formatFresh);
        stage = GpuFailure::Processing;
        const bool legacyHandoff=formatFresh&&initialActive>=0&&!handoff;
        bool triggered=trigger!=s.trigger;
        const bool didReset=!legacyHandoff&&reset!=s.reset;
        if(legacyHandoff)triggered=false;
        if(!std::isfinite(now))now=static_cast<double>(s.codecFrame)/60.0;
        s.currentTime=now;
        s.dt=fresh?1.0/30.0:std::clamp(now-s.previousTime,1.0/240.0,.25);
        if(!fresh&&s.bloomActive)s.lastRefresh+=std::max(0.0,now-s.previousTime);
        bool clean=fresh;
        if(controlFresh||s.behavior!=p.behavior){
            s.active=!controlFormatFresh&&controlProfileFresh&&s.behavior==p.behavior
                ? (controlCodecChanged&&wasBloom?wasActiveBeforeBloom:previousActive)
                : p.behavior==Behavior::Continuous;
            s.bloomActive=false;clean=true;
        }
        if(legacyHandoff)s.active=initialActive!=0;
        const bool freezeChanged=p.freezeAllState!=s.freezeToken;
        const bool held=(p.freezeAllState&1u)!=0;s.freezeToken=p.freezeAllState;
        if(triggered&&!didReset){s.active=true;s.bloomActive=false;s.needsBloomSeed=true;}
        if((freezeChanged||(!controlFormatFresh&&controlCodecChanged&&held&&wasBloom&&!triggered))&&!didReset){
            if(held){if(!s.bloomActive)s.activeBeforeBloom=s.active;s.active=true;s.bloomActive=true;}
            else if(s.bloomActive){s.bloomActive=false;s.active=s.activeBeforeBloom;if(!s.active)clean=true;}
            s.needsBloomSeed=true;
        }
        const bool loopPressed=iso_mosh_loop_press(p.mosh.captureLoopState)!=iso_mosh_loop_press(s.captureToken);
        s.captureToken=p.mosh.captureLoopState;
        const bool playbackChanged=p.mosh.playbackLoopState!=s.playbackToken;
        s.playbackToken=p.mosh.playbackLoopState;
        bool startPlayback=false;
        if(playbackChanged&&(s.playbackToken&1u)&&!didReset&&(!s.active||s.bloomActive)){
            // A Play edge must distinguish an empty take while idle, and also
            // cancels a Freeze hold only if a take exists. This is a rare scalar
            // control query (4 bytes), never a pixel/vector readback per frame.
            const int recorded=s.motion.recordedCountForControlEvent(error);
            if(recorded<0)throw std::runtime_error(error);
            startPlayback=recorded>0;
        }
        if((loopPressed||startPlayback)&&!didReset){s.active=true;s.bloomActive=false;s.needsBloomSeed=true;}
        if(didReset){clean=true;s.active=triggerAfterReset||p.behavior==Behavior::Continuous;s.bloomActive=false;}
        if(p.resetCrossfade&&s.bloomActive){s.bloomActive=false;s.needsBloomSeed=true;}
        const float refresh=std::isfinite(p.refreshInterval)?std::clamp(p.refreshInterval,0.f,120.f):0;
        if(!p.resetCrossfade&&s.active&&!s.bloomActive&&refresh>0&&now-s.lastRefresh>=refresh)clean=true;
        if(clean){s.motion.reset();s.needsBloomSeed=true;s.lastRefresh=now;}
        s.current=s.motion.resolveMods(p,(w+15)/16,(h+15)/16,reset,modPreparationEnabled_,modIntentValidator_);s.clean=clean;s.didReset=didReset;
        s.handoffEligible=s.active&&!clean&&!s.bloomActive&&now>=s.previousTime;
        const bool captureReplay=s.bloomActive&&!clean&&s.needsBloomSeed;
        const bool useReplay=s.bloomActive&&!clean&&!s.needsBloomSeed;
        // A clean intra reference still receives Texture Detail while active.
        // The codec's intra path itself excludes inter residual scaling.
        const auto& m = s.active ? p.mosh : iso_mosh_controls_defaults();
        s.callbackError.clear();
        const auto slicePress=p.sliceTriggerState>>1;
        const bool newSlicePress=slicePress!=s.slicePress && slicePress!=0;
        s.slicePress=slicePress;
        if(!s.refreshAnalysis.prepare(p,now,s.previousTime,s.dt,s.active,clean,s.bloomActive,didReset,
                                      newSlicePress,s.callbackError))
            throw std::runtime_error(s.callbackError);
        s.scheduler = {};
        s.scheduler.struct_size = sizeof(s.scheduler);
        s.scheduler.abi_version = ISO_GPU_DIAGNOSTICS_ABI_VERSION;
        s.scheduler.codec = p.codec == Codec::MPEG2 ? 1 : 0;
        s.scheduler.guard_known = 1;
        s.schedulerGuardBuffer = 0;
        s.schedulerGuardByteOffset = 0;
        const bool staleEnabled=std::isfinite(p.staleThreshold) && p.staleThreshold>0 && s.active && !s.bloomActive;
        // Destinations are frame-local borrows. Codec history and private output
        // allocations remain owned by the codec; inactive delivery retains the
        // existing captured-input path and worker copy.
        std::uint32_t displayTarget=s.active?destinationTexture:0;
#if defined(ISO_METAL_CODECS)
        if(s.active)displayTarget=s.metal.outputTarget();
#endif
        if (p.codec == Codec::MPEG4) {
            mp4gpu_input source; mp4gpu_default_input(&source);
            source.texture = input; source.width = w; source.height = h;
            source.premultiplied = 0;
            source.hardware_width = w; source.hardware_height = h; source.max_u = source.max_v = 1;
            mp4gpu_controls c; mp4gpu_default_controls(&c);
            c.qscale = quantizer(p.codecDetail); c.f_code = 6;
            c.search_mode = 4; c.me_range = motionRange(p.motionQuality);
            c.half_pixel = p.motionQuality != MotionQuality::Fast; c.epzs_predictors = 1;
            c.refresh = clean; c.source_alpha = 0; c.mosh_amount = 1;
            c.residual_amount = m.residualAmount; c.luma_residual = m.lumaResidual;
            c.color_residual = m.colorResidual; c.ac_gain = m.acAmount;
            c.passes = clean || !s.active ? 1 : p.passes;
            c.motion_callback = &Impl::edit4; c.motion_user = &s;
            c.source_callback = &Impl::analyzeSource; c.source_user = &s;
            c.iso_control_buffer = s.refreshAnalysis.controlBuffer();
            if(mp4gpu_set_feedback_callback(s.mpeg4,staleEnabled?&Impl::feedback4:nullptr,&s)!=MP4GPU_OK)
                throw std::runtime_error(mp4gpu_last_error(s.mpeg4));
            c.replay_mode=captureReplay?MP4GPU_REPLAY_CAPTURE:useReplay?MP4GPU_REPLAY_REPLAY:MP4GPU_REPLAY_CLEAR;
            mp4gpu_frame out{}; out.struct_size = sizeof(out);
            if (mp4gpu_process_to_texture(s.mpeg4, &source, &c, &out, displayTarget, s.active) != MP4GPU_OK)
                throw std::runtime_error(mp4gpu_last_error(s.mpeg4));
            result.texture = out.texture;
            mp4gpu_scheduler_info scheduling{};scheduling.struct_size=sizeof(scheduling);
            if(mp4gpu_get_scheduler_info(s.mpeg4,&scheduling)!=MP4GPU_OK)
                throw std::runtime_error("MPEG-4 scheduler metadata is unavailable");
            s.scheduler.submitted_schedule=scheduling.mode;
            s.scheduler.lanes=std::uint32_t(scheduling.lanes);
            s.scheduler.search_workgroups=std::uint32_t(scheduling.search_workgroups);
            s.scheduler.dispatches=std::uint32_t(scheduling.dispatches);
            s.scheduler.intra=std::uint32_t(scheduling.intra!=0);
            s.schedulerGuardBuffer=scheduling.guard_buffer;
            s.schedulerGuardByteOffset=scheduling.guard_byte_offset;
            if(scheduling.mode==ISO_GPU_SCHEDULE_INDEPENDENT_GUARDED)
                s.scheduler.guard_known=0;
            if(captureReplay&&out.replay_valid)s.needsBloomSeed=false;
        } else {
            ffglitch_shader::Parameters c;
            c.residualAmount = m.residualAmount; c.lumaResidual = m.lumaResidual;
            c.colorResidual = m.colorResidual; c.acGain = m.acAmount;
            c.passes = clean || !s.active ? 1 : p.passes;
            ffglitch_shader::FrameOptions options;
            options.forceIntra = clean; options.editMotion = &Impl::edit2; options.editMotionUser = &s;
            options.opaqueOutput = true;
            options.analyzeSource = &Impl::analyzeSource; options.analyzeSourceUser = &s;
            options.isoControlBuffer = s.refreshAnalysis.controlBuffer();
            options.editFeedback=staleEnabled?&Impl::feedback2:nullptr;options.editFeedbackUser=&s;
            options.replayMode=captureReplay?ffglitch_shader::ReplayMode::Capture:
                useReplay?ffglitch_shader::ReplayMode::Replay:ffglitch_shader::ReplayMode::Clear;
            const auto diagnostic=s.mpeg2->processTexture(input, displayTarget?displayTarget:s.output, c, options, s.active);
            s.scheduler.submitted_schedule=diagnostic.intra?ISO_GPU_SCHEDULE_INTRA:
                diagnostic.parallelEpzsScheduled?ISO_GPU_SCHEDULE_INDEPENDENT_GUARDED:ISO_GPU_SCHEDULE_RASTER;
            s.scheduler.lanes=std::uint32_t(diagnostic.epzsLanes);
            s.scheduler.search_workgroups=std::uint32_t(diagnostic.epzsSearchWorkgroups);
            s.scheduler.dispatches=std::uint32_t(diagnostic.epzsDispatches);
            s.scheduler.intra=diagnostic.intra?1u:0u;
            if(diagnostic.parallelEpzsScheduled) {
                const auto view=s.mpeg2->diagnosticBuffer("epzs_state");
                const std::uint64_t count=std::uint64_t(diagnostic.codedWidth/16)*(diagnostic.codedHeight/16);
                s.schedulerGuardBuffer=view.name;
                s.schedulerGuardByteOffset=(194+2*count)*4;
                s.scheduler.guard_known=0;
            }
            if(captureReplay&&diagnostic.replayValid)s.needsBloomSeed=false;
            result.texture = displayTarget?displayTarget:s.output;
        }
        if (!s.callbackError.empty()) throw std::runtime_error(s.callbackError);
        s.behavior = p.behavior; s.trigger = trigger; s.reset = reset;
        s.previousTime = now; ++s.frame; ++s.codecFrame;
        result.active = s.active; result.clean = clean; result.frame = s.frame;
        result.mods=s.motion.modStatus();
        s.scheduler.frame_id=s.frame;
        result.scheduler=s.scheduler;
        auto& control=result.controlState;control.valid=true;
        control.active=s.active;control.freezeActive=s.bloomActive;control.activeBeforeFreeze=s.activeBeforeBloom;
        control.width=w;control.height=h;control.behavior=s.behavior;control.codec=s.codec;
        control.motionQuality=s.quality;control.codecDetail=s.detail;control.triggerSerial=s.trigger;control.resetSerial=s.reset;
        control.freezeAllState=s.freezeToken;control.captureLoopState=s.captureToken;
        control.playbackLoopState=s.playbackToken;control.slicePressSerial=s.slicePress;
        if (!s.active) result.texture = input;
#if defined(ISO_METAL_CODECS)
        const auto presented = s.metal.finishFrame(result.texture, s.active);
        result.texture = s.active ? presented : hostInput;
#if defined(__APPLE__)
        s.metal.traceCounters(s.schedulerGuardBuffer,s.schedulerGuardByteOffset,p.codec==Codec::MPEG4);
#endif
#endif
        error.clear();
        return true;
    } catch (const GpuFault& e) {
        lastFailure_ = e.reason;
        optimizationLog_.failed(); error = e.what(); releaseOnFailure(); return false;
    } catch (const std::bad_alloc& e) {
        // Host memory pressure is insufficient evidence for a GPU memory error.
        optimizationLog_.failed(); error = e.what(); releaseOnFailure(); return false;
    } catch (const std::exception& e) {
        lastFailure_ = codecFailure(e.what(),stage);
        optimizationLog_.failed(); error = e.what(); releaseOnFailure(); return false;
    } catch (...) {
        optimizationLog_.failed(); error = "Unknown GPU codec error"; releaseOnFailure(); return false;
    }
}
void GpuCodecEngine::releaseGL() noexcept {
    modPreparationEnabled_=false;
    if(modCompiler_)modCompiler_->suspend();
#if defined(ISO_METAL_CODECS)
    auto retiring=std::move(modCompiler_);
    impl_.reset();
    if(modCompilerUnavailable_)retiring.reset(); // This placeholder has no worker.
    modCompilerUnavailable_=false;
    if(deferredModRetirement_)modRetirement_.retire(deferredModRetirement_);
    if(retiring&&!modRetirement_.retire(retiring))deferredModRetirement_=std::move(retiring);
#else
    impl_.reset();
#endif
}
#if defined(__APPLE__) && defined(ISO_METAL_CODECS)
void GpuCodecEngine::stageMetal(std::uint32_t input,int w,int h,Codec codec) {
    GpuOptimizationLog::Scope logging(optimizationLog_);
    optimizationLog_.initialize("Metal",int(codec));
    if(!impl_){
        impl_=std::make_unique<Impl>();
        impl_->epzsLanesOverride=epzsLaneOverride(std::getenv("ISO_DATAMOSH_EPZS_LANES"));
    }
    metal::Scope scope(impl_->metal);
    impl_->metal.stageInput(input,w,h);
}
bool GpuCodecEngine::metalInputReady(){return impl_ && impl_->metal.inputReady();}
bool GpuCodecEngine::metalOutputReady(){return impl_ && impl_->metal.outputReady();}
bool GpuCodecEngine::metalInFlight()const noexcept{return impl_ && impl_->metal.inFlight();}
void GpuCodecEngine::cancelMetalInput() noexcept {if(impl_)impl_->metal.cancelInput();}
bool GpuCodecEngine::receiveMetal(bool publish,std::uint32_t& output){
    return impl_ && impl_->metal.receive(publish,output);
}
void GpuCodecEngine::deliveryInfo(ISOMetalDelivery& r) const noexcept {
    if(impl_)impl_->metal.deliveryInfo(r);
}
#endif
std::uint64_t GpuCodecEngine::allocatedBytes() const noexcept {
    if (!impl_) return 0;
#if defined(ISO_METAL_CODECS)
    return impl_->metal.allocatedBytes();
#else
    const auto codecBytes=impl_->mpeg4?mp4gpu_allocated_bytes(impl_->mpeg4):
        impl_->mpeg2?impl_->mpeg2->allocatedBytes()+std::uint64_t(impl_->width)*impl_->height*4:0;
    return codecBytes+impl_->motion.allocatedBytes()+impl_->refreshAnalysis.allocatedBytes();
#endif
}
std::int32_t GpuCodecEngine::schedulerInfo(ISOGpuSchedulerInfo& output,std::uint32_t flags) noexcept {
    if(output.struct_size!=sizeof(output)||output.abi_version!=ISO_GPU_DIAGNOSTICS_ABI_VERSION||
       output.reserved!=0||(flags&~std::uint32_t(ISO_GPU_DIAGNOSTICS_READ_GUARD)))
        return ISO_GPU_DIAGNOSTICS_INVALID_ARGUMENT;
    if(!impl_||!impl_->scheduler.frame_id)return ISO_GPU_DIAGNOSTICS_NO_FRAME;
    auto& s=*impl_;
    try {
        if((flags&ISO_GPU_DIAGNOSTICS_READ_GUARD)&&!s.scheduler.guard_known) {
            if(!s.schedulerGuardBuffer)return ISO_GPU_DIAGNOSTICS_READBACK_FAILED;
#if defined(ISO_METAL_CODECS)
            // process()'s scope has ended. Select this instance explicitly;
            // never read another instance's virtual buffer bindings/resources.
            metal::Scope backendScope(s.metal);
#endif
            GLint previous=0;glGetIntegerv(GL_COPY_READ_BUFFER_BINDING,&previous);
            std::uint32_t guard=0;
            try {
                glBindBuffer(GL_COPY_READ_BUFFER,s.schedulerGuardBuffer);
                // Make shader writes visible to this explicit buffer read.
                glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
                glGetBufferSubData(GL_COPY_READ_BUFFER,GLintptr(s.schedulerGuardByteOffset),4,&guard);
                glBindBuffer(GL_COPY_READ_BUFFER,GLuint(previous));
            } catch(...) {
                try {glBindBuffer(GL_COPY_READ_BUFFER,GLuint(previous));} catch(...) {}
                throw;
            }
            if(glGetError()!=GL_NO_ERROR)return ISO_GPU_DIAGNOSTICS_READBACK_FAILED;
            s.scheduler.guard_flags=guard;
            s.scheduler.repaired=guard?1u:0u;
            s.scheduler.guard_known=1;
        }
        output=s.scheduler;
        return ISO_GPU_DIAGNOSTICS_OK;
    } catch(...) {return ISO_GPU_DIAGNOSTICS_READBACK_FAILED;}
}

#if defined(ISO_GPU_TEST_ACCESS)
// This implementation is compiled only into the regression access archive.
// The shipped iso_gpu archive has no source-analysis readback path.
regression::GpuRefreshObservation regression::GpuCodecTestAccess::refresh(GpuCodecEngine& engine) {
    if (!engine.impl_ || !engine.impl_->frame) throw std::runtime_error("No GPU analysis frame to observe");
    auto& s = *engine.impl_;
#if defined(ISO_METAL_CODECS)
    metal::Scope backendScope(s.metal);
#endif
    const auto buffer = s.refreshAnalysis.controlBuffer();
    if (!buffer) throw std::runtime_error("No GPU refresh control buffer");
    GLint previous = 0; glGetIntegerv(GL_COPY_READ_BUFFER_BINDING, &previous);
    std::int32_t words[16]{};
    try {
        glBindBuffer(GL_COPY_READ_BUFFER, buffer);
        glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
        glGetBufferSubData(GL_COPY_READ_BUFFER, 0, sizeof(words), words);
        glBindBuffer(GL_COPY_READ_BUFFER, GLuint(previous));
    } catch (...) {
        try { glBindBuffer(GL_COPY_READ_BUFFER, GLuint(previous)); } catch (...) {}
        throw;
    }
    if (glGetError() != GL_NO_ERROR) throw std::runtime_error("GPU analysis observation readback failed");
    for (unsigned index = 0; index < 4; ++index)
        if (words[index] != 0 && words[index] != 1) throw std::runtime_error("Invalid GPU analysis flag");
    GpuRefreshObservation out;
    out.frame = s.frame; out.cutDetected = words[0] != 0; out.suppressMotion = words[1] != 0;
    out.baselineValid = words[2] != 0; out.residualHandoffValid = words[3] != 0;
    std::memcpy(&out.residualGain, words + 14, sizeof(out.residualGain));
    return out;
}
#endif

#else
struct GpuCodecEngine::Impl {};
GpuCodecEngine::GpuCodecEngine(bool nativeTransform) : nativeTransform_(nativeTransform) {}
GpuCodecEngine::~GpuCodecEngine() = default;
void GpuCodecEngine::setModCompiler(std::shared_ptr<GpuModCompiler> c){modCompiler_=std::move(c);}
void GpuCodecEngine::setModPreparationEnabled(bool enabled) noexcept{modPreparationEnabled_=enabled;}
GpuModDelivery GpuCodecEngine::modStatus()const noexcept{return {};}
std::vector<std::string> GpuCodecEngine::takeModDiagnostics(){return {};}
bool GpuCodecEngine::contextSupported() noexcept { return false; }
bool GpuCodecEngine::supportsCurrentContext() const noexcept { return false; }
bool GpuCodecEngine::process(std::uint32_t, int, int, const Parameters&, double,
                            std::uint64_t, std::uint64_t, bool,
                            GpuCodecResult& result, std::string& error, int, const CodecControlState*, std::uint32_t) {
    result = {}; error = "GPU codecs require the Windows/Linux OpenGL 4.3 build"; return false;
}
void GpuCodecEngine::releaseGL() noexcept { impl_.reset(); }
std::uint64_t GpuCodecEngine::allocatedBytes() const noexcept { return 0; }
std::int32_t GpuCodecEngine::schedulerInfo(ISOGpuSchedulerInfo& output,std::uint32_t flags) noexcept {
    if(output.struct_size!=sizeof(output)||output.abi_version!=ISO_GPU_DIAGNOSTICS_ABI_VERSION||
       output.reserved!=0||(flags&~std::uint32_t(ISO_GPU_DIAGNOSTICS_READ_GUARD)))
        return ISO_GPU_DIAGNOSTICS_INVALID_ARGUMENT;
    return ISO_GPU_DIAGNOSTICS_NO_FRAME;
}
#endif
} // namespace iso
