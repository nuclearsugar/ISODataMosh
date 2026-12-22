#pragma once
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
#include "../GpuCodecEngine.hpp"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace iso::windows {
// Per FFGL instance. Only the host callback thread calls the public methods.
// No host method waits for a GPU fence or for shader compilation. stop() joins
// at DeInitGL while the borrowed host share context is still alive.
class WindowsGpuWorker final {
public:
    enum class State { Stopped, Preparing, Active, Failed };
    enum class Failure { None, HostContext, Capability, ShareGroup, ShaderOrRuntime, ContextLost, Transport };
    struct Options {
        // Isolated qualification-harness injections; all defaults are production.
        bool knownTexture = false;
        bool traceShaders = false;
        bool refuseContext = false;
        bool failShader = false;
        bool holdCompletion = false;
        // Retain the old transport copy solely for exact A/B qualification.
        bool copyCodecOutputForTest = false;
    };
    struct Input {
        std::uint32_t texture = 0;
        unsigned slot = 0;
        std::uint64_t lease = 0;
        std::uint64_t generation = 0;
        int width = 0, height = 0;
        explicit operator bool() const noexcept { return texture != 0; }
    };
    struct Frame {
        Parameters parameters;
        double timestamp = 0;
        std::uint64_t trigger = 0, reset = 0, serial = 0, generation = 0;
        bool triggerAfterReset = false;
        int initialActive = -1;
        CodecControlState initialControlState;
        TemporalToken temporal;
    };
    struct Delivery {
        GpuCodecResult result;
        Frame frame;
        unsigned slot = 0;
        double latencySeconds = 0;
    };
    // Optional host-side temporal window, with stream and revision filters
    // for pending jobs (zero disables each filter). A completion is counted
    // once, on a signalled GL fence, even if the picture is reserved for
    // later or too old to publish.
    struct PollInfo {
        std::uint64_t latest = UINT64_MAX, visible = 0;
        std::uint64_t stream = 0, revision = 0;
        unsigned completed = 0, late = 0;
        std::uint64_t reserved = 0, pending = 0, processing = 0;
        bool inspected = false;
    };
    // CPU monotonic nanoseconds. GPU endpoints use a separate device clock.
    struct SerialTrace {
        std::uint64_t serial=0,generation=0,capture=0,submit=0,start=0,fence=0;
        std::uint64_t lastPending=0,firstReady=0,accept=0,display=0,gpuBegin=0,gpuEnd=0;
    };
    std::vector<SerialTrace> serialTrace() const;
    struct Status {
        State state = State::Stopped;
        Failure failure = Failure::None;
        GpuFailure detail = GpuFailure::Unknown;
        GpuFailure cause() const noexcept {
            if (detail != GpuFailure::Unknown) return detail;
            switch (failure) {
            case Failure::Capability: case Failure::HostContext: case Failure::ShareGroup:
                return GpuFailure::Initialization;
            case Failure::Transport: return GpuFailure::Transfer;
            default: return GpuFailure::Unknown;
            }
        }
        std::string message;
        std::uint64_t submitted = 0, delivered = 0, skipped = 0, stale = 0;
        std::uint64_t allocatedBytes = 0;
        std::uint64_t directOutputFrames = 0, outputCopies = 0, outputCopyBytes = 0;
        unsigned occupiedSlots = 0;
    };
    WindowsGpuWorker();
    explicit WindowsGpuWorker(const Options& options);
    ~WindowsGpuWorker();
    WindowsGpuWorker(const WindowsGpuWorker&) = delete;
    WindowsGpuWorker& operator=(const WindowsGpuWorker&) = delete;
    // Capture host identity, then service private child creation on later host callbacks.
    // Calling again after a failed attempt does not retry. stop()+start() is explicit.
    bool start(std::string& error);
    // FFGL host thread only. Never waits for worker initialization.
    bool serviceHostCreation() noexcept;
    bool matchesCurrentHost() const noexcept;
    // Set before start(), from the host that captured the compiler share parent.
    void setModCompiler(std::shared_ptr<GpuModCompiler> compiler);
    void setModPreparationEnabled(bool enabled) noexcept;
    // Explicit Reset/Engine change retries on the same persistent thread.
    // Cleanup/context recreation remain asynchronous; never joins here.
    void requestRetry() noexcept;
    // Recovery on an otherwise valid host/worker context. These methods
    // never retire the displayed texture. Drain old work asynchronously,
    // then request one fresh codec generation on the same worker thread.
    bool drainPending() noexcept;
    bool restartCodec(std::uint64_t generation) noexcept;
    // Request dimensions/generation and lease one independently owned input.
    // False means pending/full/failed: keep urgent controls pending, skip capture.
    bool acquireInput(int width, int height, std::uint64_t generation, Input& input);
    // Caller has drawn the existing FFGL resample into input.texture. submit()
    // fences + flushes that draw and transfers the lease exactly once.
    bool submit(const Input& input, const Frame& frame, std::string& error);
    void cancelInput(const Input& input) noexcept;
    // Adopts newest completed eligible output, retiring the former display lease.
    // The returned texture stays owned until invalidate(), discardDelivery(), stop(),
    // or a later successful poll(). Transfer Delivery.frame.temporal to the
    // display owner before releasing a successful Delivery.
    bool poll(std::uint64_t generation, Delivery& delivery,
              bool (*eligible)(const Frame&, void*) = nullptr, void* opaque = nullptr);
    // Processing eligibility examines the actual applied Mod tuple, never a
    // requested selection copied from an older capture.
    bool pollEffective(std::uint64_t generation, Delivery& delivery,
              bool (*eligible)(const Frame&, const GpuCodecResult&, void*), void* opaque = nullptr,
              PollInfo* info = nullptr);
    // Coherent selection intent is independent of the bounded texture ring and
    // ordered action FIFO. Publishing never enters a graphics/compiler call.
    void publishModIntent(const Parameters& parameters);

    // Call after the host's final composite draw using the current displayed slot.
    // No fence is needed every frame; retirement inserts one after all prior draws.
    void markPresented() noexcept;
    void discardDelivery() noexcept;
    // Host must stop drawing the old texture before invalidating. Queued stale
    // work is cancelled; in-flight work is retired safely when the driver returns.
    // releaseEngine requests worker-side fresh picture history for engine handoff.
    void invalidate(std::uint64_t generation, bool releaseEngine = false) noexcept;
    void stop() noexcept;
    Status status() const;
    std::vector<std::string> takeDiagnostics();
    // flags=0 is cached metadata; readback flags are deliberately unsupported.
    std::int32_t schedulerInfo(ISOGpuSchedulerInfo& output, std::uint32_t flags=0) const noexcept;
    void setHoldCompletionForTest(bool hold) noexcept;
    void setDeferCompletionForTest(bool defer) noexcept;
    bool deferredForTest() const noexcept;
    void setFailureInjectionForTest(bool refuseContext, bool failShader) noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace iso::windows
#endif
