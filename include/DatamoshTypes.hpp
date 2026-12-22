#pragma once

#include <cstdint>
#include <array>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "ScriptControls.h"
#include "MoshControls.h"
#include "TemporalSync.hpp"

namespace iso {

inline constexpr int MaxPasses = 4;
inline constexpr float DefaultCutHandoffSeconds = 2.0f;
inline constexpr float MaxCutHandoffSeconds = 10.0f;
inline constexpr float DefaultMotionHandoffSeconds = 0.25f;
inline constexpr float MaxMotionHandoffSeconds = 10.0f;
inline constexpr float MaxStaleSeconds = 10.0f;
inline constexpr float DefaultStaleThresholdPercent = 5.0f;
inline constexpr float DefaultStaleFadeSeconds = 4.0f;
inline constexpr float DefaultStaleHoldSeconds = 2.0f;

enum class Behavior : int { Continuous = 0, OnTrigger = 1 };
// Keep the surviving option values stable for saved host settings.
enum class RefreshPattern : int { Rows = 1, Columns = 2, Radial = 4 };
enum class PatternDirection : int { Forward = 0, Backward = 1, PingPong = 2, PingPongDelay = 3 };
enum class SliceTriggerMode : int { Auto = 0, Manual = 1 };
enum class RefreshMaskMode : int { Off = 0, Bright = 1, Dark = 2 };
enum class AlphaMode : int { Opaque = 0, Source = 1 };
enum class MotionQuality : int { Full = 0, Balanced = 1, Fast = 2 };
enum class CodecDetail : int { Full = 0, Medium = 1, Low = 2 };
enum class Codec : int { MPEG4 = 0, MPEG2 = 1 };
enum class InputLayout : int { Rgba8 = 0, Yuv420 = 1 };
enum class PayloadKind : int { Rgba8 = 0, Yuv420 = 1, CapturedRgba = 2, Yuv420Rgb = 3 };

// Metadata only: destruction never calls GL. The render thread owns the actual
// capture pool and reclaims a generation only after CPU and GPU users finish.
struct CaptureToken {
    uint64_t formatEpoch = 0, captureSerial = 0, slotGeneration = 0;
    uint32_t slot = 0;
    bool fullRgba = false;
};

// Internal A/B gates, never FFGL parameters and never automatic quality changes.
struct CodecOptimizations {
    bool reusePacketBuffers = true;
    bool transferPacketOwnership = true;
    bool compactInfo = true;
    bool selectiveEmission = true;
    bool reuseMotionHistory = true;
    bool reuseFeatureArenas = true;
};

// Opt-in monotonic elapsed stage measurements, not summed thread CPU time.
// Counters describe explicit packet byte copies and retained writer capacity.
struct ProcessingStages {
    double inputMilliseconds = 0, encodeMilliseconds = 0, parseMilliseconds = 0;
    double motionMilliseconds = 0, scriptMilliseconds = 0, rewriteMilliseconds = 0;
    double packetMilliseconds = 0, decodeMilliseconds = 0, outputMilliseconds = 0;
    uint64_t packetCopies = 0, packetBytesCopied = 0, packetScratchGrowths = 0;
    uint64_t packetScratchCapacity = 0, emissionSkips = 0;
};

// AVFrame ownership without exposing FFmpeg headers or symbols to the GL/worker
// layers. releaseImage retains an exclusive empty descriptor for later reuse.
struct DecodedYuvFrame {
    std::shared_ptr<void> owner;
    void (*unrefImage)(void*) = nullptr;
    std::array<const uint8_t*,3> planes{};
    std::array<int,3> strides{};
    int width = 0, height = 0;
    void releaseImage() noexcept {
        if (owner && owner.use_count() == 1 && unrefImage) unrefImage(owner.get());
        else owner.reset();
        planes = {}; strides = {}; width = height = 0;
    }
};

// Physical values shared by the host wrapper and the independent codec worker.
// UI percentages are converted by the host wrapper at the submission boundary.
inline constexpr unsigned ModBayCount = 3;
struct BayRoute {
    const char* name;
    std::array<unsigned, ModBayCount> bays;
};
inline constexpr std::array<BayRoute, 6> BayRoutes{{
    {"1>2>3", {0, 1, 2}}, {"1>3>2", {0, 2, 1}}, {"2>1>3", {1, 0, 2}},
    {"2>3>1", {1, 2, 0}}, {"3>1>2", {2, 0, 1}}, {"3>2>1", {2, 1, 0}}
}};
enum class SignalStage { Drift, Mods, Looper };
struct SignalRoute {
    const char* name;
    std::array<SignalStage, 3> stages;
};
inline constexpr std::array<SignalRoute, 6> SignalRoutes{{
    {"Drift>Mods>Looper", {SignalStage::Drift, SignalStage::Mods, SignalStage::Looper}},
    {"Drift>Looper>Mods", {SignalStage::Drift, SignalStage::Looper, SignalStage::Mods}},
    {"Mods>Drift>Looper", {SignalStage::Mods, SignalStage::Drift, SignalStage::Looper}},
    {"Mods>Looper>Drift", {SignalStage::Mods, SignalStage::Looper, SignalStage::Drift}},
    {"Looper>Drift>Mods", {SignalStage::Looper, SignalStage::Drift, SignalStage::Mods}},
    {"Looper>Mods>Drift", {SignalStage::Looper, SignalStage::Mods, SignalStage::Drift}}
}};

struct ModSettings {
    int experiment = 0; // stable catalog ID; zero preserves the original engine
    IsoScriptControls script = iso_script_controls_default();
};

// Compare normalized FFGL values before quantizing them to image bands.
// Float thresholds include the values produced by 10.f/100 and 90.f/100.
inline constexpr bool sliceOffsetWrap(double from, double to) noexcept {
    constexpr float low = 0.10f, high = 0.90f;
    return (from <= low && to >= high) || (from >= high && to <= low);
}

// Preserve turns and direct wraps across coalesced or dropped captures.
// A turn resumes at the same point. A wrap skips from its start to its
// destination, even when the drag direction stays the same on either side.
struct SliceTurns {
    std::array<float,32> positions{};
    std::array<float,32> resumeAt{};
    uint64_t count = 0;
    bool hostTracked = false;
    void record(float stop, float resume) noexcept {
        const auto slot = count++ % positions.size();
        positions[slot] = stop;
        resumeAt[slot] = resume;
    }
    void record(float turn) noexcept { record(turn, turn); }
};

// The original single-Mod codec API addresses the first bay.
struct Parameters : ModSettings {
    // Keep prediction moving and defer scheduled full-frame refresh during a reset dissolve.
    bool resetCrossfade = false;
    std::array<ModSettings, ModBayCount-1> additionalMods{};
    const ModSettings& mod(unsigned bay) const { return bay ? additionalMods[bay-1] : static_cast<const ModSettings&>(*this); }
    ModSettings& mod(unsigned bay) { return bay ? additionalMods[bay-1] : static_cast<ModSettings&>(*this); }
    bool hasActiveMod() const {
        for (unsigned bay=0; bay<ModBayCount; ++bay) if (mod(bay).experiment) return true;
        return false;
    }
    uint64_t modGeneration() const {
        uint64_t sum = 0;
        for (unsigned bay=0; bay<ModBayCount; ++bay) sum += mod(bay).script.resetSerial;
        return sum;
    }

