#pragma once

#include "FFGLSDK.h"
#include "EngineFps.hpp"
#include "help/HelpState.hpp"
#include "GLTransferChecks.hpp"
#include "DatamoshTypes.hpp"
#include "TemporalHistory.hpp"
#include "ProcessingGeometry.hpp"
#include "MoshWorker.hpp"
#include "GpuColorPipeline.hpp"
#include "gpu/GpuCodecEngine.hpp"
#include "ISOGpuModDiagnostics.h"
#if defined(__APPLE__) && defined(ISO_METAL_CODECS)
#include "gpu/metal/LiveCapture.hpp"
#include "gpu/metal/FrameDelivery.hpp"
#endif
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
#include "gpu/windows/WindowsGpuWorker.hpp"
#include "gpu/windows/WindowsModCompiler.hpp"
#include "gpu/AsyncControlQueue.hpp"
#endif
#include "scripts/NativeScriptCounts.h"
#include "scripts/SharedScriptCounts.h"

#include <array>
#include <atomic>
#include <bitset>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <string>

class ISODatamosh final : public CFFGLPlugin {
public:
    static constexpr unsigned ScriptControlCount = ISO_SHARED_PARAMETER_COUNT;
    // Keep the former fixed-rate option values available for preset migration.
    static constexpr unsigned ManualRateMode = 4;
    enum Parameter : unsigned {
        // Host display order follows indices. The 1.44.0 layout stays below Resolume's 512-parameter cap.
        StaleThreshold, StaleFade, StaleDelay, MotionSense, MotionRate, RandomRefresh, RefreshInterval,
        SliceMode, RefreshPattern, PatternDirection, PatchRefresh, SliceDelay, SliceOffset,
        SliceTrigger, MaskRefresh, MaskThreshold,
        CutDetect, CutSense, CutHandoff, MotionHandoff,
        MoshBehavior, TriggerMosh, ResetMosh, ResetTriggerMosh, ResetTime, Codec, Passes, Density,
        MotionAmount, MotionHold, MotionGrid, MotionStep,
        MotionDeadZone, AcAmount, ResidualAmount, ColorResidual, LumaResidual,
        FreezeMotion, FreezeAll,
        DriftX, DriftY, Scale, ScaleDriftX, ScaleDriftY, Rotation, AnchorX, AnchorY,
        Experiment,
        TriggerScript, ScriptLength, ScriptAmount, ScriptThreshold,
        ScriptPercent, ScriptFeedback, ThresholdEnabled, RandomThresh, RandomBurst, ModMix,
        FirstSharedParameter,
        FirstExtraBay = FirstSharedParameter + ISO_SHARED_PARAMETER_COUNT,
        FirstSignalFlow = FirstExtraBay + (iso::ModBayCount-1) * (6 + ISO_SHARED_PARAMETER_COUNT),
        SignalFlowStage1 = FirstSignalFlow, SignalFlowStage2, SignalFlowStage3,
        BayOrder, BayMix, SignalOrder,
        RandomB1, RandomB2, RandomB3, RandomAllBays,
        CaptureOnly, PlaybackLoop, CaptureMotion,
        MotionLoopLength, MotionLoopSpeed, MotionDonorMix, MotionLoopDirection,
        // FFGL enumerates section order by parameter ID, including retired slots.
        OutputAlpha, OutputMode, OutputBlend, MotionSource, Mix, LegacyActivateScript,
        ScriptSeed, LegacyMode, ScriptAction, ScriptButtonCode,
        OutputFps, EngineStatus, EngineType,
        MoshResolution, ProcessRate, ManualMaxFps, MotionQuality,
        ScriptButtonHeld, ScriptChannel, CodecDetail, CoreMotion,
        HelpAttribute, HelpDescription, HelpVersion,
        ParameterCount
    };

    // The retired Reset slot remains inert; ScriptFeedback also identifies the
    // Ring Buffer field when looking up its shared control.
    static constexpr Parameter ResetScript = ScriptFeedback;

    static constexpr unsigned FirstScriptParameter = FirstSharedParameter;
    static constexpr unsigned ScriptDirection = ParameterCount + 1; // Independent fields outside the host parameter enum.

    // Returns ParameterCount when a script does not use this legacy control kind.
    static unsigned ScriptParameter(int script, unsigned control);
    // The selected script's ordered control maps to a fixed shared host slot.
    static unsigned SharedParameter(int script, unsigned ordinal);