    unsigned bayOrder = 0;
    float bayMix = 1.0f;
    unsigned signalOrder = 0;
    Behavior behavior = Behavior::Continuous;
    int passes = 1; // Total predictive reconstructions per active mosh frame.
    float density = 1.0f;
    float motionAmount = 1.5f;
    float motionHold = 0.35f;
    bool freezeMotion = false;
    // Signed fraction of image width/height per second; positive follows the
    // screen's positive texture direction, handled consistently by the codec.
    float driftX = 0.0f;
    float driftY = 0.0f;
    // Signed logarithmic scale speed: +1 doubles / -1 halves per second ideally.
    // Actual codec motion is quantized to half pixels and coded blocks.
    float scaleDriftX = 0.0f;
    float scaleDriftY = 0.0f;
    // Angular drift around the drift anchor in degrees/second; positive is visually clockwise.
    float rotationDegreesPerSecond = 0.0f;
    // Signed center-relative position, in half-widths / half-heights; positive Y is up.
    float driftAnchorX = 0.0f;
    float driftAnchorY = 0.0f;
    uint64_t freezeAllState = 0; // Low bit: held; upper bits: generation of press/release.
    float refreshInterval = 0.0f; // seconds; zero means manual full refresh
    float sliceRefreshSeconds = 1.0f; // directional-pass seconds; zero disables Auto, is instantaneous in Manual
    float sliceDelaySeconds = 1.0f; // repeat pause, or both endpoint pauses in Ping-Pong Delay
    float sliceOffset = 0.0f; // spatial cycle offset, 0..1; 1 wraps to 0
    SliceTurns sliceTurns;
    SliceTriggerMode sliceTriggerMode = SliceTriggerMode::Manual;
    // High bits count presses, low bit is held; releases retain a pending tap.
    uint64_t sliceTriggerState = 0;
    float motionSense = 0.0f; // Normalized sensitivity; zero disables motion refresh.
    float motionIntervalSeconds = 0.0f; // Zero checks every eligible mosh frame.
    float staleThreshold = DefaultStaleThresholdPercent / 100.0f; // Normalized visible wet-image change; zero is Off.
    float staleDelaySeconds = DefaultStaleHoldSeconds; // Continuous quiet time before replacement starts.
    float staleFadeSeconds = DefaultStaleFadeSeconds; // Linear history replacement; zero is immediate.
    RefreshMaskMode refreshMask = RefreshMaskMode::Off;
    float maskThreshold = 0.25f; // Normalized source luma threshold.
    bool detectCut = true;
    float cutSensitivity = 1.0f;
    float cutHandoffSeconds = DefaultCutHandoffSeconds;
    float motionHandoffSeconds = DefaultMotionHandoffSeconds;
    float randomRefresh = 0.0f; // Block Refresh: independent random fraction per second
    RefreshPattern refreshPattern = RefreshPattern::Rows;
    PatternDirection patternDirection = PatternDirection::Forward;
    float mix = 1.0f;
    AlphaMode alphaMode = AlphaMode::Opaque;
    MotionQuality motionQuality = MotionQuality::Full;
    CodecDetail codecDetail = CodecDetail::Full;
    Codec codec = Codec::MPEG4;
    IsoMoshControls mosh = iso_mosh_controls_defaults();
};

// CPU-resident control metadata for an explicit codec-engine handoff. It is
// independent of compressed/GPU picture history. Restoring consumed event
// generations before applying the current controls prevents a held Freeze from
// becoming a new press and preserves its temporary On Trigger activation.
struct CodecControlState {
    bool valid = false;
    bool active = false;
    bool freezeActive = false;
    bool activeBeforeFreeze = false;
    int width = 0, height = 0;
    Behavior behavior = Behavior::Continuous;
    Codec codec = Codec::MPEG4;
    MotionQuality motionQuality = MotionQuality::Full;
    CodecDetail codecDetail = CodecDetail::Full;
    uint64_t triggerSerial = 0, resetSerial = 0, freezeAllState = 0;
    uint64_t captureLoopState = 0, playbackLoopState = 0, slicePressSerial = 0;
};

struct FrameRequest {
    // Legacy scalar-only engine handoff. The ordinary CPU path leaves -1;
    // a valid initialControlState takes precedence over this fallback.
    int initialActive = -1;
    // Present only during an explicit CPU/GPU handoff. Ordinary CPU callers
    // leave valid=false and retain the established control state machine.
    CodecControlState initialControlState;
    uint64_t serial = 0;
    uint64_t formatEpoch = 0;
    uint64_t triggerSerial = 0;
    uint64_t resetSerial = 0;
    bool triggerAfterReset = false;
    int width = 0;
    int height = 0;
    // Instance-relative capture time. Direct-engine nonfinite values resolve
    // once to the current zero-based codec frame index / 60, after codec
    // recreation and before increment. Finite rewinds reset the cut baseline;
    // equal times remain equal. Raw capture metadata is preserved in results.
    double timestampSeconds = 0.0;
    Parameters params;
    InputLayout inputLayout = InputLayout::Rgba8;
    bool gpuOutput = false;
    // The renderer has a working source-alpha presentation shader. Active
    // results need only decoded RGB; no captured alpha is part of this payload.
    // On Trigger still retains a full capture for exact idle RGB presentation.
    bool rgbOnlyGpuOutput = false;
    bool detailedDiagnostics = true;
    bool profileStages = false;
    CodecOptimizations optimizations;
    std::shared_ptr<CaptureToken> captureLease;
    // Rgba8: tightly packed straight RGBA. Yuv420: tight Y,U,V concatenation.
    // Rows retain the existing OpenGL readback order in either layout.
    std::vector<uint8_t> rgba;
    // Host GL source lease, independent of the working-resolution capture.
    // Neither the codec nor the mailbox accesses its texture.
    TemporalToken temporal;
};

// Stable categories travel with the result and survive a latched Mod failure.
// Keep the diagnostic string separate so localization or codec wording cannot
// change the reported category.
enum class CpuError { None, Initialization, Encoding, Decoding, Mod, InvalidInput, Memory, Frame, Internal };

inline const char* cpuErrorLabel(CpuError error) noexcept {
    switch (error) {
    case CpuError::None: return nullptr;
    case CpuError::Initialization: return "CPU error: Initialization failed";
    case CpuError::Encoding: return "CPU error: Encoding failed";
    case CpuError::Decoding: return "CPU error: Decoding failed";
    case CpuError::Mod: return "CPU error: Mod processing failed";
    case CpuError::InvalidInput: return "CPU error: Invalid input";
    case CpuError::Memory: return "CPU error: Insufficient memory";
    case CpuError::Frame: return "CPU error: Frame processing failed";
    case CpuError::Internal: return "CPU error: Internal engine failure";
    }
    return "CPU error: Frame processing failed";
}

struct FrameResult {
    uint64_t serial = 0;
    uint64_t formatEpoch = 0;
    uint64_t triggerSerial = 0;
    uint64_t resetSerial = 0;
    int width = 0;
    int height = 0;
    double timestampSeconds = 0;
    Parameters params;
    bool valid = false;
    bool active = false;
    bool cleanReference = false;
    CodecControlState controlState;
    double processingMilliseconds = 0.0;
    uint64_t editedVectors = 0;
    uint64_t editedPackets = 0;
    uint64_t refreshedBlocks = 0;
    uint64_t motionRefreshedBlocks = 0; // Excludes blocks already selected by slice or random refresh.
    bool cutDetected = false;
    bool residualSuppressed = false; // Zero or partial cut override; params retains the user's settings.
    uint64_t repeatedPackets = 0;
    uint64_t scriptCalls = 0;
    uint64_t scriptChangedValues = 0;
    PayloadKind payloadKind = PayloadKind::Rgba8;
    DecodedYuvFrame yuv;
    // Used only for legacy Yuv420 without a captureLease; one byte per current
    // source pixel. Yuv420Rgb never reads or carries captured alpha.
    std::vector<uint8_t> alpha;
    std::shared_ptr<CaptureToken> captureLease;
    ProcessingStages stages;
    // Straight RGB with alpha from the exact same captured input. Carry alpha
    // even in Opaque mode so the host can change Alpha Mode on a held image.
    // One image is sufficient: the retired Mix control is permanently 100%.
    std::vector<uint8_t> wetRgba;
    CpuError failure = CpuError::None;
    std::string error;
    TemporalToken temporal;

    // Reporting an allocation failure must itself work without allocating.
    void fail(CpuError category, const char* detail = nullptr) noexcept {
        valid = false;
        failure = category;
        error.clear();
        if (detail) {
            try { error = detail; } catch (...) { failure = CpuError::Memory; }
        }
    }

    void releasePayload() noexcept {
        temporal = {};
        captureLease.reset();
        yuv.releaseImage();
    }

    // Retain both size and capacity: clearing/resizing a byte vector every frame
    // would needlessly zero-fill it before the converter overwrites every byte.
    void resetFor(const FrameRequest& input) {
        auto storage = std::move(wetRgba);
        auto alphaStorage = std::move(alpha);
        auto frame = std::move(yuv);
        frame.releaseImage();
        *this = FrameResult{};
        wetRgba = std::move(storage);
        alpha = std::move(alphaStorage);
        yuv = std::move(frame);
        temporal = input.temporal;
        serial = input.serial; formatEpoch = input.formatEpoch;
        triggerSerial = input.triggerSerial; resetSerial = input.resetSerial;
        width = input.width; height = input.height; params = input.params;
        timestampSeconds = input.timestampSeconds;
    }
};

} // namespace iso