    // Translate a Bay 1 control to its equivalent in another bay.
    static unsigned BayParameter(unsigned bay, unsigned firstBayParameter);

    ISODatamosh();
    ~ISODatamosh() override;
    FFResult InitGL(const FFGLViewportStruct* viewport) override;
    FFResult DeInitGL() override;
    // Disconnect can occur outside ProcessOpenGL. Destroy textures on the GL
    // owner on the next render (or DeInitGL), never on the notifying thread.
    unsigned int Disconnect() override { historyDisconnected_.store(true); return FF_SUCCESS; }
    FFResult ProcessOpenGL(ProcessOpenGLStruct* input) override;
    FFResult SetFloatParameter(unsigned index, float value) override;
    float GetFloatParameter(unsigned index) override;
    char* GetParameterDisplay(unsigned index) override;
    char* GetParamElementName(unsigned index, unsigned element) override;
    FFUInt32 SetParamElementValue(unsigned index, unsigned element, float value) override;
    FFUInt32 GetNumPendingParamEvents() const override;
    FFUInt32 ConsumeParamEvents(ParamEventStruct* events, FFUInt32 capacity) override;
    // Optional tooling API, separate from the FFGL controls. The caller
    // owns a live instance on its context thread after ProcessOpenGL returns.
    std::int32_t gpuSchedulerInfo(ISOGpuSchedulerInfo& output,
                                  std::uint32_t flags) noexcept;
    std::int32_t gpuModInfo(ISOGpuModInfo& output) noexcept;

private:
    friend class ISODatamoshTestAccess;
    struct Readback {
        GLuint pbo = 0;
        GLsync fence = nullptr;
        size_t capacity = 0;
        bool poisoned = false;
        iso::FrameRequest request;
    };
    struct OutputSlot {
        iso::GpuColorPipeline::OutputSlot image;
        GLsync fence = nullptr;
        bool poisoned = false;
    };
    struct CaptureSlot {
        GLuint texture = 0;
        GLsync fence = nullptr;
        std::weak_ptr<iso::CaptureToken> lease;
        uint64_t generation = 0;
        bool fullRgba = false;
        bool poisoned = false;
    };
    struct TransferStats {
        uint64_t captures = 0, submitted = 0, accepted = 0;
        uint64_t captureDrops = 0, staleResults = 0, outputBusy = 0;
        uint64_t readbackBytes = 0, uploadBytes = 0, leaseHighWater = 0;
        uint64_t gpuInputFrames = 0, gpuOutputFrames = 0, gpuIdleFrames = 0;
        uint64_t fallbackCount = 0, renderSamples = 0, captureGpuSamples = 0, outputGpuSamples = 0;
        double renderMilliseconds = 0, captureGpuMilliseconds = 0, outputGpuMilliseconds = 0;
        double lastFrameAgeMilliseconds = 0, workerMilliseconds = 0;
        iso::ProcessingStages lastStages;
        iso::ProcessingStages accumulatedStages;
    };
    struct GpuQuery {
        GLuint first = 0, last = 0;
        bool pending = false;
        bool output = false;
    };

    iso::Parameters snapshotParameters() const;
    using HelpSession = iso::help::HelpState<>::Session;
    iso::help::HelpState<> help_;
    bool armHelpOnFrame_ = false; // GL thread only, independent of firstRender_.
    void describe(HelpSession session, unsigned index, unsigned mod = 0);
    FFResult setFloatParameterValue(unsigned index, float value, HelpSession session);
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST) || (defined(__APPLE__) && defined(ISO_METAL_CODECS))
    void recordAsyncControl(unsigned index);
#endif
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
    bool captureWindowsGpu(const FFGLTextureStruct& texture, double now,
                           uint64_t trigger, uint64_t reset, const iso::Parameters& parameters);
    void receiveWindowsGpu(uint64_t trigger, uint64_t reset, const iso::Parameters& parameters);
    void serviceWindowsGpu();
    void invalidateWindowsGpu(bool releaseEngine = false);
#endif
    void updateBayControls(unsigned bay, bool raiseEvent);
    void updateModMenus();
    FFResult selectMod(unsigned bay, float value, HelpSession session);
    // The caller holds modSelectionMutex_. Random All applies every selection
    // before publishing menus/readouts or allowing a processing snapshot.
    void applyModSelection(unsigned bay, int incoming);
    void updateSignalFlowReadouts(bool raiseEvent);
    FFResult randomizeMods(unsigned parameter, bool held, HelpSession session);
    void snapshotMods(iso::Parameters& parameters) const;
    void requestReset(bool triggerAfterReset);
    float advanceReset(double now, uint64_t trigger);
    bool setFreezeAll(bool held);
    bool setCaptureLoop(bool held);
    bool setCaptureOnly(bool held);
    bool setPlaybackLoop(bool held);
    bool setTriggerSlice(bool held);
    bool allocateFormat(const iso::ProcessingGeometry& geometry, bool compute = false, bool replaceCompute = false);
    void releaseFormat(bool preserveCompute = false);
    bool formatFinished();
    bool fenceReady(GLsync& fence, bool& poisoned);
    bool allocateCpuOutput(OutputSlot& slot, int width, int height);
    bool ensureReadbackStorage(Readback& slot, size_t bytes);
    int freeOutputSlot();
    std::shared_ptr<iso::CaptureToken> acquireCapture(bool fullRgba);
    CaptureSlot* findCapture(const std::shared_ptr<iso::CaptureToken>& token);
    void markCaptureRead(CaptureSlot& slot);
    void disableGpu(const std::string& reason);
    void collectGpuTimes();
    void logProfile();
    int beginGpuTime(bool output);
    void endGpuTime(int query);
    void collectReadbacks(uint64_t trigger, uint64_t reset, const iso::Parameters& parameters);
    double effectiveFrameRate(double now);
    int engineMonitorReading() const;
    bool takeCaptureSlot(double now, double fps, bool urgent);
    void capture(const FFGLTextureStruct& texture, double now,
                 uint64_t trigger, uint64_t reset, const iso::Parameters& parameters);
    void receiveOutput(uint64_t trigger, uint64_t reset, const iso::Parameters& parameters);
    bool captureGpu(const FFGLTextureStruct& texture, double now,
                    uint64_t trigger, uint64_t reset, const iso::Parameters& parameters);
    void acceptGpu(const iso::GpuCodecResult& result,uint64_t serial,uint64_t trigger,uint64_t reset);
    bool ensureWorker();
    void updateGpuStatus(iso::GpuSupport status, const char* inputWarning = nullptr);
    void updateProcessingGeometry(const iso::ProcessingGeometry& geometry);
    void blockProcessing(uint64_t failedSerial = 0);
    void recordDelivery(bool active);
    FFResult invalidInput();
    void failCompute(iso::GpuFailure cause = iso::GpuFailure::Unknown);
    void setCpuError(iso::CpuError error, uint64_t failedSerial = 0);
    void publishEngineStatus();
    void draw(GLuint image, float maxU, float maxV,
              int operation, iso::AlphaMode alphaMode);
    bool ensureSourceAlphaProgram();
    void drawOnlyMosh(const FFGLTextureStruct& source, iso::AlphaMode alphaMode);
    void drawComposite(const FFGLTextureStruct& source, iso::AlphaMode alphaMode, int outputMode, float refreshMix);
    void logOnce(const std::string& error);
    std::atomic<bool> historyDisconnected_{false};
    std::atomic<uint64_t> profileEdits_{0};
    iso::TemporalHistory history_;
    iso::TemporalToken temporalCurrent_, temporalWet_;
    void releaseHistory();
    void newPresentationRevision();
    void degradeHistory(const char*);
    bool allocateHistory();
    bool beginHistory(const FFGLTextureStruct&,const iso::TemporalHistory::Profile&,uint64_t,uint64_t,double);
    void storeHistory(const FFGLTextureStruct&,double,bool);
    FFGLTextureStruct presentationSource(const FFGLTextureStruct&,bool&);
    void publishPresentation();
    void checkTemporalHealth(double rate,bool intentional);
    void serviceTemporalRecovery();

    std::array<std::atomic<float>, ParameterCount> values_;
    std::atomic<uint64_t> triggerSerial_{0};
    std::atomic<uint64_t> freezeAllState_{0};
    std::atomic<uint64_t> sliceTriggerState_{0};
    // Snapshot together under the existing short parameter snapshot lock.
    iso::SliceTurns sliceTurns_;
    int sliceDragDirection_ = 0;
    std::atomic<uint64_t> resetSerial_{0};
    std::mutex resetRequestMutex_;
    float requestedResetTime_ = 0;
    // Render-thread clock. A pending button press reaches the codec only at the deadline.
    uint64_t observedReset_ = 0, committedReset_ = 0;
    double refreshStart_ = 0, refreshDuration_ = 0;
    // Low bit disarms the automatic script; upper bits count deactivations
    // even if capture/worker coalescing skips the intervening unchecked frame.
    struct BayState {
        std::atomic<uint64_t> activation{0}, trigger{0}, generation{0};
        // Indexed by permanent Mod ID and its own control ordinal, under modSelectionMutex_.
        std::array<std::array<float, ISO_SHARED_MAX_CONTROLS>, ISO_SHARED_MAX_SCRIPT_ID + 1> remembered{};
        std::bitset<ISO_SHARED_MAX_SCRIPT_ID + 1> visited;
        std::bitset<ISO_SHARED_PARAMETER_COUNT> initialSlotWrites;
        bool acceptingInitialSlots = true;
    };
    std::array<BayState, iso::ModBayCount> bays_{};
    mutable std::mutex modSelectionMutex_;
    std::array<std::atomic<unsigned>, iso::ModBayCount> signalFlowStates_{};
    std::mt19937_64 modRandom_{0};
    bool modRandomSeeded_ = false;
    bool firstRender_ = true;
    std::atomic<uint64_t> captureLoopState_{0};
    std::atomic<uint64_t> captureOnlyState_{0};
    std::atomic<uint64_t> playbackLoopState_{0};
    std::unique_ptr<iso::MoshWorker> worker_;
    // Hold at most one early decoder result, with its existing source lease.
    std::unique_ptr<iso::FrameResult> cpuReserved_;
    uint64_t cpuCompletions_ = 0;
    double cpuLastDisplay_ = 0;
    void retireCpuJobs();
    void pollCpu(uint64_t trigger, uint64_t reset, const iso::Parameters& parameters);
    GLuint program_ = 0;
    GLuint sourceAlphaProgram_ = 0;
    bool sourceAlphaFailed_ = false;
    GLint sourceAlphaUV_ = -1;
    GLuint compositeProgram_ = 0;
    bool compositeFailed_ = false;
    GLint compositeUV_ = -1, compositeAlpha_ = -1, compositeBlend_ = -1, compositeOnTop_ = -1, compositeRefresh_ = -1;
    GLuint vao_ = 0;
    GLuint sampler_ = 0;
    GLuint captureFbo_ = 0;
    GLuint captureTexture_ = 0;
    GLuint wetTexture_ = 0;
    iso::GpuColorPipeline gpu_;
    std::array<OutputSlot, 2> outputs_;
    std::array<CaptureSlot, 6> captures_;
    int displayedSlot_ = -1;
    iso::GLTransferChecks glChecks_;
    void transferFailure(bool brokenCapture = false);
    unsigned transferFailures_ = 0;
    bool repairPending_ = false, repairTried_ = false;
    bool gpuReady_ = false;
    bool gpuInput_ = false;
    bool gpuAlpha_ = false;
    bool rgbOnlyGpuOutput_ = false;
    bool gpuFailed_ = false;
    bool forceCpu_ = false;
    bool inputRequested_ = true;
    bool alphaRequested_ = true;
    bool retainCaptureAlpha_ = false;
    bool uploadPbo_ = false;
    bool reusePacketScratch_ = false;
    bool profiling_ = false;
    bool detailedDiagnostics_ = false;
    std::array<GpuQuery, 8> gpuQueries_;
    TransferStats stats_;
    GLint operationUniform_ = -1;
    GLint uvUniform_ = -1;
    GLint alphaUniform_ = -1;
    std::array<Readback, 3> readbacks_;
    int width_ = 0;
    int height_ = 0;
    uint64_t formatEpoch_ = 0;
#if defined(__APPLE__) && defined(ISO_METAL_CODECS)
    std::uint64_t metalCallback_=0,metalSourceCallback_=0;
    iso::metal::FrameDelivery metalFrames_;
    ISOGpuSchedulerInfo metalDisplayedSchedule_{};
    void pumpMetal(uint64_t trigger,uint64_t reset,const iso::Parameters& params);
    void cancelMetalStage();
    bool drainMetalRecovery();
    bool restartMetalRecovery();
    std::unique_ptr<iso::metal::LiveCapture> liveCapture_;
    bool presentedWet_ = false;
#endif
    uint64_t captureSerial_ = 0;
    uint64_t lastSubmittedSerial_ = 0;
    uint64_t displayedSerial_ = 0;
    uint64_t displayedTrigger_ = 0;
    uint64_t displayedReset_ = 0;
    uint64_t seenTrigger_ = 0;
    uint64_t seenScriptGeneration_ = 0;
    uint64_t seenFreezeAllState_ = 0;
    uint64_t seenCaptureLoopState_ = 0;
    uint64_t seenPlaybackLoopState_ = 0;
    iso::Codec seenCodec_ = iso::Codec::MPEG4;
    uint64_t seenReset_ = 0;
    bool outputReady_ = false;
    bool initialized_ = false;
    bool moshCapturePending_ = false;
    std::optional<double> nextCapture_;
    double previousRate_ = -1;
    // Render-thread state. The host sees its slider edits immediately.
    bool manualModeActive_ = false;
    float pendingCap_ = 30.0f;
    float appliedCap_ = 30.0f;
    double capChangedAt_ = 0.0;
    std::chrono::steady_clock::time_point started_;
    iso::EngineFpsMeter engineFps_;
    std::atomic<bool> processingBlocked_{false};
    std::atomic<int> reportedEngineFps_{iso::EngineFpsMeter::Waiting};
    iso::GpuCodecEngine compute_;
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
    std::unique_ptr<iso::windows::WindowsGpuWorker> windowsGpu_;
    std::shared_ptr<iso::windows::WindowsModCompiler> windowsModCompiler_;
    std::array<std::uint64_t, iso::ModBayCount> windowsDeliveredModRevisions_{};
    bool latePoll_ = false;
    uint64_t windowsGeneration_ = 1;
#endif
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST) || (defined(__APPLE__) && defined(ISO_METAL_CODECS))
    iso::AsyncControlQueue asyncControls_;
    // Render-owned cutoff: setters arriving after the frame snapshot remain
    // queued for the next callback rather than entering the older generation.
    std::optional<iso::AsyncControlSnapshot> pendingAsyncControl_;
    std::mutex asyncSetterMutex_;
    std::atomic<bool> asyncControlsEnabled_{false};
    std::atomic<uint64_t> asyncCommittedReset_{0};
    std::atomic<bool> asyncResetCrossfade_{false};
#endif
    iso::GpuModDelivery deliveredMods_{};
    bool gpuDelivered_ = false;
    iso::GpuFailure computeFailure_ = iso::GpuFailure::Unknown;
    bool computeFormat_ = false, computeFallbackLatched_ = false, computeFailed_ = false;
    // A fence is inserted only when retiring a compute format/profile. Normal
    // frames need no completion query; only one old resource set may retire.
    GLsync computeRetirementFence_ = nullptr;
    bool computeRetiring_ = false, computeRetirementPoisoned_ = false;
    bool computeProfileReady_ = false;
    iso::Codec computeCodec_ = iso::Codec::MPEG4;
    iso::MotionQuality computeQuality_ = iso::MotionQuality::Full;
    iso::CodecDetail computeDetail_ = iso::CodecDetail::Full;
    bool computePreference_ = false;
    uint64_t computeReset_ = 0;
    bool logicalActive_ = true;
    iso::CodecControlState logicalControlState_;
    iso::Behavior logicalBehavior_ = iso::Behavior::Continuous;
    int compatibilityInitialActive_ = -1;
    int logicalWidth_ = 0, logicalHeight_ = 0;
    // Only the GL thread mutates the route and error. Publish a single
    // immutable label for host queries, with one event per visible change.
    iso::GpuSupport gpuStatus_ = iso::GpuSupport::Ready;
    iso::CpuError cpuError_ = iso::CpuError::None;
    // Packed immutable value: kind, reason, geometry, bay mask and requested ID.
    // A host query takes one acquired snapshot; no mutable string is shared.
    static constexpr std::uint64_t WaitingForEngine = 0;
    std::atomic<std::uint64_t> engineStatus_{WaitingForEngine};
    std::atomic<std::uint64_t> reportedEngineStatus_{WaitingForEngine};
    const char* inputWarning_ = nullptr;
    iso::ProcessingGeometry processingGeometry_;
    iso::GeometryAdjustment publishedAdjustment_ = iso::GeometryAdjustment::None;
    uint64_t recoverAfter_ = 0;
    ISOGpuSchedulerInfo lastSchedulerReported_{};
    bool schedulerReported_ = false;
    std::string lastError_;
    std::array<char, 256> display_{};
};

extern "C" std::int32_t ISODataMoshGetGpuSchedulerInfo(
    void* instance, ISOGpuSchedulerInfo* output, std::uint32_t flags);

extern "C" std::int32_t ISODataMoshGetGpuModInfo(void* instance,ISOGpuModInfo* output);
