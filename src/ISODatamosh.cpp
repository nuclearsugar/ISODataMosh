#include "ISODatamosh.hpp"
#include "help/HelpCatalog.inc"
#include "GLState.hpp"
#include "gpu/GpuScheduler.hpp"
#include "gpu/mods/GpuModTrace.hpp"
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
#include "gpu/windows/WindowsGLDispatch.hpp"
#endif
#include "scripts/ScriptRuntime.h"
#include "scripts/NativeScripts.h"
#include "scripts/SharedScriptControls.h"

#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <limits>
#include <iterator>
#include <system_error>
#include <utility>
#include <vector>

namespace {

// Public release label. Change only with the plugin owner's explicit authorization.
// Keep independent of the codebase version and all automatic build increments.
constexpr char PublicReleaseVersion[] = "v1";

CFFGLPluginInfo PluginInfo(
    PluginFactory<ISODatamosh>, "IDMO", "ISO DataMosh", 2, 2, 1, 54,
    FF_EFFECT,
    "MPEG-4 Part 2 and MPEG-2 datamoshing. GPU and FFglitch CPU engines.",
    "ISOSCELES | ISO DataMosh 1.54.61 | GPU MPEG-4 Part 2, MPEG-2 and complete feature processing."
);

struct ParameterSpec {
    const char* name;
    const char* group;
    unsigned type;
    float minimum, maximum, initial;
};

struct ResolutionScale { unsigned numerator, denominator; };
// The array index is the value saved by the host. Append new scales at the end.
constexpr ResolutionScale ResolutionScales[] = {
    {1, 1}, {3, 4}, {2, 3}, {1, 2}, {1, 3},
    {1, 4}, {1, 6}, {1, 8}, {1, 12}, {1, 16}
};

constexpr std::array<ParameterSpec, 67> LegacySpecs{{
    {"Behavior", "Mosh Activate", FF_TYPE_OPTION, 0, 1, 0},
    {"Trigger Mosh", "Mosh Activate", FF_TYPE_EVENT, 0, 1, 0},
    {"Reset Mosh", "Mosh Activate", FF_TYPE_EVENT, 0, 1, 0},
    {"Reset + Trigger Mosh", "Mosh Activate", FF_TYPE_EVENT, 0, 1, 0},
    {"Passes", "Mosh Core", FF_TYPE_OPTION, 1, iso::MaxPasses, 1},
    {"Mosh Density", "Mosh Core", FF_TYPE_STANDARD, 0, 100, 100},
    {"Motion Amt", "Mosh Core", FF_TYPE_STANDARD, -400, 400, 150},
    {"Motion Hold", "Mosh Core", FF_TYPE_STANDARD, 0, 100, 35},
    {"Motion Grid", "Mosh Core", FF_TYPE_STANDARD, 1, 8, 1},
    {"Motion Step", "Mosh Core", FF_TYPE_STANDARD, 0, 32, 0},
    {"Motion Thresh", "Mosh Core", FF_TYPE_STANDARD, 0, 32, 0},
    {"Texture Detail", "Mosh Core", FF_TYPE_STANDARD, 0, 400, 100},
    {"Residual Total", "Mosh Core", FF_TYPE_STANDARD, 0, 300, 100},
    {"Residual Color", "Mosh Core", FF_TYPE_STANDARD, 0, 300, 100},
    {"Residual Luma", "Mosh Core", FF_TYPE_STANDARD, 0, 300, 100},
    {"Freeze Motion", "Mosh Core", FF_TYPE_EVENT, 0, 1, 0},
    {"Freeze All", "Mosh Core", FF_TYPE_EVENT, 0, 1, 0},
    {"Mod", "Mosh Mods", FF_TYPE_OPTION, 0, ISO_SCRIPT_MAX_ID, 0},
    {"Core Motion", "Mosh Core", FF_TYPE_BOOLEAN, 0, 1, 1}, // Hidden inert legacy slot.
    {"Handoff Residual", "Cut Detection", FF_TYPE_STANDARD, 0, iso::MaxCutHandoffSeconds, iso::DefaultCutHandoffSeconds},
    {"Reset Script", "Mosh Mods", FF_TYPE_EVENT, 0, 1, 0},
    {"Seed", "Mosh Mods", FF_TYPE_STANDARD, 0, 65535, 1},
    {"Length", "Mosh Mods", FF_TYPE_STANDARD, 1, 120, 20},
    {"Amount", "Mosh Mods", FF_TYPE_STANDARD, -500, 500, 20},
    {"Legacy Thresh", "Mosh Mods", FF_TYPE_STANDARD, 0, 100, 95},
    {"Percent", "Mosh Mods", FF_TYPE_STANDARD, 0, 100, 10},
    {"Feedback", "Mosh Mods", FF_TYPE_STANDARD, 0, 100, 50},
    {"Position X", "Mosh Drift", FF_TYPE_STANDARD, -200, 200, 0},
    {"Position Y", "Mosh Drift", FF_TYPE_STANDARD, -200, 200, 0},
    {"Scale X", "Mosh Drift", FF_TYPE_STANDARD, -400, 400, 0},
    {"Scale Y", "Mosh Drift", FF_TYPE_STANDARD, -400, 400, 0},
    {"Rotation", "Mosh Drift", FF_TYPE_STANDARD, -180, 180, 0},
    {"Anchor X", "Mosh Drift", FF_TYPE_STANDARD, -100, 100, 0},
    {"Anchor Y", "Mosh Drift", FF_TYPE_STANDARD, -100, 100, 0},
    {"Motion Source", "Mosh Looper", FF_TYPE_OPTION, 0, 1, 0},
    {"Capture Loop", "Mosh Looper", FF_TYPE_EVENT, 0, 1, 0},
    {"Play Loop", "Mosh Looper", FF_TYPE_EVENT, 0, 1, 0},
    {"Capture + Play", "Mosh Looper", FF_TYPE_EVENT, 0, 1, 0},
    {"Loop Length", "Mosh Looper", FF_TYPE_STANDARD, 1, 120, 30},
    {"Loop Speed", "Mosh Looper", FF_TYPE_STANDARD, 0, 4, 1},
    {"Loop Mix", "Mosh Looper", FF_TYPE_STANDARD, 0, 100, 100},
    {"Loop Direction", "Mosh Looper", FF_TYPE_OPTION, 0, 2, 0},
    {"Frame", "Live Refresh", FF_TYPE_STANDARD, 0, 30, 0},
    {"Blocks", "Live Refresh", FF_TYPE_STANDARD, 0, 100, 0},
    {"Detect Motion", "Live Refresh", FF_TYPE_STANDARD, 0, 100, 0},
    {"Detect Rate", "Live Refresh", FF_TYPE_STANDARD, 0, 30, 0},
    {"Slice Mode", "Live Refresh", FF_TYPE_OPTION, 0, 1, 1},
    {"Slice Axis", "Live Refresh", FF_TYPE_OPTION, 1, 4, 1},
    {"Slice Direction", "Live Refresh", FF_TYPE_OPTION, 0, 3, 0},
    {"Slice Duration", "Live Refresh", FF_TYPE_STANDARD, 0.1f, 12, 1},
    {"Slice Delay", "Live Refresh", FF_TYPE_STANDARD, 0, 12, 1},
    {"Slice Offset", "Live Refresh", FF_TYPE_STANDARD, 0, 100, 0},
    {"Slice Trigger", "Live Refresh", FF_TYPE_EVENT, 0, 1, 0},
    {"Engine Rez", "Engine", FF_TYPE_OPTION, 0, std::size(ResolutionScales) - 1, 1},
    {"Engine FPS", "Engine", FF_TYPE_OPTION, 0, ISODatamosh::ManualRateMode, 0},
    {"Motion Quality", "Engine", FF_TYPE_OPTION, 0, 2, 0},
    {"Mix", "Engine", FF_TYPE_STANDARD, 0, 100, 100},
    {"Script Action", "Engine", FF_TYPE_EVENT, 0, 1, 0},
    {"Button Code", "Engine", FF_TYPE_STANDARD, 0, 127, 32},
    {"Button Held", "Engine", FF_TYPE_BOOLEAN, 0, 1, 0},
    {"Channel", "Engine", FF_TYPE_STANDARD, 1, 16, 1},
    {"Mosh Mode", "Engine", FF_TYPE_STANDARD, 0, 0, 0}, // Inert legacy name; Live Mosh is permanent.
    {"Codec Quality", "Engine", FF_TYPE_OPTION, 0, 2, 0},
    {"Engine Monitor", "Engine", FF_TYPE_OPTION, 0, 0, 0},
    {"Alpha Mode", "Output", FF_TYPE_OPTION, 0, 1, 0},
    {"Output Mode", "Output", FF_TYPE_OPTION, 0, 2, 0},
    {"M+S Blend", "Output", FF_TYPE_OPTION, 0, 12, 3},
}};

using Plugin = ISODatamosh;
static_assert(Plugin::CoreMotion == 428 && Plugin::HelpAttribute == 429 &&
              Plugin::HelpDescription == 430 && Plugin::HelpVersion == 431 && Plugin::ParameterCount == 432);
static_assert(Plugin::ScriptDirection == 433 && Plugin::ParameterCount == ISO_SHARED_HOST_PARAMETER_COUNT);
static_assert(Plugin::FirstSharedParameter == ISO_SHARED_BAY1_BASE);
static_assert(Plugin::FirstExtraBay + 6 == ISO_SHARED_BAY2_BASE);
static_assert(Plugin::FirstExtraBay + 6 + ISO_SHARED_PARAMETER_COUNT + 6 == ISO_SHARED_BAY3_BASE);
static_assert(Plugin::ParameterCount <= 512, "Resolume counts hidden controls toward its 512-parameter limit");

constexpr const char* BayGroups[] = {
    "Mosh Mods - Bay 1", "Mosh Mods - Bay 2",
    "Mosh Mods - Bay 3"
};
static_assert(std::size(BayGroups) == iso::ModBayCount);
constexpr unsigned BayCommon[] = {Plugin::Experiment, Plugin::TriggerScript, Plugin::ThresholdEnabled,
                                  Plugin::RandomThresh, Plugin::RandomBurst, Plugin::ModMix};
constexpr unsigned BayStride = std::size(BayCommon) + ISO_SHARED_PARAMETER_COUNT;
unsigned bayOf(unsigned index) {
    if (index < Plugin::FirstExtraBay || index >= Plugin::FirstSignalFlow) return 0;
    return 1 + (index - Plugin::FirstExtraBay) / BayStride;
}
unsigned firstBayEquivalent(unsigned index) {
    if (!bayOf(index)) return index;
    const unsigned offset = (index - Plugin::FirstExtraBay) % BayStride;
    return offset < std::size(BayCommon) ? BayCommon[offset]
          : Plugin::FirstSharedParameter + offset - std::size(BayCommon);
}

const ParameterSpec& legacyScriptControl(unsigned control) {
    return LegacySpecs[22 + (control - Plugin::ScriptLength)];
}
const auto Specs = [] {
    std::array<ParameterSpec, Plugin::ParameterCount> specs{};
    // Map the historical specs into the current contiguous host groups.
    std::copy_n(LegacySpecs.begin(), 4, specs.begin() + Plugin::MoshBehavior);
    specs[Plugin::ResetTime] = {"Reset Time", "Mosh Activate", FF_TYPE_STANDARD, 0, 2, 0.1f};
    specs[Plugin::Codec] = {"Codec", "Mosh Core", FF_TYPE_OPTION, 0, 1, 0};
    std::copy_n(LegacySpecs.begin()+4, 8, specs.begin() + Plugin::Passes);
    std::copy_n(LegacySpecs.begin() + 12, 4, specs.begin() + Plugin::ResidualAmount);
    specs[Plugin::Experiment] = LegacySpecs[17];
    specs[Plugin::FreezeAll] = LegacySpecs[16];
    specs[Plugin::CutSense] = {"Detect Diff", "Cut Detection", FF_TYPE_STANDARD, 0, 100, 100};
    specs[Plugin::CutHandoff] = LegacySpecs[19];
    specs[Plugin::MotionHandoff] = {"Handoff Motion", "Cut Detection", FF_TYPE_STANDARD, 0, iso::MaxMotionHandoffSeconds, iso::DefaultMotionHandoffSeconds};
    specs[Plugin::ScriptSeed] = LegacySpecs[21];
    specs[Plugin::ScriptSeed].group = "Output";
    std::copy_n(LegacySpecs.begin() + 22, 4, specs.begin() + Plugin::ScriptLength);
    std::copy_n(LegacySpecs.begin() + 27, 2, specs.begin() + Plugin::DriftX);
    specs[Plugin::Scale] = {"Scale", "Mosh Drift", FF_TYPE_STANDARD, -400, 400, 0};
    std::copy_n(LegacySpecs.begin() + 29, 5, specs.begin() + Plugin::ScaleDriftX);
    std::copy_n(LegacySpecs.begin() + 35, 7, specs.begin() + Plugin::CaptureOnly);
    specs[Plugin::MotionSource] = LegacySpecs[34];
    specs[Plugin::RefreshInterval] = LegacySpecs[42];
    specs[Plugin::RandomRefresh] = LegacySpecs[43];
    specs[Plugin::MotionSense] = LegacySpecs[44];
    specs[Plugin::MotionRate] = LegacySpecs[45];
    specs[Plugin::StaleThreshold] = {"Stale Thresh", "Live Refresh", FF_TYPE_STANDARD, 0, 100, iso::DefaultStaleThresholdPercent};
    specs[Plugin::StaleDelay] = {"Stale Hold", "Live Refresh", FF_TYPE_STANDARD, 0, iso::MaxStaleSeconds, iso::DefaultStaleHoldSeconds};
    specs[Plugin::StaleFade] = {"Stale Fade", "Live Refresh", FF_TYPE_STANDARD, 0, iso::MaxStaleSeconds, iso::DefaultStaleFadeSeconds};
    std::copy_n(LegacySpecs.begin() + 46, 7, specs.begin() + Plugin::SliceMode);
    std::copy_n(LegacySpecs.begin() + 53, 2, specs.begin() + Plugin::MoshResolution);
    specs[Plugin::ManualMaxFps] = {"Manual Max FPS", "Engine", FF_TYPE_STANDARD, 1, 120, 30};
    specs[Plugin::MotionQuality] = LegacySpecs[55];
    specs[Plugin::Mix] = LegacySpecs[56];
    // Group trailing inert slots with Output to keep the host section contiguous.
    specs[Plugin::Mix].group = specs[Plugin::MotionSource].group = "Output";
    std::copy_n(LegacySpecs.begin() + 57, 2, specs.begin() + Plugin::ScriptAction);
    specs[Plugin::ScriptAction].group = specs[Plugin::ScriptButtonCode].group = "Output";
    std::copy_n(LegacySpecs.begin() + 59, 2, specs.begin() + Plugin::ScriptButtonHeld);
    specs[Plugin::LegacyMode] = LegacySpecs[61];
    specs[Plugin::LegacyMode].group = "Output";
    specs[Plugin::CodecDetail] = LegacySpecs[62];
    // Swap with the hidden Core Motion slot so every other visible index stays fixed.
    specs[Plugin::CoreMotion] = LegacySpecs[18];
    specs[Plugin::CoreMotion].group = "Engine";
    specs[Plugin::OutputFps] = LegacySpecs[63];
    std::copy(LegacySpecs.begin() + 64, LegacySpecs.end(), specs.begin() + Plugin::OutputAlpha);
    specs[Plugin::LegacyActivateScript] = {"Reserved 20", "Output", FF_TYPE_STANDARD, 0, 0, 0};
    specs[Plugin::ResetScript] = LegacySpecs[20]; // Original Reset Script registration.
    specs[Plugin::TriggerScript] = {"Trigger Script", "Mosh Mods", FF_TYPE_EVENT, 0, 1, 0};
    specs[Plugin::ThresholdEnabled] = {"Latch", "Mosh Mods", FF_TYPE_BOOLEAN, 0, 1, 1};
    specs[Plugin::RandomThresh] = {"Latch Random", "Mosh Mods", FF_TYPE_STANDARD, 0, 100, 0};
    specs[Plugin::ModMix] = {"Mod Mix", "Mosh Mods", FF_TYPE_STANDARD, 0, 100, 100};
    specs[Plugin::RandomBurst] = {"Latch Burst", "Mosh Mods", FF_TYPE_STANDARD, 1, 120, 10};
    specs[Plugin::MaskRefresh] = {"Mask Refresh", "Live Refresh", FF_TYPE_OPTION, 0, 2, 0};
    specs[Plugin::MaskThreshold] = {"Mask Thresh", "Live Refresh", FF_TYPE_STANDARD, 0, 100, 25};
    specs[Plugin::CutDetect] = {"Detect Cut", "Cut Detection", FF_TYPE_BOOLEAN, 0, 1, 1};
    for(unsigned i=0;i<ISO_SHARED_PARAMETER_COUNT;++i) {
        const auto* c=iso::sharedControl(i);
        specs[Plugin::FirstSharedParameter+i]={c->registeredName,"Mosh Mods",
            c->optionCount?FF_TYPE_OPTION:FF_TYPE_STANDARD,
            c->minimum,c->maximum,c->initial};
    }
    for (unsigned i=Plugin::Experiment; i<Plugin::FirstExtraBay; ++i)
        specs[i].group=BayGroups[0];
    for (unsigned i=Plugin::FirstExtraBay; i<Plugin::FirstSignalFlow; ++i) {
        specs[i]=specs[firstBayEquivalent(i)];
        specs[i].group=BayGroups[bayOf(i)];
    }
    // Apply Bay 1 labels after copying the common specs into the other bays.
    specs[Plugin::Experiment].name = "B1 Mod";
    specs[Plugin::TriggerScript].name = "B1 Trigger";
    specs[Plugin::ThresholdEnabled].name = "B1 Latch";
    specs[Plugin::RandomThresh].name = "B1 Latch Random";
    specs[Plugin::RandomBurst].name = "B1 Latch Burst";
    specs[Plugin::ModMix].name = "B1 Mod Mix";
    constexpr auto signalFlow = "Mosh Mods - Signal Flow";
    specs[Plugin::SignalFlowStage1] = {"Stage 1", signalFlow, FF_TYPE_OPTION, 0, 0, 0};
    specs[Plugin::SignalFlowStage2] = {"Stage 2", signalFlow, FF_TYPE_OPTION, 0, 0, 0};
    specs[Plugin::SignalFlowStage3] = {"Stage 3", signalFlow, FF_TYPE_OPTION, 0, 0, 0};
    specs[Plugin::BayOrder] = {"Bays Order", signalFlow, FF_TYPE_OPTION, 0, static_cast<float>(iso::BayRoutes.size() - 1), 0};
    specs[Plugin::BayMix] = {"Bays Mix", signalFlow, FF_TYPE_STANDARD, 0, 100, 100};
    specs[Plugin::SignalOrder] = {"Signal Order", signalFlow, FF_TYPE_OPTION, 0, static_cast<float>(iso::SignalRoutes.size() - 1), 0};
    specs[Plugin::RandomB1] = {"Random Bay1", signalFlow, FF_TYPE_EVENT, 0, 1, 0};
    specs[Plugin::RandomB2] = {"Random Bay2", signalFlow, FF_TYPE_EVENT, 0, 1, 0};
    specs[Plugin::RandomB3] = {"Random Bay3", signalFlow, FF_TYPE_EVENT, 0, 1, 0};
    specs[Plugin::RandomAllBays] = {"Random All", signalFlow, FF_TYPE_EVENT, 0, 1, 0};
    specs[Plugin::EngineType] = {"Engine Type", "Engine", FF_TYPE_OPTION, 0, 1, 1};
    specs[Plugin::EngineStatus] = {"Engine Status", "Engine", FF_TYPE_OPTION, 0, 0, 0};
    specs[Plugin::HelpAttribute] = {"Attribute", "Help", FF_TYPE_OPTION, 0, 0, 0};
    specs[Plugin::HelpDescription] = {"Description", "Help", FF_TYPE_OPTION, 0, 0, 0};
    specs[Plugin::HelpVersion] = {"Plugin Version", "Help", FF_TYPE_OPTION, 0, 0, 0};
    return specs;
}();

const iso::SharedControlSpec* sharedControl(unsigned index) {
    index = firstBayEquivalent(index);
    return index >= Plugin::FirstSharedParameter && index < Plugin::FirstExtraBay
        ? iso::sharedControl(index - Plugin::FirstSharedParameter) : nullptr;
}

struct MenuOption { int id; const char* label; };
constexpr MenuOption ScriptOptions[] = {
#define SCRIPT_OPTION(id, label) {id, label},
#include "ScriptOptions.inc"
#undef SCRIPT_OPTION
};
static_assert(std::size(ScriptOptions) == 144);

const MenuOption* scriptOption(int id) {
    for (const auto& option : ScriptOptions) if (option.id == id) return &option;
    return nullptr;
}

constexpr const char* PassNames[] = {"1", "2", "3", "4"};
static_assert(std::size(PassNames) == iso::MaxPasses);
const char* const BehaviorNames[] = {"Continuous", "On Trigger"};
// Values 0 and 3 belonged to retired choices and still restore as Rows.
constexpr MenuOption SliceAxes[] = {{1, "Rows"}, {2, "Columns"}, {4, "Radial"}};
const char* const SliceModeNames[] = {"Auto Trigger", "Manual Trigger"};
// Menu order is independent of the mode values stored in presets.
constexpr iso::SliceTriggerMode SliceModeOrder[] = {iso::SliceTriggerMode::Manual, iso::SliceTriggerMode::Auto};
const char* const DirectionNames[] = {"Forward", "Backward", "Ping-Pong", "Ping-Pong Delay"};
constexpr const char* MaskModes[] = {"Off", "Only Brights", "Only Darks"};
const char* const OutputNames[] = {"Only Mosh", "Mosh + Source (M+S)", "Source/Alpha + Mosh"};
const char* const OutputBlendNames[] = {"Darken", "Multiply", "Burn", "Lighten", "Screen", "Add", "Dodge",
    "Overlay", "Soft Light", "Hard Light", "Subtract", "Difference", "Exclusion"};
const char* const AlphaNames[] = {"Opaque", "Input Alpha"};
const char* const MotionQualityNames[] = {"Full", "Balanced", "Fast"};
const char* const CodecDetailNames[] = {"Full", "Medium", "Low"};
const char* const CodecNames[] = {"MPEG-4 Part 2", "MPEG-2"};
constexpr int BlockedReading = -4;

const char* adjustedEngineLabel(iso::GpuSupport status, iso::GeometryAdjustment adjustment) {
    // Immutable storage is required: FFGL polls the published atomic pointer
    // from a different thread while the render thread updates this state.
    static constexpr const char* cpu[]{"CPU engine active",
        "CPU engine active · Width limited to 8190", "CPU engine active · Height limited to 8190",
        "CPU engine active · Width and height limited to 8190"};
#if defined(ISO_METAL_CODECS)
    static constexpr const char* gpu[]{"GPU engine active (Metal)",
        "GPU engine active (Metal) · Width limited to 8190", "GPU engine active (Metal) · Height limited to 8190",
        "GPU engine active (Metal) · Width and height limited to 8190"};
#else
    static constexpr const char* gpu[]{"GPU engine active (OpenGL)",
        "GPU engine active (OpenGL) · Width limited to 8190", "GPU engine active (OpenGL) · Height limited to 8190",
        "GPU engine active (OpenGL) · Width and height limited to 8190"};
#endif
    if (status == iso::GpuSupport::Compatibility) return cpu[static_cast<unsigned>(adjustment)];
    if (status == iso::GpuSupport::Ready) return gpu[static_cast<unsigned>(adjustment)];
    // A fallback reason has priority; the geometry detail remains in the log.
    return iso::gpuSupportLabel(status);
}

enum class EngineLabelKind : unsigned { Waiting, Route, Input, Cpu, PreparingGpu, PreparingMod, FailedMod, TemporalBypass, PreparingCodec, GpuStalled, CpuStalled, GpuFallback, RecoverGpu, RecoverSync, RecoveryBlocked, PreparingCpu, RecoverCpu };
constexpr std::uint64_t engineLabelToken(EngineLabelKind kind, unsigned reason = 0,
                                        unsigned adjustment = 0, unsigned bayMask = 0,
                                        unsigned mod = 0) noexcept {
    return static_cast<unsigned>(kind) | (std::uint64_t(reason & 255u) << 8) |
           (std::uint64_t(adjustment & 3u) << 16) | (std::uint64_t(bayMask & 7u) << 18) |
           (std::uint64_t(mod & 65535u) << 24);
}
void formatEngineLabel(std::uint64_t token, char* destination, std::size_t capacity) {
    const auto kind = static_cast<EngineLabelKind>(token & 255u);
    const unsigned reason = unsigned((token >> 8) & 255u);
    const unsigned adjustment = unsigned((token >> 16) & 3u);
    const unsigned mask = unsigned((token >> 18) & 7u);
    const unsigned mod = unsigned((token >> 24) & 65535u);
    const char* label = "Waiting for input";
    switch (kind) {
    case EngineLabelKind::Route:
        label = adjustedEngineLabel(static_cast<iso::GpuSupport>(reason),
                                    static_cast<iso::GeometryAdjustment>(adjustment)); break;
    case EngineLabelKind::Input:
        label = iso::geometryWarning(static_cast<iso::GeometryBlock>(reason));
        if (!label) label = "Invalid input";
        break;
    case EngineLabelKind::Cpu:
        label = iso::cpuErrorLabel(static_cast<iso::CpuError>(reason));
        if (!label) label = "CPU engine active";
        break;
    case EngineLabelKind::PreparingGpu: label="Preparing GPU"; break;
    case EngineLabelKind::PreparingCodec: label="Preparing codec"; break;
    case EngineLabelKind::RecoverGpu: label="Recovering GPU"; break;
    case EngineLabelKind::RecoverSync: label="Recovering sync"; break;
    case EngineLabelKind::RecoveryBlocked: label="Recovery blocked"; break;
    case EngineLabelKind::GpuStalled: label="GPU stalled (holding last frame)"; break;
    case EngineLabelKind::CpuStalled: label="CPU stalled"; break;
    case EngineLabelKind::PreparingCpu: label="Preparing CPU"; break;
    case EngineLabelKind::RecoverCpu: label="Recovering CPU"; break;
    case EngineLabelKind::TemporalBypass: label="Sync failure (source passthru)"; break;
    case EngineLabelKind::GpuFallback: label=iso::gpuFailureLabel(static_cast<iso::GpuFailure>(reason)); break;
    case EngineLabelKind::PreparingMod: {
        if (mask && !(mask & (mask - 1u))) {
            const auto* option = scriptOption(static_cast<int>(mod));
            std::snprintf(destination, capacity, "Preparing Mod: %s", option ? option->label : "Unknown");
        } else {
            char bays[24]{}; std::size_t used = 0;
            for (unsigned bay = 0; bay < iso::ModBayCount; ++bay) if (mask & (1u << bay))
                used += std::snprintf(bays + used, sizeof(bays) - used, "%sB%u", used ? ", " : "", bay + 1);
            std::snprintf(destination, capacity, "Preparing Mods: %s", bays);
        }
        return;
    }
    case EngineLabelKind::FailedMod: {
        unsigned bay = 0; while (bay + 1 < iso::ModBayCount && !(mask & (1u << bay))) ++bay;
        const auto* option = scriptOption(static_cast<int>(mod));
        std::snprintf(destination, capacity, "B%u Mod failed: %s", bay + 1, option ? option->label : "Unknown");
        return;
    }
    case EngineLabelKind::Waiting: break;
    }
    std::snprintf(destination, capacity, "%s", label);
}

void traceDeliveredMods(const iso::GpuModDelivery& previous,const iso::GpuModDelivery& delivered) noexcept {
    if(!iso::gpuModTraceEnabled())return;
    try {
        for(unsigned bay=0;bay<iso::ModBayCount;++bay) {
            if(!delivered.revisions[bay] || (delivered.traceSession==previous.traceSession &&
               delivered.revisions[bay]==previous.revisions[bay]))continue;
            const auto line=iso::gpuModTraceLine("first-delivered",delivered.traceSession,bay,
                delivered.ids[bay],delivered.appliedSerials[bay],delivered.revisions[bay]);
            FFGLLog::LogToHost(line.c_str());
        }
    } catch(...) {} // Logging cannot interrupt acceptance of a valid frame.
}

const char* monitorStatusText(int reading) {
    switch (reading) {
    case BlockedReading: return "0.0 fps";
    case iso::EngineFpsMeter::Measuring: return "Measuring fps...";
    case iso::EngineFpsMeter::Waiting: return "Waiting for input";
    case iso::EngineFpsMeter::Idle: return "Idle";
    default: return nullptr;
    }
}

const char* const MotionSourceNames[] = {"Live", "Recorded Loop"};
const char* const MotionLoopDirectionNames[] = {"Forward", "Reverse", "Ping-Pong"};
const char* optionName(unsigned parameter, int value) {
    if(const auto* c=sharedControl(parameter)) {
        const int element=value-static_cast<int>(c->minimum);
        return element>=0 && static_cast<unsigned>(element)<c->optionCount?c->options[element]:"";
    }
    switch (firstBayEquivalent(parameter)) {
    case ISODatamosh::BayOrder: return iso::BayRoutes[value].name;
    case ISODatamosh::SignalFlowStage1: return "B1: Off";
    case ISODatamosh::SignalFlowStage2: return "B2: Off";
    case ISODatamosh::SignalFlowStage3: return "B3: Off";
    case ISODatamosh::Passes: return PassNames[value - 1];
    case ISODatamosh::MoshBehavior: return BehaviorNames[value];
    case ISODatamosh::SliceMode: return SliceModeNames[value];
    case ISODatamosh::PatternDirection: return DirectionNames[value];
    case ISODatamosh::MaskRefresh: return MaskModes[value];
    case ISODatamosh::OutputAlpha: return AlphaNames[value];
    case ISODatamosh::OutputMode: return OutputNames[value];
    case ISODatamosh::OutputBlend: return OutputBlendNames[value];
    case ISODatamosh::ProcessRate: return value == 0 ? "Auto" : "Manual";
    case ISODatamosh::MotionQuality: return MotionQualityNames[value];
    case ISODatamosh::CodecDetail: return CodecDetailNames[value];
    case ISODatamosh::Codec: return CodecNames[value];
    case ISODatamosh::EngineType: return value ? "GPU" : "CPU";
    case ISODatamosh::EngineStatus: return "Waiting for input";
    case ISODatamosh::HelpAttribute: return iso::help::text(0).attribute;
    case ISODatamosh::HelpDescription: return iso::help::text(0).description;
    case ISODatamosh::HelpVersion: return PublicReleaseVersion;
    case ISODatamosh::OutputFps: return "Waiting for input";
    case ISODatamosh::MotionSource: return MotionSourceNames[value];
    case ISODatamosh::SignalOrder: return iso::SignalRoutes[value].name;
    case ISODatamosh::MotionLoopDirection: return MotionLoopDirectionNames[value];
    case ISODatamosh::Experiment: {
        const auto* option = scriptOption(value);
        return option ? option->label : "Off";
    }
    default: return "";
    }
}

bool integerParameter(unsigned parameter) {
    if(const auto* c=sharedControl(parameter)) return c->integer;
    return parameter == ISODatamosh::ScriptSeed || parameter == ISODatamosh::ScriptLength ||
           firstBayEquivalent(parameter) == ISODatamosh::RandomBurst || parameter == ISODatamosh::MotionGrid ||
           parameter == ISODatamosh::MotionLoopLength;
}

bool retiredParameter(unsigned parameter) {
    // A small set of compatibility fields remains inert. Removed per-script
    // banks are not registered; hidden fields still consume Resolume's budget.
    if (parameter == Plugin::LegacyActivateScript) return true;
    if (parameter == Plugin::CoreMotion || parameter == Plugin::ResetScript) return true;
    return (parameter == Plugin::ScriptSeed || (parameter >= Plugin::ScriptLength && parameter <= Plugin::ScriptPercent)) || parameter == ISODatamosh::MotionSource || parameter == ISODatamosh::LegacyMode || parameter == ISODatamosh::Mix || (parameter == Plugin::ScriptAction || parameter == Plugin::ScriptButtonCode || parameter == Plugin::ScriptButtonHeld || parameter == Plugin::ScriptChannel);
}

// Capture-only is intentionally excluded: it must not reject queued visuals or
// bypass Engine Rate. Its persistent press token travels on the next regular capture.
bool sameProcessingGeneration(const iso::Parameters& first, const iso::Parameters& second) {
    for (unsigned bay=0; bay<iso::ModBayCount; ++bay) {
        const auto& a=first.mod(bay);
        const auto& b=second.mod(bay);
        if (a.experiment != b.experiment || a.script.seed != b.script.seed ||
            a.script.resetSerial != b.script.resetSerial) return false;
    }
    return first.resetCrossfade == second.resetCrossfade &&
           first.motionQuality == second.motionQuality && first.codecDetail == second.codecDetail &&
           first.codec == second.codec &&
           first.freezeAllState == second.freezeAllState &&
           first.mosh.captureLoopState == second.mosh.captureLoopState &&
           first.mosh.playbackLoopState == second.mosh.playbackLoopState;
}

bool internalOption(const char* name, bool defaultValue) {
    const char* value = std::getenv(name);
    return value && *value ? std::strcmp(value, "0") != 0 : defaultValue;
}

// Capture and presentation preserve the established alpha/scaling behavior.
// GpuColorPipeline supplies exact integer input/output color conversion;
// temporal prediction, scripts and packet repetition stay in the native codec.
constexpr const char* VertexShader = R"GLSL(#version 330 core
out vec2 uv;
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";

constexpr const char* FragmentShader = R"GLSL(#version 330 core
in vec2 uv;
uniform sampler2D firstImage;
uniform vec2 maxUV;
uniform int operation;
uniform int sourceAlpha;
out vec4 color;
void main() {
    vec4 first = texture(firstImage, uv * maxUV);
    if (operation == 0) {
        // Resolume input is premultiplied; the codec receives straight RGB.
        vec3 straight = first.a > 0.00001 ? first.rgb / first.a : vec3(0.0);
        color = vec4(clamp(straight, 0.0, 1.0), clamp(first.a, 0.0, 1.0));
    } else if (operation == 1) {
        // Alpha travels with its matching processed RGB. One upload preserves
        // instant Alpha Mode changes, including while holding a prior output.
        float a = sourceAlpha == 1 ? first.a : 1.0;
        color = vec4(first.rgb * a, a);
    } else {
        color = first; // Full precision current-input bypass while warming up.
    }
}
)GLSL";

// Input Alpha is independent of the codec's resolution and frame rate. This
// separate final-draw program samples only mosh RGB and the matched original alpha;
// Only Mosh never invokes the color compositor, even with Input Alpha enabled.
constexpr const char* SourceAlphaFragmentShader = R"GLSL(#version 330 core
in vec2 uv;
uniform sampler2D moshImage;
uniform sampler2D sourceImage;
uniform vec2 sourceMaxUV;
out vec4 color;
void main() {
    vec2 halfTexel = 0.5 / vec2(textureSize(sourceImage, 0));
    vec2 sourceUV = clamp(uv * sourceMaxUV, halfTexel, sourceMaxUV - halfTexel);
    float a = clamp(texture(sourceImage, sourceUV).a, 0.0, 1.0);
    color = vec4(texture(moshImage, uv).rgb * a, a);
}
)GLSL";

// Lazily compiled only for combined outputs; no full-resolution copies or passes.
constexpr const char* CompositeFragmentShader = R"GLSL(#version 330 core
in vec2 uv;
uniform sampler2D moshImage;
uniform sampler2D sourceImage;
uniform vec2 sourceMaxUV;
uniform int sourceAlpha;
uniform int blendMode;
uniform int outputMode;
uniform float refreshMix;
out vec4 color;

// Source is the backdrop; mosh is the upper layer. Standard separable modes
// and source-over composition follow W3C Compositing and Blending Level 1.
// Add/Subtract use bounded component arithmetic in that same order.
float blendChannel(float b, float s) {
    if (blendMode == 0) return min(b, s);
    if (blendMode == 1) return b * s;
    if (blendMode == 2) { // Color Burn: guard singular endpoints explicitly.
        if (b >= 1.0) return 1.0;
        if (s <= 0.0) return 0.0;
        return 1.0 - min(1.0, (1.0 - b) / s);
    }
    if (blendMode == 3) return max(b, s);
    if (blendMode == 4) return b + s - b * s;
    if (blendMode == 5) return min(1.0, b + s);
    if (blendMode == 6) { // Color Dodge.
        if (b <= 0.0) return 0.0;
        if (s >= 1.0) return 1.0;
        return min(1.0, b / (1.0 - s));
    }
    if (blendMode == 7) return b <= 0.5 ? 2.0*b*s : 1.0 - 2.0*(1.0-b)*(1.0-s);
    if (blendMode == 8) {
        if (s <= 0.5) return b - (1.0 - 2.0*s)*b*(1.0-b);
        float d = b <= 0.25 ? ((16.0*b-12.0)*b+4.0)*b : sqrt(b);
        return b + (2.0*s-1.0)*(d-b);
    }
    if (blendMode == 9) return s <= 0.5 ? 2.0*b*s : 1.0 - 2.0*(1.0-b)*(1.0-s);
    if (blendMode == 10) return max(0.0, b - s);
    if (blendMode == 11) return abs(b - s);
    return b + s - 2.0*b*s; // Exclusion (12).
}
void main() {
    // The borrowed current host texture is full resolution. Clamp to valid
    // texel centers so padded hardware texels cannot bleed into the source.
    vec2 halfTexel = 0.5 / vec2(textureSize(sourceImage, 0));
    vec2 sourceUV = clamp(uv * sourceMaxUV, halfTexel, sourceMaxUV - halfTexel);
    vec4 source = texture(sourceImage, sourceUV); // Premultiplied host source.
    vec4 mosh = texture(moshImage, uv);            // Straight processing RGB.
    float sa = clamp(source.a, 0.0, 1.0);
    // Reuse the full-resolution source sample for mosh coverage as well.
    float ma = sourceAlpha == 1 ? sa : 1.0;
    vec3 sourcePremult = sa > 0.0 ? source.rgb : vec3(0.0);
    vec3 m = clamp(mosh.rgb, 0.0, 1.0);
    float a = sa + ma * (1.0 - sa);
    if (outputMode == 0) {
        color = vec4(m * ma, ma);
    } else if (outputMode == 2) {
        // Normal source-over: no call to the blend-mode function.
        color = vec4(sourcePremult + m * ma * (1.0 - sa), a);
    } else {
        vec3 b = sa > 0.0 ? clamp(sourcePremult / sa, 0.0, 1.0) : vec3(0.0);
        vec3 blend = vec3(blendChannel(b.r,m.r), blendChannel(b.g,m.g), blendChannel(b.b,m.b));
        // Blending acts only where both layers cover the pixel, preserving
        // each layer's non-overlap and returning premultiplied RGBA to the host.
        vec3 c = sourcePremult * (1.0 - ma) + m * ma * (1.0 - sa) + blend * (ma * sa);
        color = vec4(c, a);
    }
    if (refreshMix > 0.0) color = mix(color, source, refreshMix);
}
)GLSL";

GLuint compileShader(GLenum type, const char* source) {
    GLuint shader = glCreateShader(type);
    if (!shader) return 0;
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        std::array<char, 2048> message{};
        glGetShaderInfoLog(shader, static_cast<GLsizei>(message.size()), nullptr, message.data());
        FFGLLog::LogToHost(message.data());
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

GLuint createProgram(const char* fragmentSource = FragmentShader) {
    GLuint vertex = compileShader(GL_VERTEX_SHADER, VertexShader);
    if (!vertex) return 0;
    GLuint fragment = compileShader(GL_FRAGMENT_SHADER, fragmentSource);
    if (!fragment) { glDeleteShader(vertex); return 0; }
    GLuint program = glCreateProgram();
    if (program) {
        glAttachShader(program, vertex);
        glAttachShader(program, fragment);
        glLinkProgram(program);
        GLint ok = 0;
        glGetProgramiv(program, GL_LINK_STATUS, &ok);
        if (!ok) {
            std::array<char, 2048> message{};
            glGetProgramInfoLog(program, static_cast<GLsizei>(message.size()), nullptr, message.data());
            FFGLLog::LogToHost(message.data());
            glDeleteProgram(program);
            program = 0;
        }
    }
    glDeleteShader(vertex);
    glDeleteShader(fragment);
    return program;
}

} // namespace

unsigned ISODatamosh::ScriptParameter(int script, unsigned control) {
    iso::SharedField field;
    switch(control) {
    case ScriptLength: field=iso::SharedField::Length; break;
    case ScriptAmount: field=iso::SharedField::Amount; break;
    case ScriptThreshold: field=iso::SharedField::Threshold; break;
    case ScriptPercent: field=iso::SharedField::Percent; break;
    case ScriptFeedback: field=iso::SharedField::Feedback; break;
    case ScriptDirection: field=iso::SharedField::Direction; break;
    default: return ParameterCount;
    }
    const unsigned slot=iso::sharedLegacySlot(script,field);
    return slot<ISO_SHARED_PARAMETER_COUNT?FirstSharedParameter+slot:ParameterCount;
}

unsigned ISODatamosh::SharedParameter(int script, unsigned ordinal) {
    const auto* binding=iso::sharedBinding(script,ordinal);
    return binding?FirstSharedParameter+binding->slot:ParameterCount;
}

unsigned ISODatamosh::BayParameter(unsigned bay, unsigned first) {
    if (bay >= iso::ModBayCount || first >= ParameterCount) return ParameterCount;
    if (!bay) return first;
    const unsigned base = FirstExtraBay + (bay-1)*BayStride;
    if (first>=FirstSharedParameter && first<FirstExtraBay)
        return base + std::size(BayCommon) + first - FirstSharedParameter;
    for (unsigned i=0; i<std::size(BayCommon); ++i)
        if (BayCommon[i]==first) return base+i;
    return ParameterCount;
}

ISODatamosh::ISODatamosh() {
    SetMinInputs(1);
    SetMaxInputs(1);
    // Metadata-only prototype creation must not allocate GL or start a thread.
    for (unsigned i = 0; i != ParameterCount; ++i) {
        const auto& spec = Specs[i];
        const unsigned canonical = firstBayEquivalent(i);
        const unsigned bay = bayOf(i);
        std::string registered = spec.name;
        if (bay) {
            const std::string prefix = "B" + std::to_string(bay+1) + " ";
            if (sharedControl(i)) registered.replace(0, 3, prefix); // All bay slot names start with "B1 ".
            else registered = prefix + (canonical==TriggerScript ? "Trigger" : spec.name);
        }
        values_[i].store(spec.initial, std::memory_order_relaxed);
        if (spec.type == FF_TYPE_OPTION) {
            const unsigned count = canonical == Experiment ? static_cast<unsigned>(std::size(ScriptOptions))
                : i == ProcessRate ? 2u
                : i == RefreshPattern ? static_cast<unsigned>(std::size(SliceAxes))
                : static_cast<unsigned>(spec.maximum - spec.minimum) + 1;
            SetOptionParamInfo(i, registered.c_str(), count, spec.initial);
            if (i == Passes || i == ProcessRate || i == BayOrder || i == SignalOrder || sharedControl(i)) SetParamRange(i, spec.minimum, spec.maximum);
            for (unsigned j = 0; j != count; ++j) {
                if (canonical == Experiment || i == RefreshPattern) {
                    const auto& option = canonical == Experiment ? ScriptOptions[j] : SliceAxes[j];
                    SetParamElementInfo(i, j, option.label, static_cast<float>(option.id));
                } else if (i == MoshResolution) {
                    const auto& scale = ResolutionScales[j];
                    const std::string label = std::to_string(scale.numerator) + "/" + std::to_string(scale.denominator);
                    SetParamElementInfo(i, j, label.c_str(), static_cast<float>(j));
                } else {
                    const int optionValue = i == ProcessRate && j == 1 ? static_cast<int>(ManualRateMode)
                        : i == EngineType ? 1 - static_cast<int>(j) // GPU first, preserve stored GPU=1 and CPU=0.
                        : i == SliceMode ? static_cast<int>(SliceModeOrder[j])
                        : static_cast<int>(spec.minimum) + static_cast<int>(j);
                    SetParamElementInfo(i, j, optionName(i, optionValue), static_cast<float>(optionValue));
                }
            }
        } else {
            SetParamInfo(i, registered.c_str(), spec.type, spec.initial);
            // Match FFGL SDK's ParamRange helper: STANDARD initially clamps its
            // default to0..1, while custom ranges use actual host-side values.
            if (auto* info = FindParamInfo(i)) info->defaultFloatVal = spec.initial;
            SetParamRange(i, spec.minimum, spec.maximum);
        }
        SetParamGroup(i, spec.group);
        SetParamDisplayName(i, spec.name, false);
        SetParamVisibility(i, !retiredParameter(i), false);
    }
    for (unsigned bay=0; bay<iso::ModBayCount; ++bay) updateBayControls(bay, false);
    updateSignalFlowReadouts(false);
}

void ISODatamosh::updateBayControls(unsigned bay, bool raiseEvent) {
    const int selected = static_cast<int>(values_[BayParameter(bay,Experiment)].load());
    for (unsigned common : BayCommon)
        if (common != Experiment) SetParamVisibility(BayParameter(bay,common),selected!=0,raiseEvent);
    for (unsigned slot=0; slot<ISO_SHARED_PARAMETER_COUNT; ++slot) {
        const unsigned index=BayParameter(bay,FirstSharedParameter+slot);
        const auto* binding=iso::sharedBindingForSlot(selected,slot);
        SetParamDisplayName(index,binding ? binding->name : GetParamName(index),raiseEvent);
        SetParamVisibility(index,binding!=nullptr,raiseEvent);
        if (binding && binding->options) {
            const unsigned count=iso::sharedControl(slot)->optionCount;
            std::vector<std::string> names(binding->options,binding->options+count);
            std::vector<float> ids(count);
            for (unsigned i=0;i<count;++i) ids[i]=float(i);
            SetParamElements(index,std::move(names),ids,raiseEvent);
        }
    }
}

void ISODatamosh::updateModMenus() {
    std::array<int,iso::ModBayCount> selections{};
    for (unsigned bay=0;bay<selections.size();++bay)
        selections[bay]=static_cast<int>(values_[BayParameter(bay,Experiment)].load());
    for (unsigned bay=0;bay<selections.size();++bay) {
        std::vector<std::string> labels;
        std::vector<float> ids;
        for (const auto& option:ScriptOptions) {
            if (option.id && option.id!=selections[bay] &&
                std::find(selections.begin(),selections.end(),option.id)!=selections.end()) continue;
            labels.emplace_back(option.label);
            ids.push_back(static_cast<float>(option.id));
        }
        SetParamElements(BayParameter(bay,Experiment),std::move(labels),ids,true);
    }
}

void ISODatamosh::describe(HelpSession session, unsigned index, unsigned mod) {
    help_.offer(session, [=] { return iso::help::route(index, mod); });
}

FFResult ISODatamosh::selectMod(unsigned bay, float value, HelpSession session) {
    std::lock_guard<std::mutex> guard(modSelectionMutex_);
    const unsigned index=BayParameter(bay,Experiment);
    value=std::round(value);
    if (value==61) value=59; // Former Stop XY.
    if (value<0 || value>ISO_SCRIPT_MAX_ID || !scriptOption(static_cast<int>(value))) value=0;
    if (values_[index].load()==value) return FF_SUCCESS;
    for (unsigned other=0;value && other<iso::ModBayCount;++other) {
        if (other!=bay && values_[BayParameter(other,Experiment)].load()==value) {
            RaiseParamEvent(index,FF_EVENT_FLAG_VALUE); // Correct stale automation or a cached menu.
            return FF_SUCCESS;
        }
    }
    applyModSelection(bay, static_cast<int>(value));
    updateBayControls(bay,true);
    updateModMenus();
    updateSignalFlowReadouts(true);
    if (session) describe(session, index, static_cast<unsigned>(value));
    return FF_SUCCESS;
}

void ISODatamosh::applyModSelection(unsigned bay, int incoming) {
    const unsigned index = BayParameter(bay, Experiment);
    auto& state = bays_[bay];
    const int outgoing = static_cast<int>(values_[index].load());
    for (unsigned ordinal = 0; ordinal < iso::sharedControlCount(outgoing); ++ordinal) {
        const auto& binding = *iso::sharedBinding(outgoing, ordinal);
        state.remembered[outgoing][ordinal] = values_[BayParameter(bay, FirstSharedParameter + binding.slot)].load();
    }
    state.visited.set(outgoing);
    for (unsigned ordinal = 0; ordinal < iso::sharedControlCount(incoming); ++ordinal) {
        const auto& binding = *iso::sharedBinding(incoming, ordinal);
        // Dedicated controls already have their own storage and MIDI address.
        // On startup the host may supply saved slot values before the selector.
        if (!iso::sharedControl(binding.slot)->reused || state.initialSlotWrites.test(binding.slot)) continue;
        const unsigned slotIndex = BayParameter(bay, FirstSharedParameter + binding.slot);
        const float recalled = state.visited.test(incoming) ? state.remembered[incoming][ordinal] : binding.initial;
        if (values_[slotIndex].exchange(recalled) != recalled)
            RaiseParamEvent(slotIndex, FF_EVENT_FLAG_VALUE);
    }
    state.acceptingInitialSlots = false;
    state.initialSlotWrites.reset();
    values_[index].store(static_cast<float>(incoming));
    bays_[bay].trigger.fetch_and(~uint64_t{255});
    ++bays_[bay].generation;
}

void ISODatamosh::updateSignalFlowReadouts(bool raiseEvent) {
    const unsigned order = static_cast<unsigned>(values_[BayOrder].load());
    const auto& route = iso::BayRoutes[order < iso::BayRoutes.size() ? order : 0].bays;
    for (unsigned stage = 0; stage < iso::ModBayCount; ++stage) {
        const unsigned bay = route[stage];
        const unsigned mod = static_cast<unsigned>(values_[BayParameter(bay, Experiment)].load());
        // One atomic word keeps a queried bay and its Mod name together. The
        // display text is composed in thread-local storage by the host query.
        const unsigned state = (mod << 2) | bay;
        if (signalFlowStates_[stage].exchange(state, std::memory_order_release) != state && raiseEvent)
            RaiseParamEvent(SignalFlowStage1 + stage, FF_EVENT_FLAG_ELEMENTS);
    }
}

FFResult ISODatamosh::randomizeMods(unsigned parameter, bool held, HelpSession session) {
    std::lock_guard<std::mutex> guard(modSelectionMutex_);
    const float previous = values_[parameter].exchange(held ? 1.0f : 0.0f);
    if (!held || previous > 0.5f) return FF_SUCCESS;

    if (!modRandomSeeded_) {
        // Seed lazily: prototype/metadata construction needs no randomness,
        // entropy device, render context or worker thread.
        static std::atomic<uint64_t> instanceSequence{0};
        const auto clock = static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
        modRandom_.seed(clock ^ (instanceSequence.fetch_add(0x9e3779b97f4a7c15ull) + 0x9e3779b97f4a7c15ull));
        modRandomSeeded_ = true;
    }
    std::array<int, iso::ModBayCount> before{}, selected{};
    for (unsigned bay = 0; bay < iso::ModBayCount; ++bay)
        before[bay] = selected[bay] = static_cast<int>(values_[BayParameter(bay, Experiment)].load());
    const bool all = parameter == RandomAllBays;
    std::array<int, std::size(ScriptOptions)> eligible{};
    size_t count = 0;
    if (all) {
        for (const auto& option : ScriptOptions)
            if (option.id) eligible[count++] = option.id;
        // Each bay has exactly 1/(Mod count + 1) probability of Off. Fill the
        // active positions uniformly without replacement. By symmetry every
        // individual Mod has that same per-bay probability, while active Mods
        // never repeat. Simply rejecting duplicate triples would favor Off.
        const size_t activeCount = count;
        std::uniform_int_distribution<size_t> offChoice(0, activeCount);
        for (unsigned bay = 0; bay < iso::ModBayCount; ++bay) {
            if (offChoice(modRandom_) == 0) { selected[bay] = 0; continue; }
            std::uniform_int_distribution<size_t> choose(0, count - 1);
            const size_t chosen = choose(modRandom_);
            selected[bay] = eligible[chosen];
            eligible[chosen] = eligible[--count];
        }
    } else {
        const unsigned bay = parameter - RandomB1;
        for (const auto& option : ScriptOptions) {
            bool occupied = false;
            for (unsigned other = 0; option.id && other < iso::ModBayCount; ++other)
                if (other != bay && before[other] == option.id) occupied = true;
            if (!occupied) eligible[count++] = option.id; // Off and current stay eligible.
        }
        std::uniform_int_distribution<size_t> choose(0, count - 1);
        selected[bay] = eligible[choose(modRandom_)];
    }
    bool changed = false;
    for (unsigned bay = 0; bay < iso::ModBayCount; ++bay)
        if (selected[bay] != before[bay]) { applyModSelection(bay, selected[bay]); changed = true; }
    for (unsigned bay = 0; bay < iso::ModBayCount; ++bay) {
        if (selected[bay] == before[bay]) continue;
        updateBayControls(bay, true);
        RaiseParamEvent(BayParameter(bay, Experiment), FF_EVENT_FLAG_VALUE);
    }
    if (changed) updateModMenus();
    updateSignalFlowReadouts(true);
    if (session) describe(session, parameter);
    return FF_SUCCESS;
}

ISODatamosh::~ISODatamosh() {
    // DeInitGL owns GPU cleanup. A worker is always joined before DLL unload,
    // including a host that destroys an instance after partial initialization.
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
    {
        std::lock_guard<std::mutex> guard(asyncSetterMutex_);
        asyncControlsEnabled_.store(false, std::memory_order_release);
        asyncControls_.clear();
    } // No setter can retain a worker pointer; never hold this across join.
    windowsGpu_.reset();
    windowsModCompiler_.reset();
#endif
    cpuReserved_.reset();
    worker_.reset();
}

FFResult ISODatamosh::InitGL(const FFGLViewportStruct* viewport) {
    if (!viewport || initialized_) return FF_FAIL;
    glChecks_.reset();
    if (!glChecks_.begin(0, 0)) return FF_FAIL;
    iso::GLTransferChecks::Exit glExit{glChecks_};
    transferFailures_ = 0;
    repairPending_ = repairTried_ = false;
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
    // HGLRC values can be recycled after a host reload. A new instance resolves
    // current-driver entry points again even when the numeric handle repeats.
    iso::windows::forgetComputeDispatch();
#endif
    DatamoshGLState state;
    state.prepare();
    if (glChecks_.check("init-state")) return FF_FAIL;
    program_ = createProgram();
    if (!program_) return FF_FAIL;
    glGenVertexArrays(1, &vao_);
    glGenSamplers(1, &sampler_);
    if (!vao_ || !sampler_) {
        DeInitGL();
        return FF_FAIL;
    }
    glSamplerParameteri(sampler_, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glSamplerParameteri(sampler_, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glSamplerParameteri(sampler_, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glSamplerParameteri(sampler_, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glUseProgram(program_);
    glUniform1i(glGetUniformLocation(program_, "firstImage"), 0);
    operationUniform_ = glGetUniformLocation(program_, "operation");
    uvUniform_ = glGetUniformLocation(program_, "maxUV");
    alphaUniform_ = glGetUniformLocation(program_, "sourceAlpha");
    compositeFailed_ = false;
    forceCpu_ = internalOption("ISO_DATAMOSH_FORCE_CPU", false);
    inputRequested_ = internalOption("ISO_DATAMOSH_GPU_INPUT", true);
    alphaRequested_ = internalOption("ISO_DATAMOSH_GPU_ALPHA", true);
    // Explicit reference path for diagnostics/parity comparisons. Final output
    // still uses the matched source alpha; only the redundant captured-alpha work stays.
    retainCaptureAlpha_ = internalOption("ISO_DATAMOSH_RETAIN_CAPTURE_ALPHA", false);
    uploadPbo_ = internalOption("ISO_DATAMOSH_UPLOAD_PBO", false);
    // Retention is available for host A/B tests. Preserve the shipped free
    // strategy by default: current measurements expose allocator-dependent
    // encoder slowdowns when the large packet scratch allocation stays live.
    reusePacketScratch_ = internalOption("ISO_DATAMOSH_REUSE_PACKET_SCRATCH", false);
    profiling_ = internalOption("ISO_DATAMOSH_PROFILE", false);
    detailedDiagnostics_ = internalOption("ISO_DATAMOSH_DIAGNOSTICS", false);
    schedulerReported_ = false;
    compute_.resetOptimizationDiagnostics();
    gpuFailed_ = false;
    stats_ = {};
    if (!forceCpu_) {
        std::string error;
        gpuReady_ = gpu_.initialize(error);
        if (!gpuReady_) disableGpu(error.empty() ? "GPU conversion initialization failed" : error);
    }
    if (profiling_) {
        for (auto& query : gpuQueries_) {
            glGenQueries(1, &query.first);
            glGenQueries(1, &query.last);
        }
    }
    started_ = std::chrono::steady_clock::now();
    manualModeActive_ = false;
    nextCapture_.reset();
    moshCapturePending_ = false;
    seenTrigger_ = triggerSerial_.load();
    seenScriptGeneration_ = snapshotParameters().modGeneration();
    seenCodec_ = snapshotParameters().codec;
    seenFreezeAllState_ = freezeAllState_.load();
    seenCaptureLoopState_ = captureLoopState_.load();
    seenPlaybackLoopState_ = playbackLoopState_.load();
    observedReset_ = committedReset_ = seenReset_ = resetSerial_.load();
    refreshDuration_ = 0;
    // The FFGL factory writes every registered default before calling InitGL.
    // Only subsequent explicit host writes can belong to a composition restore.
    {
        std::lock_guard<std::mutex> guard(modSelectionMutex_);
        for (auto& bay : bays_) bay.initialSlotWrites.reset();
    }
    history_.benchmark=internalOption("ISO_TEMPORAL_BENCH",false);
    history_.capacity=4;
    if(history_.benchmark){
        if(const char* depth=std::getenv("ISO_TEMPORAL_DEPTH")){
            char* end=nullptr;const long n=std::strtol(depth,&end,10);
            if(end!=depth && !*end && (!n || (n>=2 && n<=ISO_MAX_HISTORY)))history_.capacity=unsigned(n);
        }
    }
    history_.published={};history_.observed=false;
    history_.trace.start();
    char temporalLog[128];
    std::snprintf(temporalLog,sizeof(temporalLog),
        "ISO DataMosh temporal sync: %s, full-resolution history slots=%u",
        history_.capacity?"matched source":"engineering baseline",history_.capacity);
    FFGLLog::LogToHost(temporalLog);
    initialized_ = true;
    compute_.setModIntentValidator([this](unsigned bay,int id,std::uint64_t serial) {
        const auto latest=snapshotParameters();
        return latest.mod(bay).experiment==id && latest.mod(bay).script.resetSerial==serial;
    });
    computePreference_ = values_[EngineType].load() != 0;
    computeFallbackLatched_ = computeFailed_ = false;
    computeFailure_ = iso::GpuFailure::Unknown;
    computeReset_ = committedReset_;
    logicalBehavior_ = snapshotParameters().behavior;
    logicalActive_ = logicalBehavior_ == iso::Behavior::Continuous;
    logicalControlState_ = {};
    compatibilityInitialActive_ = -1;
    logicalWidth_ = logicalHeight_ = 0;
    cpuError_ = iso::CpuError::None;
    gpuStatus_ = computePreference_ ? iso::GpuSupport::Ready : iso::GpuSupport::Compatibility;
    recoverAfter_ = 0;
    inputWarning_ = nullptr;
    processingGeometry_ = {};
    publishedAdjustment_ = iso::GeometryAdjustment::None;
    processingBlocked_.store(false);
    engineStatus_.store(WaitingForEngine);
    gpuDelivered_ = false;
    deliveredMods_ = {};
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
    // Always run compute on the shared worker, including 4.3+ FFGL hosts.
    // It validates its own compute context and owns all codec GL resources.
    latePoll_ = internalOption("ISO_GL_LATE_POLL", false);
    windowsGeneration_ = 1;
    windowsModCompiler_ = iso::windows::makeWindowsModCompiler();
    windowsGpu_ = std::make_unique<iso::windows::WindowsGpuWorker>();
    windowsGpu_->setModCompiler(windowsModCompiler_);
    windowsDeliveredModRevisions_ = {};
    FFGLLog::LogToHost("ISO DataMosh optimization [OpenGL] Frame delivery selected=async");
    FFGLLog::LogToHost(latePoll_ ?
        "ISO DataMosh optimization [OpenGL] Late poll selected=enabled" :
        "ISO DataMosh optimization [OpenGL] Late poll selected=disabled");
#elif defined(__APPLE__) && defined(ISO_METAL_CODECS)
    liveCapture_ = iso::metal::LiveCapture::create();
    metalCallback_ = metalSourceCallback_ = 0;
    FFGLLog::LogToHost("ISO DataMosh optimization [Metal] Frame delivery selected=async");
    if (iso::metal::synchronousDiagnosticsRequested(std::getenv("ISO_METAL_TRACE"),
                                                    std::getenv("ISO_METAL_COUNTERS")))
        FFGLLog::LogToHost("ISO DataMosh [Metal] Synchronous traces and counters ignored for async delivery.");
#endif
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST) || (defined(__APPLE__) && defined(ISO_METAL_CODECS))
    {
        std::lock_guard<std::mutex> lock(asyncSetterMutex_);
        pendingAsyncControl_.reset();
        asyncCommittedReset_.store(committedReset_, std::memory_order_release);
        asyncResetCrossfade_.store(false, std::memory_order_release);
        asyncControls_.baseline({snapshotParameters(), triggerSerial_.load(), committedReset_, 0});
        asyncControlsEnabled_.store(computePreference_, std::memory_order_release);
    }
#endif
    // Keep CPU fallback available independently of GPU initialization.
    ensureWorker();
    const auto result = CFFGLPlugin::InitGL(viewport);
    if (result == FF_SUCCESS) {
        help_.reset();
        armHelpOnFrame_ = true;
        char message[160];
        std::snprintf(message, sizeof(message),
                      "ISO DataMosh 1.54.61 initialized | %u parameters | Help always on | Plugin Version %s",
                      static_cast<unsigned>(ParameterCount), PublicReleaseVersion);
        FFGLLog::LogToHost(message);
    }
    return result;
}

FFResult ISODatamosh::DeInitGL() {
    armHelpOnFrame_ = false;
    help_.reset();
#if defined(__APPLE__) && defined(ISO_METAL_CODECS)
    liveCapture_.reset();
#endif
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST) || (defined(__APPLE__) && defined(ISO_METAL_CODECS))
    {
        std::lock_guard<std::mutex> guard(asyncSetterMutex_);
        asyncControlsEnabled_.store(false, std::memory_order_release);
        asyncControls_.clear();
    } // Quiesce mailbox writers before freeing the worker; join stays outside.
#endif
    cpuReserved_.reset();
    worker_.reset();
    for (auto& bay:bays_) bay.trigger.fetch_and(~uint64_t{255}, std::memory_order_release);
    sliceTriggerState_.store(0, std::memory_order_release);
    // Only the host calls this entry point with the context made current.
    glChecks_.check("deinit-entry");
    iso::GLTransferChecks::Exit glExit{glChecks_, true};
    DatamoshGLState state;
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
    // This lifecycle boundary may join a driver call. ProcessOpenGL and Reset
    // never join; all compute resources are destroyed with their child current.
    if (windowsGpu_) windowsGpu_->stop();
#endif
    if (initialized_ && profiling_) {
        collectGpuTimes(); // Available results only; teardown does not wait.
        logProfile();
    }
    releaseFormat();
    releaseHistory();
    history_.trace.finish();
    history_.published={};
    compute_.releaseGL();
    compute_.setModCompiler({});
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
    windowsGpu_.reset();
    windowsModCompiler_.reset(); // Final-only join, while captured host still exists.
#endif
    deliveredMods_ = {};
    gpuDelivered_ = false;
    inputWarning_ = nullptr;
    processingGeometry_ = {};
    publishedAdjustment_ = iso::GeometryAdjustment::None;
    cpuError_ = iso::CpuError::None;
    recoverAfter_ = 0;
    processingBlocked_.store(false);
    engineStatus_.store(WaitingForEngine);
    gpu_.release();
    for (auto& query : gpuQueries_) {
        if (query.first) glDeleteQueries(1, &query.first);
        if (query.last) glDeleteQueries(1, &query.last);
        query = {};
    }
    gpuReady_ = gpuInput_ = gpuAlpha_ = rgbOnlyGpuOutput_ = false;
    if (program_) glDeleteProgram(program_);
    if (sourceAlphaProgram_) glDeleteProgram(sourceAlphaProgram_);
    sourceAlphaProgram_ = 0;
    sourceAlphaFailed_ = false;
    sourceAlphaUV_ = -1;
    if (compositeProgram_) glDeleteProgram(compositeProgram_);
    compositeProgram_ = 0;
    compositeFailed_ = false;
    if (vao_) glDeleteVertexArrays(1, &vao_);
    if (sampler_) glDeleteSamplers(1, &sampler_);
    program_ = vao_ = sampler_ = 0;
    initialized_ = false;
    return FF_SUCCESS;
}

bool ISODatamosh::fenceReady(GLsync& fence, bool& poisoned) {
    if (poisoned) {
        if (!gpuFailed_) return false;
        // A new fence later in this same command stream covers all earlier
        // uses even when their original fence failed. Recovery is bounded and
        // polled; no completion wait or replacement pool is required.
        if (!fence) {
            fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
            glFlush();
            return false;
        }
    }
    if (!fence) return true;
    const GLenum status = glClientWaitSync(fence, 0, 0);
    if (status == GL_TIMEOUT_EXPIRED) return false;
    if (status == GL_WAIT_FAILED) {
        glChecks_.check("sync-wait");
        if (glIsSync(fence)) glDeleteSync(fence);
        fence = nullptr;
        poisoned = true;
        disableGpu("a resource fence failed; recovering its slot asynchronously");
        return false;
    }
    glDeleteSync(fence);
    fence = nullptr;
    poisoned = false;
    return true;
}

bool ISODatamosh::formatFinished() {
    bool ready = true;
    // During a format change presentation uses the retained original, so no new reads of
    // these resources are added. Poll all slots without a CPU completion wait.
#if defined(__APPLE__) && defined(ISO_METAL_CODECS)
    if(computeFormat_){
        // A rapid A-B-A format switch can cancel retirement. Never publish
        // a result from before the interruption, even if dimensions match.
        if(!computeRetiring_){++formatEpoch_;moshCapturePending_=true;}
        cancelMetalStage();
        // A GL fence alone says nothing about the Metal command queue.
        // Poll both APIs before reusing storage or destroying codec history.
        if(metalFrames_.busy()){
            try {
                ready=metalFrames_.receive([](const auto&){return false;},
                    [this](bool,std::uint32_t& out){return compute_.receiveMetal(false,out);},
                    [](const auto&,const auto&){});
            } catch(...) {metalFrames_.clear();throw;}
        }
    }
#endif
#if !defined(_WIN32) && !defined(ISO_WINDOWS_WORKER_EGL_TEST)
    if (computeFormat_) {
        if (!computeRetiring_) {
            computeRetiring_ = true;
            // Covers the last codec dispatch AND every presentation read of
            // its result, including the host callbacks since the last capture.
            computeRetirementFence_ = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
            if (!computeRetirementFence_) {
                computeRetirementPoisoned_ = true;
                if (!computeFailed_) computeFailure_ = iso::GpuFailure::Transfer;
                computeFailed_ = computeFallbackLatched_ = true;
                disableGpu("compute-format retirement fence allocation failed");
            }
            glFlush();
            ready = false;
        } else if (!fenceReady(computeRetirementFence_, computeRetirementPoisoned_)) {
            ready = false;
        }
    }
#endif
    for (auto& slot : readbacks_)
        if (!fenceReady(slot.fence, slot.poisoned)) ready = false;
    for (auto& slot : outputs_)
        if (!fenceReady(slot.fence, slot.poisoned)) ready = false;
    for (auto& slot : captures_)
        if (!fenceReady(slot.fence, slot.poisoned)) ready = false;
    return ready;
}

void ISODatamosh::releaseFormat(bool preserveCompute) {
    cpuReserved_.reset();
#if defined(__APPLE__) && defined(ISO_METAL_CODECS)
    metalFrames_.clear();metalDisplayedSchedule_={};metalSourceCallback_=0;
    gpuDelivered_ = false;
#endif
    engineFps_.reset();
    if (computeRetirementFence_) glDeleteSync(computeRetirementFence_);
    computeRetirementFence_ = nullptr;
    computeRetiring_ = computeRetirementPoisoned_ = computeProfileReady_ = false;
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
    if (windowsGpu_) invalidateWindowsGpu(!preserveCompute);
#else
    if (!preserveCompute) compute_.releaseGL();
#endif
    computeFormat_ = false;
    for (auto& slot : readbacks_) {
        if (slot.fence) glDeleteSync(slot.fence);
        if (slot.pbo) glDeleteBuffers(1, &slot.pbo);
        slot = {};
    }
    for (auto& slot : outputs_) {
        if (slot.fence) glDeleteSync(slot.fence);
        gpu_.releaseSlot(slot.image);
        slot = {};
    }
    for (auto& slot : captures_) {
        if (slot.fence) glDeleteSync(slot.fence);
        if (slot.texture) glDeleteTextures(1, &slot.texture);
        slot = {};
    }
    gpu_.releaseInput();
    if (captureFbo_) glDeleteFramebuffers(1, &captureFbo_);
    if (captureTexture_) glDeleteTextures(1, &captureTexture_);
    captureFbo_ = captureTexture_ = wetTexture_ = 0;
    displayedSlot_ = -1;
    width_ = height_ = 0;
    gpuInput_ = gpuAlpha_ = rgbOnlyGpuOutput_ = false;
    outputReady_ = false;
}

void ISODatamosh::disableGpu(const std::string& reason) {
    // Keep the last fully committed image. The representation transition never
    // changes codec generations, triggers, reference history or selected quality.
    if (!gpuFailed_) ++stats_.fallbackCount;
    gpuFailed_ = true;
    gpuReady_ = gpuInput_ = gpuAlpha_ = rgbOnlyGpuOutput_ = false;
    logOnce("ISO DataMosh: CPU color-conversion fallback: " + reason);
}

bool ISODatamosh::allocateCpuOutput(OutputSlot& slot, int width, int height) {
    auto& image = slot.image;
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1, &image.rgba);
    glBindTexture(GL_TEXTURE_2D, image.rgba);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    GLint allocatedWidth = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &allocatedWidth);
    if (!image.rgba || allocatedWidth != width) return false;
    glGenFramebuffers(1, &image.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, image.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, image.rgba, 0);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    if (!image.fbo || glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return false;
    image.width = width; image.height = height;
    return true;
}

bool ISODatamosh::ensureReadbackStorage(Readback& slot, size_t bytes) {
    if (slot.poisoned || slot.fence) return false;
    if (slot.pbo && slot.capacity >= bytes) return true;
    if (!slot.pbo) glGenBuffers(1, &slot.pbo);
    if (!slot.pbo) return false;
    glBindBuffer(GL_PIXEL_PACK_BUFFER, slot.pbo);
    glBufferData(GL_PIXEL_PACK_BUFFER, static_cast<GLsizeiptr>(bytes), nullptr, GL_STREAM_READ);
    GLint allocated = 0;
    glGetBufferParameteriv(GL_PIXEL_PACK_BUFFER, GL_BUFFER_SIZE, &allocated);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    if (allocated < 0 || static_cast<size_t>(allocated) < bytes) return false;
    slot.capacity = static_cast<size_t>(allocated);
    return true;
}

bool ISODatamosh::allocateFormat(const iso::ProcessingGeometry& geometry, bool compute, bool replaceCompute) {
    // Reject before the same-format fast path. A denied request must neither
    // submit captures nor present a cached wet frame from the previous input.
    if (!geometry.valid()) {
        outputReady_ = false;
        if ((width_ || height_) && !formatFinished()) return false;
        releaseFormat();
        ++formatEpoch_;
        if (const char* warning = iso::geometryWarning(geometry.blocked)) logOnce(warning);
        return false;
    }
    const int width = geometry.width, height = geometry.height;
    if (const char* error = iso::exactWorkingSizeError(width, height, geometry.codec)) {
        outputReady_ = false;
        logOnce(error);
        return false;
    }
    const bool repairing = repairPending_ && !compute && !computeFormat_ && width == width_ && height == height_;
    if (!repairing && width == width_ && height == height_ && compute == computeFormat_ && !replaceCompute) {
        // A quick return to the still-owned format cancels retirement. Any
        // later retirement must fence the new uses, not reuse an older fence.
        if (computeRetirementFence_) glDeleteSync(computeRetirementFence_);
        computeRetirementFence_ = nullptr;
        computeRetiring_ = computeRetirementPoisoned_ = false;
        return true;
    }
    if (width_ || height_) {
        outputReady_ = false;
        // At most one retiring format exists. Rapid changes cannot accumulate
        // new GPU pools while the old format is still executing.
        if (!formatFinished()) return false;
    }
    const int initialActive = (width_ || height_) && computeFormat_ != compute ? int(logicalActive_) : -1;
    // After the retirement fence completes, retain the engine's consumed
    // control generations across every GPU format/profile restart. The engine
    // recreates codec resources on its next process call and clears recordings
    // on a size/quality change, while a same-size codec switch retains them.
    const bool preserveCompute=compute&&computeFormat_;
    releaseFormat(preserveCompute);
    repairPending_ = false;
    repairTried_ = repairing;
    if (!repairing) transferFailures_ = 0;
    else FFGLLog::LogToHost("ISO DataMosh GL event=rebuild stage=cpu-transfer action=replace-retired-pool");
    compatibilityInitialActive_ = initialActive;
    ++formatEpoch_;
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
    if (compute) {
        // Only this attachment container belongs to the host. Texture storage
        // and retirement belong to the worker's bounded shared-slot pool.
        glGenFramebuffers(1, &captureFbo_);
        if (!captureFbo_) { failCompute(iso::GpuFailure::Initialization); return false; }
        computeFormat_ = true;
        width_ = width; height_ = height;
        nextCapture_.reset();
        return true;
    }
#endif
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1, &captureTexture_);
    glBindTexture(GL_TEXTURE_2D, captureTexture_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    GLint allocatedWidth = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &allocatedWidth);
    if (!captureTexture_ || allocatedWidth != width) {
        if (compute) failCompute(iso::GpuFailure::Memory);
        else setCpuError(iso::CpuError::Memory);
        logOnce("ISO DataMosh: could not allocate the capture texture.");
        releaseFormat(); return false;
    }
    glGenFramebuffers(1, &captureFbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, captureFbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, captureTexture_, 0);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    if (!captureFbo_ || !glChecks_.complete(GL_FRAMEBUFFER, "capture-allocation")) {
        if (compute) failCompute(iso::GpuFailure::Initialization);
        else setCpuError(iso::CpuError::Frame);
        logOnce("ISO DataMosh: could not create the capture framebuffer.");
        releaseFormat(); return false;
    }
    if (compute) {
        // The texture-to-texture route has no PBO pool, frame readback, CPU
        // YUV conversion, worker submission, or decoded-picture upload.
        computeFormat_ = true;
        width_ = width; height_ = height;
        nextCapture_.reset();
        return true;
    }
    std::string error;
    if (gpuReady_) {
        for (auto& slot : outputs_) {
            if (!gpu_.allocateSlot(slot.image, width, height, error)) {
                disableGpu(error);
                for (auto& allocated : outputs_) gpu_.releaseSlot(allocated.image);
                break;
            }
            slot.image.uploadPbo = uploadPbo_;
        }
    }
    if (!gpuReady_) {
        for (auto& slot : outputs_)
            if (!allocateCpuOutput(slot, width, height)) { setCpuError(iso::CpuError::Memory); releaseFormat(); return false; }
    }
    gpuAlpha_ = gpuReady_ && alphaRequested_;
    // Resolve the live-alpha shader before discarding any captured alpha. If it
    // cannot compile, the established captured-alpha fallback remains available
    // even when Input Alpha is selected later on an already displayed frame.
    rgbOnlyGpuOutput_ = gpuAlpha_ && !retainCaptureAlpha_ &&
                        gpu_.rgbOnlyReady() && ensureSourceAlphaProgram();
    gpuInput_ = gpuReady_ && gpuAlpha_ && inputRequested_;
    if (gpuInput_ && !gpu_.allocateInput(width, height, error)) {
        // An atlas size/format failure can retain GPU output with RGBA input.
        gpuInput_ = false;
        logOnce("ISO DataMosh: using CPU input conversion: " + error);
    }
    const size_t pixels = static_cast<size_t>(width) * height;
    const size_t bytes = gpuInput_ ? pixels + pixels/2 : pixels*4;
    for (auto& slot : readbacks_) {
        if (!ensureReadbackStorage(slot, bytes)) { setCpuError(iso::CpuError::Memory); releaseFormat(); return false; }
    }
    width_ = width; height_ = height;
    nextCapture_.reset();
    return true;
}

int ISODatamosh::freeOutputSlot() {
    for (size_t i = 0; i < outputs_.size(); ++i) {
        auto& slot = outputs_[i];
        if (!fenceReady(slot.fence, slot.poisoned)) continue;
        // A failed conversion must never overwrite the displayed cache.
        if (static_cast<int>(i) != displayedSlot_) return static_cast<int>(i);
    }
    return -1;
}

std::shared_ptr<iso::CaptureToken> ISODatamosh::acquireCapture(bool fullRgba) {
    for (size_t i = 0; i < captures_.size(); ++i) {
        if (!gpuAlpha_) return {}; // A previous fence poll may have activated fallback.
        auto& slot = captures_[i];
        if (!slot.lease.expired() || !fenceReady(slot.fence, slot.poisoned)) continue;
        if (!slot.texture || slot.fullRgba != fullRgba) {
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
            glActiveTexture(GL_TEXTURE0);
            if (!slot.texture) glGenTextures(1, &slot.texture);
            glBindTexture(GL_TEXTURE_2D, slot.texture);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexImage2D(GL_TEXTURE_2D, 0, fullRgba ? GL_RGBA8 : GL_R8, width_, height_,
                         0, fullRgba ? GL_RGBA : GL_RED, GL_UNSIGNED_BYTE, nullptr);
            GLint allocated = 0;
            glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &allocated);
            if (!slot.texture || allocated != width_) {
                disableGpu("capture snapshot allocation failed");
                return {};
            }
            slot.fullRgba = fullRgba;
        }
        auto token = std::make_shared<iso::CaptureToken>();
        token->formatEpoch = formatEpoch_;
        token->captureSerial = captureSerial_ + 1;
        token->slotGeneration = ++slot.generation;
        token->slot = static_cast<uint32_t>(i);
        token->fullRgba = fullRgba;
        slot.lease = token;
        uint64_t active = 0;
        for (const auto& candidate : captures_) active += !candidate.lease.expired();
        stats_.leaseHighWater = std::max(stats_.leaseHighWater, active);
        return token;
    }
    return {};
}

ISODatamosh::CaptureSlot* ISODatamosh::findCapture(const std::shared_ptr<iso::CaptureToken>& token) {
    if (!token || token->formatEpoch != formatEpoch_ || token->slot >= captures_.size()) return nullptr;
    auto& slot = captures_[token->slot];
    if (slot.generation != token->slotGeneration || slot.fullRgba != token->fullRgba ||
        slot.poisoned || slot.lease.lock().get() != token.get()) return nullptr;
    return &slot;
}

void ISODatamosh::markCaptureRead(CaptureSlot& slot) {
    if (slot.fence) glDeleteSync(slot.fence);
    slot.fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    if (!slot.fence) {
        slot.poisoned = true;
        disableGpu("capture-resource fence allocation failed");
    }
}

void ISODatamosh::collectReadbacks(uint64_t trigger, uint64_t reset, const iso::Parameters& parameters) {
    Readback* newest = nullptr;
    std::array<Readback*, 3> completed{};
    unsigned count = 0;
    for (auto& slot : readbacks_) {
        if (slot.poisoned) {
            fenceReady(slot.fence, slot.poisoned);
            slot.request = {};
            continue;
        }
        if (!slot.fence) continue;
        if (!fenceReady(slot.fence, slot.poisoned)) {
            if (slot.poisoned) slot.request = {};
            continue;
        }
        completed[count++] = &slot;
        const auto& request = slot.request;
        const bool compatible = gpuReady_ || !request.gpuOutput;
        // A later readback must not displace a chosen catch-up job from the
        // one-element CPU mailbox before the worker starts processing it.
        const auto anchor=history_.recovery.anchor;
        if (compatible && (!anchor || request.temporal.source==anchor) &&
            history_.valid(request.temporal) && request.formatEpoch == formatEpoch_ && request.triggerSerial == trigger &&
            request.resetSerial == reset && sameProcessingGeneration(request.params, parameters) &&
            request.serial > lastSubmittedSerial_ &&
            (!newest || request.serial > newest->request.serial)) newest = &slot;
    }
    if (newest && newest->request.gpuOutput && !gpuReady_) newest = nullptr;
    if (newest) {
        auto request = std::move(newest->request);
        request.rgba = worker_->acquireInputBuffer();
        const size_t pixels = static_cast<size_t>(width_) * height_;
        const size_t bytes = request.inputLayout == iso::InputLayout::Yuv420 ? pixels + pixels/2 : pixels*4;
        request.rgba.resize(bytes);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, newest->pbo);
        const void* data = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0,
            static_cast<GLsizeiptr>(bytes), GL_MAP_READ_BIT);
        if (data) {
            std::memcpy(request.rgba.data(), data, bytes);
            const GLboolean intact = glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
            if (intact) {
                lastSubmittedSerial_ = request.serial;
                ++stats_.submitted;
                worker_->submit(std::move(request));
            } else { setCpuError(iso::CpuError::Frame); logOnce("ISO DataMosh: invalidated GPU readback skipped."); }
        } else { setCpuError(iso::CpuError::Frame); logOnce("ISO DataMosh: could not map completed readback; frame skipped."); }
        if (!request.rgba.empty()) worker_->recycleInputBuffer(std::move(request.rgba));
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    }
    for (unsigned i = 0; i != count; ++i) completed[i]->request = {};
}

void ISODatamosh::transferFailure(bool brokenCapture) {
    // Only local failures count. Normal queue backpressure and entry errors
    // cannot advance this counter. One pool repair per unsuccessful streak.
    if (transferFailures_ < 3) ++transferFailures_;
    if (brokenCapture || transferFailures_ == 3) {
        outputReady_ = false;
        if (!repairTried_) repairPending_ = true;
    }
}

void ISODatamosh::capture(const FFGLTextureStruct& texture, double now,
                        uint64_t trigger, uint64_t reset, const iso::Parameters& parameters) {
    auto free = std::find_if(readbacks_.begin(), readbacks_.end(),
        [](const Readback& slot) { return !slot.fence && !slot.poisoned; });
    if (free == readbacks_.end()) { ++stats_.captureDrops; return; }
    std::shared_ptr<iso::CaptureToken> lease;
    if (gpuAlpha_ && (!rgbOnlyGpuOutput_ || parameters.behavior == iso::Behavior::OnTrigger)) {
        // On Trigger may be idle in the codec; a full snapshot preserves its
        // exact delayed RGBA bypass, including while events are in flight.
        lease = acquireCapture(parameters.behavior == iso::Behavior::OnTrigger);
        if (!lease && gpuAlpha_) { ++stats_.captureDrops; return; }
    }
    const int query = beginGpuTime(false);
    glBindFramebuffer(GL_FRAMEBUFFER, captureFbo_);
    if (!glChecks_.complete(GL_DRAW_FRAMEBUFFER, "capture-target")) {
        endGpuTime(query);
        ++stats_.captureDrops;
        setCpuError(iso::CpuError::Frame);
        transferFailure(true);
        return;
    }
    glViewport(0, 0, width_, height_);
    draw(texture.Handle, static_cast<float>(texture.Width) / texture.HardwareWidth,
         static_cast<float>(texture.Height) / texture.HardwareHeight, 0, iso::AlphaMode::Source);
    if (const GLenum code = glChecks_.check("capture-draw")) {
        endGpuTime(query);
        ++stats_.captureDrops;
        setCpuError(code == GL_OUT_OF_MEMORY ? iso::CpuError::Memory : iso::CpuError::Frame);
        transferFailure();
        return;
    }
    std::string error;
    if (lease) {
        auto* captureSlot = findCapture(lease);
        const bool copied = captureSlot && (lease->fullRgba
            ? gpu_.copyCapture(captureTexture_, captureSlot->texture, width_, height_, error)
            : gpu_.captureAlpha(captureTexture_, captureSlot->texture, width_, height_, error));
        if (captureSlot) markCaptureRead(*captureSlot);
        if (!copied || (captureSlot && captureSlot->poisoned)) {
            disableGpu(error.empty() ? "capture snapshot failed" : error);
            lease.reset();
        }
    }
    bool planar = gpuInput_;
    if (planar && !gpu_.convertInput(captureTexture_, error)) {
        if (!gpu_.ready()) disableGpu(error.empty() ? "GPU conversion resources were lost" : error);
        else gpuInput_ = false;
        planar = false;
        logOnce("ISO DataMosh: using CPU input conversion: " + error);
    }
    const size_t pixels = static_cast<size_t>(width_) * height_;
    const size_t bytes = planar ? pixels + pixels/2 : pixels*4;
    if (!ensureReadbackStorage(*free, bytes)) {
        free->request = {};
        // Snapshot and atlas draws may already be queued. Cover all of them
        // even though no readback will be issued for this discarded capture.
        free->fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        if (!free->fence) {
            free->poisoned = true;
            disableGpu("capture-abort fence allocation failed");
        }
        endGpuTime(query);
        ++stats_.captureDrops;
        setCpuError(iso::CpuError::Memory);
        logOnce("ISO DataMosh: readback storage allocation failed; capture skipped.");
        glFlush();
        return;
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, planar ? gpu_.inputFramebuffer() : captureFbo_);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, free->pbo);
    GLenum transferError = GL_INVALID_FRAMEBUFFER_OPERATION;
    if (glChecks_.complete(GL_READ_FRAMEBUFFER, "readback-target")) {
        glReadPixels(0, 0, width_, planar ? gpu_.inputAtlasHeight() : height_,
                     planar ? GL_RED_INTEGER : GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        transferError = glChecks_.check("readback");
    }
    free->fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    endGpuTime(query);
    if (!free->fence) {
        // Without a completion proof this PBO cannot be mapped or overwritten.
        free->poisoned = true;
        ++stats_.captureDrops;
        setCpuError(iso::CpuError::Frame);
        disableGpu("readback fence allocation failed");
        glFlush();
        return;
    }
    if (transferError != GL_NO_ERROR) {
        // Fence success does not imply the transfer succeeded. Never publish
        // stale PBO contents under a fresh serial or matching-alpha token.
        free->request = {};
        ++stats_.captureDrops;
        if (planar) gpuInput_ = false;
        setCpuError(transferError == GL_OUT_OF_MEMORY ? iso::CpuError::Memory : iso::CpuError::Frame);
        transferFailure();
        glFlush();
        return;
    }
    free->request = {};
    auto& request = free->request;
    request.temporal=temporalCurrent_;
    request.serial = ++captureSerial_;
    // The first new-epoch request can be dropped/coalesced before the worker
    // sees it. Preserve the current event/mode state in every handoff capture;
    // a one-time snapshot here would suppress a later Trigger or Reset.
    request.initialActive = compatibilityInitialActive_ >= 0 ? int(logicalActive_) : -1;
    if(compatibilityInitialActive_>=0)request.initialControlState=logicalControlState_;
    request.formatEpoch = formatEpoch_;
    request.triggerSerial = trigger;
    request.resetSerial = reset;
    request.triggerAfterReset = (reset & 1u) != 0;
    request.width = width_; request.height = height_;
    request.timestampSeconds = now;
    request.params = parameters;
    request.inputLayout = planar ? iso::InputLayout::Yuv420 : iso::InputLayout::Rgba8;
    request.gpuOutput = gpuReady_;
    request.rgbOnlyGpuOutput = gpuReady_ && rgbOnlyGpuOutput_;
    request.detailedDiagnostics = detailedDiagnostics_;
    request.profileStages = profiling_;
    request.optimizations.reusePacketBuffers = reusePacketScratch_;
    request.captureLease = std::move(lease);
    ++stats_.captures;
    stats_.readbackBytes += bytes;
    if (planar) ++stats_.gpuInputFrames;
    glFlush();
}

bool ISODatamosh::ensureWorker() {
    if (worker_) return true;
    try {
        worker_ = std::make_unique<iso::MoshWorker>();
        return true;
    } catch (const std::bad_alloc&) {
        setCpuError(iso::CpuError::Memory);
    } catch (const std::system_error& e) {
        setCpuError(e.code() == std::errc::not_enough_memory
            ? iso::CpuError::Memory : iso::CpuError::Initialization);
        FFGLLog::LogToHost(e.what());
    } catch (...) {
        setCpuError(iso::CpuError::Internal);
    }
    return false;
}

void ISODatamosh::blockProcessing(uint64_t failedSerial) {
    // A queued frame captured before the failure cannot prove recovery.
    recoverAfter_ = std::max(recoverAfter_, failedSerial ? failedSerial : captureSerial_);
    if (!processingBlocked_.exchange(true)) engineFps_.reset();
}

void ISODatamosh::recordDelivery(bool active) {
    if (processingBlocked_.load() && displayedSerial_ <= recoverAfter_) return;
    transferFailures_ = 0;
    repairPending_ = repairTried_ = false;
    glChecks_.finish();
    engineFps_.accepted(active, iso::EngineFpsMeter::Clock::now());
    if (processingBlocked_.load()) {
        recoverAfter_ = 0;
        cpuError_ = iso::CpuError::None;
        publishEngineStatus();
        processingBlocked_.store(false);
    }
}

FFResult ISODatamosh::invalidInput() {
    historyDisconnected_.store(true);
    history_.published={};
    outputReady_=false;
#if defined(__APPLE__) && defined(ISO_METAL_CODECS)
    if(computeFormat_){
        outputReady_=false;cancelMetalStage();++formatEpoch_;moshCapturePending_=true;
    }
#endif
    // A disconnected or malformed texture supersedes any previous size warning.
    processingGeometry_ = {};
    if (gpuStatus_ != iso::GpuSupport::Ready || !values_[EngineType].load()) {
        inputWarning_ = nullptr;
        setCpuError(iso::CpuError::InvalidInput);
    } else {
        updateGpuStatus(gpuStatus_, "Invalid input");
    }
    return FF_FAIL;
}

void ISODatamosh::failCompute(iso::GpuFailure cause) {
    // Retain the first cause across cleanup and all subsequent CPU frames.
    if (!computeFailed_) computeFailure_ = cause;
#if defined(__APPLE__) && defined(ISO_METAL_CODECS)
    // Error reporting cannot wait for a command or GL retirement. Keep the
    // real lease (including faults after commit) until formatFinished drains it.
    compute_.cancelMetalInput();
    metalFrames_.quarantine(compute_.metalInFlight());
    ++formatEpoch_;
    moshCapturePending_=true;
#elif defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
    if (windowsModCompiler_) windowsModCompiler_->suspend();
    if (windowsGpu_) windowsGpu_->setModPreparationEnabled(false);
#endif
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST) || (defined(__APPLE__) && defined(ISO_METAL_CODECS))
    {
        std::lock_guard<std::mutex> lock(asyncSetterMutex_);
        asyncControlsEnabled_.store(false, std::memory_order_release);
        asyncControls_.clear();
        pendingAsyncControl_.reset();
    }
#endif
    computeFailed_ = computeFallbackLatched_ = true;
    outputReady_ = false;
    deliveredMods_ = {};
    gpuDelivered_ = false;
    compute_.setModPreparationEnabled(false);
    updateGpuStatus(iso::GpuSupport::Failed);
}

void ISODatamosh::updateGpuStatus(iso::GpuSupport status, const char* inputWarning) {
    // A healthy CPU fallback keeps reporting its actual frame rate. Only a
    // new GPU failure or blocking input condition stops the meter here.
    if (inputWarning || (status == iso::GpuSupport::Failed && gpuStatus_ != status))
        blockProcessing();
    if (status != gpuStatus_ && status != iso::GpuSupport::Ready &&
        status != iso::GpuSupport::Compatibility) {
        char message[192]{};
        std::snprintf(message, sizeof(message), "ISO DataMosh GPU engine: %s",
                      status==iso::GpuSupport::Failed ? iso::gpuFailureLabel(computeFailure_) : iso::gpuSupportLabel(status));
        FFGLLog::LogToHost(message);
    }
    inputWarning_ = inputWarning;
    gpuStatus_ = status;
    publishEngineStatus();
}

void ISODatamosh::updateProcessingGeometry(const iso::ProcessingGeometry& geometry) {
    const bool adjusted = geometry.adjustment != iso::GeometryAdjustment::None;
    if (geometry.adjustment != processingGeometry_.adjustment ||
        (adjusted && (geometry.requestedWidth != processingGeometry_.requestedWidth ||
                      geometry.requestedHeight != processingGeometry_.requestedHeight ||
                      geometry.codec != processingGeometry_.codec))) {
        // This informational path sits before allocation/error handling. It
        // must not allocate or turn a low-memory log message into an FFGL throw.
        char message[384];
        std::snprintf(message, sizeof(message),
            "ISO DataMosh working geometry: %s requested %llux%llu, effective %dx%d%s; %s",
            geometry.codec == iso::Codec::MPEG4 ? "MPEG-4 Part 2" : "MPEG-2",
            static_cast<unsigned long long>(geometry.requestedWidth),
            static_cast<unsigned long long>(geometry.requestedHeight), geometry.width, geometry.height,
            geometry.valid() ? "" : " (processing blocked)",
            adjusted ? "full source resampled to the codec visible-size limit."
                     : "working-size adjustment cleared.");
        FFGLLog::LogToHost(message);
    }
    processingGeometry_ = geometry;
}

void ISODatamosh::setCpuError(iso::CpuError error, uint64_t failedSerial) {
    blockProcessing(failedSerial);
    cpuError_ = error;
    publishEngineStatus();
}

void ISODatamosh::publishEngineStatus() {
    const bool cpu=history_.row.route==ISO_ROUTE_CPU && gpuStatus_!=iso::GpuSupport::Ready;
    const bool temporal=cpu || gpuStatus_==iso::GpuSupport::Ready;
    std::uint64_t token;
    if (inputWarning_) {
        const auto block = processingGeometry_.blocked == iso::GeometryBlock::None
            ? iso::GeometryBlock::InvalidScale : processingGeometry_.blocked;
        token = engineLabelToken(EngineLabelKind::Input, static_cast<unsigned>(block));
    } else if (cpuError_ != iso::CpuError::None) {
        token = engineLabelToken(EngineLabelKind::Cpu, static_cast<unsigned>(cpuError_));
    } else if (temporal && history_.degraded) {
        token = engineLabelToken(EngineLabelKind::TemporalBypass);
    } else if (temporal && history_.recovery.phase!=iso::RecoveryPhase::Running) {
        token=engineLabelToken(history_.recovery.phase==iso::RecoveryPhase::Blocked ?
            EngineLabelKind::RecoveryBlocked : history_.recovery.cause==iso::RecoveryCause::NoProgress ?
            (cpu ? EngineLabelKind::RecoverCpu : EngineLabelKind::RecoverGpu) : EngineLabelKind::RecoverSync);
    } else if (history_.timeoutLogged && outputReady_ && (cpu || (temporal && gpuDelivered_))) {
        token = engineLabelToken(cpu ? EngineLabelKind::CpuStalled : EngineLabelKind::GpuStalled);
    } else if (gpuStatus_==iso::GpuSupport::Failed) {
        token = engineLabelToken(EngineLabelKind::GpuFallback,static_cast<unsigned>(computeFailure_));
    } else if (history_.preparingCodec && (gpuStatus_==iso::GpuSupport::Ready || gpuStatus_==iso::GpuSupport::Compatibility)) {
        token = engineLabelToken(EngineLabelKind::PreparingCodec);
    } else if (cpu && !outputReady_ && gpuStatus_==iso::GpuSupport::Compatibility &&
               (history_.preparing() || history_.recovery.softLogged)) {
        token = engineLabelToken(EngineLabelKind::PreparingCpu);
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST) || (defined(__APPLE__) && defined(ISO_METAL_CODECS))
    } else if (gpuStatus_ == iso::GpuSupport::Ready && (!gpuDelivered_ || !computeFormat_ || !outputReady_)) {
        token = engineLabelToken(EngineLabelKind::PreparingGpu);
#endif
    } else {
        token = engineLabelToken(EngineLabelKind::Route, static_cast<unsigned>(gpuStatus_),
                                 static_cast<unsigned>(processingGeometry_.adjustment));
        if (gpuStatus_ == iso::GpuSupport::Ready && gpuDelivered_) {
            const auto current = snapshotParameters();
            unsigned failed = 0, pending = 0;
            for (unsigned bay = 0; bay < iso::ModBayCount; ++bay) {
                const auto& selected = current.mod(bay);
                // Old accepted output can remain valid during a new request,
                // but an old failure/preparation label cannot name that request.
                const bool matching = selected.experiment == deliveredMods_.requestedIds[bay] &&
                    selected.script.resetSerial == deliveredMods_.requestSerials[bay];
                if (matching && (deliveredMods_.failedMask & (1u << bay))) failed |= 1u << bay;
                else if (matching && (deliveredMods_.pendingMask & (1u << bay))) pending |= 1u << bay;
            }
            const unsigned mask = failed ? failed : pending;
            if (mask) {
                unsigned bay = 0; while (bay + 1 < iso::ModBayCount && !(mask & (1u << bay))) ++bay;
                token = engineLabelToken(failed ? EngineLabelKind::FailedMod : EngineLabelKind::PreparingMod,
                    0, 0, failed ? (1u << bay) : mask, static_cast<unsigned>(current.mod(bay).experiment));
            }
        }
    }
    // Events are emitted only by the polling thread. Publishing one scalar also
    // detects a changed Mod name when its general preparation state is unchanged.
    engineStatus_.store(token, std::memory_order_release);
    publishedAdjustment_ = processingGeometry_.adjustment;
}

#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
void ISODatamosh::invalidateWindowsGpu(bool releaseEngine) {
    if (!windowsGpu_) return;
    // No subsequent draw may refer to the lease being retired. The backend
    // inserts the host-consumer fence before it permits worker-side reuse.
    if (computeFormat_) {
        outputReady_ = false;
        wetTexture_ = 0;
        displayedSlot_ = -1;
    }
    gpuDelivered_ = false;
    windowsDeliveredModRevisions_ = {};
    deliveredMods_ = {};
    windowsGpu_->invalidate(++windowsGeneration_, releaseEngine);
}

void ISODatamosh::serviceWindowsGpu() {
    // A private drawable is prepared off-thread. Only the share-group
    // creation call needs the current host. Never wait for worker activation.
    if (windowsGpu_) windowsGpu_->serviceHostCreation();
    if (windowsModCompiler_) windowsModCompiler_->serviceHostCreation();
    if (windowsModCompiler_) for (const auto& message : windowsModCompiler_->takeDiagnostics())
        FFGLLog::LogToHost(message.c_str());
    if (!windowsGpu_) return;
    for (const auto& message : windowsGpu_->takeDiagnostics())
        FFGLLog::LogToHost(message.c_str());
    const auto status = windowsGpu_->status();
    if (status.state == iso::windows::WindowsGpuWorker::State::Failed && !computeFailed_) {
        failCompute(status.cause());
        windowsGpu_->discardDelivery();
        wetTexture_ = 0;
        logOnce("ISO DataMosh Windows GPU: " + status.message +
                "; using the FFglitch CPU engine. Reset Mosh or an Engine Type change retries the GPU.");
    }
}

bool ISODatamosh::captureWindowsGpu(const FFGLTextureStruct& texture, double now,
                                   uint64_t trigger, uint64_t reset, const iso::Parameters& parameters) {
    if (!windowsGpu_) return false;
    iso::windows::WindowsGpuWorker::Input input;
    if (!windowsGpu_->acquireInput(width_, height_, windowsGeneration_, input)) {
        ++stats_.captureDrops;
        return false;
    }
    // The FFGL texture and host FBO never leave this thread. The existing draw
    // preserves visible/hardware UVs, orientation and premultiplied input alpha.
    const int query = beginGpuTime(false);
    glBindFramebuffer(GL_FRAMEBUFFER, captureFbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, input.texture, 0);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    if (!glChecks_.complete(GL_DRAW_FRAMEBUFFER, "windows-capture-target")) {
        endGpuTime(query);
        windowsGpu_->cancelInput(input);
        failCompute(iso::GpuFailure::Transfer);
        logOnce("ISO DataMosh Windows GPU: shared input framebuffer is incomplete.");
        return false;
    }
    glViewport(0, 0, width_, height_);
    glDisable(GL_DITHER);
    glDisable(GL_COLOR_LOGIC_OP);
    draw(texture.Handle, static_cast<float>(texture.Width) / texture.HardwareWidth,
         static_cast<float>(texture.Height) / texture.HardwareHeight, 0, iso::AlphaMode::Source);
    if (const auto code=glChecks_.check("windows-capture-draw")) {
        endGpuTime(query);
        windowsGpu_->cancelInput(input);
        failCompute(code==GL_OUT_OF_MEMORY ? iso::GpuFailure::Memory : iso::GpuFailure::Transfer);
        return false;
    }
    endGpuTime(query);

    const auto& pending = pendingAsyncControl_;
    iso::windows::WindowsGpuWorker::Frame frame;
    frame.parameters = pending ? pending->parameters : parameters;
    // Event metadata is ordered, while a format/profile edit has already
    // invalidated old pictures. Never reintroduce an obsolete codec geometry.
    frame.parameters.codec = parameters.codec;
    frame.parameters.motionQuality = parameters.motionQuality;
    frame.parameters.codecDetail = parameters.codecDetail;
    frame.parameters.resetCrossfade = parameters.resetCrossfade;
    frame.timestamp = now;
    frame.trigger = pending ? pending->trigger : trigger;
    frame.reset = pending ? pending->reset : reset;
    frame.triggerAfterReset = (frame.reset & 1u) != 0;
    frame.serial = captureSerial_ + 1;
    frame.generation = windowsGeneration_;
    frame.temporal=temporalCurrent_;
    frame.initialActive = compatibilityInitialActive_ >= 0 ? int(logicalActive_) : -1;
    if (compatibilityInitialActive_ >= 0) frame.initialControlState = logicalControlState_;
    std::string error;
    if (!windowsGpu_->submit(input, frame, error)) {
        windowsGpu_->cancelInput(input);
        if (!error.empty()) {
            failCompute(windowsGpu_->status().cause());
            logOnce("ISO DataMosh Windows GPU transport: " + error);
        }
        return false;
    }
    ++captureSerial_;
    lastSubmittedSerial_ = captureSerial_;
    if (pending) asyncControls_.accepted(pending->sequence);
    ++stats_.captures; ++stats_.submitted; ++stats_.gpuInputFrames;
    computeProfileReady_ = true;
    computeCodec_ = parameters.codec;
    computeQuality_ = parameters.motionQuality;
    computeDetail_ = parameters.codecDetail;
    return true;
}

void ISODatamosh::receiveWindowsGpu(uint64_t trigger, uint64_t reset, const iso::Parameters& parameters) {
    if (!windowsGpu_ || history_.stall) return;
    struct Eligibility {
        iso::TemporalHistory* history;
        uint64_t trigger, reset, serial;
        const iso::Parameters* parameters;
        const std::array<std::uint64_t, iso::ModBayCount>* revisions;
    };
    Eligibility current{&history_,trigger, reset, displayedSerial_, &parameters, &windowsDeliveredModRevisions_};
    const auto eligible = [](const iso::windows::WindowsGpuWorker::Frame& frame,
                             const iso::GpuCodecResult& actual, void* opaque) {
        const auto& required = *static_cast<const Eligibility*>(opaque);
        auto& h=*required.history;
        h.row.candidate=frame.temporal.source;

        h.row.rejection=ISO_REJECT_OBSOLETE;
        const auto& first = frame.parameters;
        const auto& second = *required.parameters;
        if (frame.trigger != required.trigger || frame.reset != required.reset || frame.serial <= required.serial ||
            first.resetCrossfade != second.resetCrossfade || first.motionQuality != second.motionQuality ||
            first.codecDetail != second.codecDetail || first.codec != second.codec ||
            first.freezeAllState != second.freezeAllState ||
            first.mosh.captureLoopState != second.mosh.captureLoopState ||
            first.mosh.playbackLoopState != second.mosh.playbackLoopState) return false;
        for (unsigned bay = 0; bay < iso::ModBayCount; ++bay)
            if (actual.mods.revisions[bay] < (*required.revisions)[bay]) return false;
        h.row.rejection=ISO_REJECT_NONE;
        if(h.preparing()){
            const auto& t=frame.temporal;
            // Worker jobs retain identity after relinquishing the original
            // when it is too old ever to be drawn.
            if(t && t.source<h.clock.visible && t.stream==h.stream && t.revision==h.revision)return true;
            if(!h.valid(t)){h.row.rejection=ISO_REJECT_TOKEN;return false;}
            return true;
        }
        return h.eligible(frame.temporal);
    };
    iso::windows::WindowsGpuWorker::Delivery delivery;
    auto& h=history_;
    iso::windows::WindowsGpuWorker::PollInfo poll;
    poll.stream=h.stream;poll.revision=h.revision;
    if(h.preparing()){poll.visible=h.clock.visible;poll.latest=h.due();}
    const bool received=windowsGpu_->pollEffective(windowsGeneration_,delivery,eligible,&current,&poll);
    for(unsigned i=0;i<poll.completed;++i)h.jobFinished(i+poll.late>=poll.completed);
    if(poll.inspected && h.preparing()){
        h.reservedJob(poll.reserved);
        h.pendingJob(poll.pending);
    }
    if(!received)return;
    h.row.rejection=ISO_REJECT_NONE;
    if (!delivery.result.texture) { windowsGpu_->discardDelivery(); return; }
    temporalWet_=delivery.frame.temporal;
    history_.accept(temporalWet_);
    history_.row.scheduler=delivery.result.scheduler;
    wetTexture_ = delivery.result.texture;
    displayedSlot_ = -1;
    displayedSerial_ = delivery.frame.serial;
    displayedTrigger_ = delivery.frame.trigger;
    displayedReset_ = delivery.frame.reset;
    outputReady_ = true;
    gpuDelivered_ = true;
    traceDeliveredMods(deliveredMods_,delivery.result.mods);
    deliveredMods_ = delivery.result.mods;
    windowsDeliveredModRevisions_ = delivery.result.mods.revisions;
    logicalActive_ = delivery.result.active;
    logicalControlState_ = delivery.result.controlState;
    compatibilityInitialActive_ = -1;
    stats_.lastFrameAgeMilliseconds = delivery.latencySeconds * 1000.0;
    lastSchedulerReported_ = delivery.result.scheduler;
    schedulerReported_ = true;
    updateGpuStatus(iso::GpuSupport::Ready);

}

#endif
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST) || (defined(__APPLE__) && defined(ISO_METAL_CODECS))
void ISODatamosh::recordAsyncControl(unsigned index) {
    if (!asyncControlsEnabled_.load(std::memory_order_acquire)) return;
    const auto canonical = firstBayEquivalent(index);
    const bool action = index == TriggerMosh || index == ResetMosh || index == ResetTriggerMosh ||
        index == FreezeAll || index == FreezeMotion || index == CaptureOnly || index == CaptureMotion ||
        index == PlaybackLoop || index == SliceTrigger || index == MoshBehavior ||
        index == BayOrder || index == SignalOrder ||
        (index >= RandomB1 && index <= RandomAllBays) ||
        canonical == Experiment || canonical == TriggerScript || canonical == ThresholdEnabled;
    auto parameters = snapshotParameters();
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
    if (windowsGpu_) windowsGpu_->publishModIntent(parameters);
#endif
    if (!action) return;
    parameters.resetCrossfade = asyncResetCrossfade_.load(std::memory_order_acquire);
    auto reset = asyncCommittedReset_.load(std::memory_order_acquire);
    // A timed reset is committed by advanceReset, retaining the established
    // dissolve clock. Immediate Reset/Reset+Trigger events retain each token.
    {
        std::lock_guard<std::mutex> lock(resetRequestMutex_);
        if (requestedResetTime_ == 0) reset = resetSerial_.load(std::memory_order_relaxed);
    }
    asyncControls_.observe({parameters, triggerSerial_.load(std::memory_order_acquire), reset, 0,
                            index != CaptureOnly});
}
#endif

#if defined(__APPLE__) && defined(ISO_METAL_CODECS)
void ISODatamosh::cancelMetalStage(){
    if(!metalFrames_.canStage()){
        compute_.cancelMetalInput();
        metalFrames_.cancelStage();
    }
}

bool ISODatamosh::drainMetalRecovery(){
    if(history_.stall || history_.defer)return false;
    if(outputReady_ && wetTexture_ && history_.valid(temporalWet_)){
        // pumpMetal still polls the compatible job on each held draw. Neither
        // cancel it nor tear down the GL output it could eventually replace.
        return !metalFrames_.busy() && !compute_.metalInFlight();
    }
    // During preparation no output owned by the previous codec may be shown.
    // Poll both queues, using the same retirement fence as a profile change.
    return formatFinished() && !computeRetirementPoisoned_ && !compute_.metalInFlight();
}

bool ISODatamosh::restartMetalRecovery(){
    if(metalFrames_.busy() || compute_.metalInFlight() || computeRetirementPoisoned_)return false;
    if(outputReady_ && wetTexture_ && history_.valid(temporalWet_)){
        // Re-arm the idle delivery path only. Keep the staged action, codec
        // references and persistent GL picture throughout the playback retry.
        if(computeRetiring_)return false;
    }else{
        if(computeFormat_ && !computeRetiring_)return false;
        releaseFormat();
        compatibilityInitialActive_=int(logicalActive_);
        ++formatEpoch_;
    }
    nextCapture_.reset();
    moshCapturePending_=true;
    return true;
}

void ISODatamosh::pumpMetal(uint64_t trigger,uint64_t reset,const iso::Parameters& params){
    using iso::metal::Ticket;
    using iso::metal::Presentation;
    if(history_.stall)return;
    if(history_.defer && metalFrames_.busy()){
        // Benchmark-only hold. Observe command errors without consuming a
        // completed command, reporting progress or copying its IOSurface.
        (void)compute_.metalOutputReady();
        return;
    }
    const auto classify=[&](const Ticket& t){
        if(!t.matches(formatEpoch_,displayedSerial_,trigger,reset,params))
            return Presentation::Discard;
        if(!history_.capacity)return Presentation::Due;
        if(!history_.valid(t.temporal))return Presentation::Discard;
        if(t.temporal.source<history_.clock.visible)return Presentation::Late;
        return history_.preparing() && t.temporal.source>history_.due()
            ? Presentation::Future : Presentation::Due;
    };
    if(!metalFrames_.receiveWhenDue(
        classify,[&]{return compute_.metalOutputReady();},
        [&](bool publish,std::uint32_t& texture){
            return compute_.receiveMetal(publish,texture);
        },
        [&](const Ticket& t,bool late){
            const bool current=t.matches(formatEpoch_,displayedSerial_,trigger,reset,params) &&
                t.temporal.stream==history_.stream && t.temporal.revision==history_.revision;
            // A ticket can become obsolete after its display pin was released.
            // Only a finished job still belonging to this request counts late.
            late=late && current;
            history_.jobFinished(late);
            history_.row.completion_time=iso::temporalTime();
            if(late || !current || !history_.valid(t.temporal)){
                history_.row.candidate=t.temporal.source;
                history_.row.rejection=late?ISO_REJECT_REVERSE:
                    (current?ISO_REJECT_TOKEN:ISO_REJECT_OBSOLETE);
                history_.responsive();
                if(late && !history_.preparing())history_.clock.wait=true;
            }
        },
        [&](const Ticket& t,bool reserved){
            if(reserved)history_.reservedJob(t.temporal.source);
            else history_.pendingJob(t.temporal.source);
        },
        [&](const Ticket& t,const iso::GpuCodecResult& result){
            temporalWet_=t.temporal;
            metalDisplayedSchedule_=result.scheduler;
            metalSourceCallback_=t.callback;
            stats_.lastFrameAgeMilliseconds=1000.0*(std::chrono::duration<double>(
                std::chrono::steady_clock::now()-started_).count()-t.time);
            acceptGpu(result,t.serial,t.actions.trigger,t.actions.reset);
        }))return;

    if(history_.suspended())return;
    metalFrames_.submit([&]{return compute_.metalInputReady();},
        [&](const Ticket& t,iso::GpuCodecResult& result){
            const auto& a=t.actions;
            std::string error;
            // Zero selects the already fenced IOSurface, never the current
            // host input. The exact capture time drives the temporal effects.
            const bool ok=compute_.process(0,width_,height_,a.parameters,t.time,
                a.trigger,a.reset,(a.reset&1u)!=0,result,error,t.initialActive,
                t.initialControl.valid?&t.initialControl:nullptr);
            for(const auto& line:compute_.takeModDiagnostics())FFGLLog::LogToHost(line.c_str());
            for(const auto& line:compute_.takeOptimizationDiagnostics())FFGLLog::LogToHost(line.c_str());
            if(!ok)throw iso::GpuFault(compute_.lastFailure(),"Metal submission failed: "+error);
            ++stats_.submitted;lastSubmittedSerial_=t.serial;
            const auto state=classify(t);
            if(state==Presentation::Future || state==Presentation::Due)
                history_.pendingJob(t.temporal.source);
            compatibilityInitialActive_=-1;
        });
}
#endif

bool ISODatamosh::captureGpu(const FFGLTextureStruct& texture, double now,
                           uint64_t trigger, uint64_t reset, const iso::Parameters& parameters) {
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
    return captureWindowsGpu(texture, now, trigger, reset, parameters);
#else
    const int query = beginGpuTime(false);
    glBindFramebuffer(GL_FRAMEBUFFER, captureFbo_);
    if (!glChecks_.complete(GL_DRAW_FRAMEBUFFER, "gpu-capture-target")) {
        endGpuTime(query);
        failCompute(iso::GpuFailure::Transfer);
        return false;
    }
    glViewport(0, 0, width_, height_);
    glDisable(GL_DITHER);
    glDisable(GL_COLOR_LOGIC_OP);
    draw(texture.Handle, static_cast<float>(texture.Width) / texture.HardwareWidth,
         static_cast<float>(texture.Height) / texture.HardwareHeight, 0, iso::AlphaMode::Source);
    if (const auto code=glChecks_.check("gpu-capture-draw")) {
        endGpuTime(query);
        failCompute(code==GL_OUT_OF_MEMORY ? iso::GpuFailure::Memory : iso::GpuFailure::Transfer);
        return false;
    }
    const int initialActive=compatibilityInitialActive_>=0?int(logicalActive_):-1;
    const auto* initialControl=compatibilityInitialActive_>=0&&logicalControlState_.valid?&logicalControlState_:nullptr;
#if defined(__APPLE__) && defined(ISO_METAL_CODECS)
    endGpuTime(query);
    iso::metal::Ticket t;
    t.temporal=temporalCurrent_;
    t.actions=pendingAsyncControl_?*pendingAsyncControl_:iso::AsyncControlSnapshot{parameters,trigger,reset,0};
    auto& p=t.actions.parameters;
    p.codec=parameters.codec;p.motionQuality=parameters.motionQuality;
    p.codecDetail=parameters.codecDetail;p.resetCrossfade=parameters.resetCrossfade;
    t.epoch=formatEpoch_;t.serial=captureSerial_+1;t.callback=metalCallback_;t.time=now;
    t.initialActive=initialActive;
    if(initialControl)t.initialControl=*initialControl;
    compute_.stageMetal(captureTexture_,width_,height_,parameters.codec);
    metalFrames_.stage(t);
    if(pendingAsyncControl_)asyncControls_.accepted(t.actions.sequence);
    ++captureSerial_;++stats_.captures;++stats_.gpuInputFrames;
    computeProfileReady_=true;computeCodec_=parameters.codec;
    computeQuality_=parameters.motionQuality;computeDetail_=parameters.codecDetail;
    return true;
#else
    // Linux-only immediate codec reference for the portable test host.
    iso::GpuCodecResult result;
    std::string error;
    const bool success = compute_.process(captureTexture_, width_, height_, parameters, now,
                                         trigger, reset, (reset & 1u) != 0, result, error, initialActive, initialControl);
    for (const auto& diagnostic : compute_.takeModDiagnostics()) FFGLLog::LogToHost(diagnostic.c_str());
    endGpuTime(query);
    for (const auto& line : compute_.takeOptimizationDiagnostics()) FFGLLog::LogToHost(line.c_str());
    if (!success || !result.texture) {
        failCompute(success ? iso::GpuFailure::Processing : compute_.lastFailure());
        logOnce("ISO DataMosh GPU engine: " + error + "; using the FFglitch CPU engine. Reset Mosh retries the GPU.");
        return false;
    }
    computeProfileReady_ = true;
    computeCodec_ = parameters.codec;
    computeQuality_ = parameters.motionQuality;
    computeDetail_ = parameters.codecDetail;
    ++stats_.captures; ++stats_.gpuInputFrames;
    temporalWet_=temporalCurrent_;
    acceptGpu(result,++captureSerial_,trigger,reset);
    return outputReady_;
#endif
#endif
}

void ISODatamosh::acceptGpu(const iso::GpuCodecResult& result,uint64_t serial,uint64_t trigger,uint64_t reset) {
    displayedSlot_ = -1;
    history_.accept(temporalWet_);
    history_.row.scheduler=result.scheduler;
    wetTexture_ = result.texture;
    displayedSerial_ = serial;
    displayedTrigger_ = trigger; displayedReset_ = reset;
    outputReady_ = result.texture != 0;
    traceDeliveredMods(deliveredMods_,result.mods);
    deliveredMods_ = result.mods;
    gpuDelivered_ = true;
    compute_.setModPreparationEnabled(true);
    logicalActive_ = result.active;
    logicalControlState_ = result.controlState;
    updateGpuStatus(iso::GpuSupport::Ready);

    // Report submitted scheduling only when its configuration changes. This
    // path reads CPU metadata; optional GPU repair telemetry is queried by
    // diagnostic tools outside the timed render callback.
    const auto& schedule = result.scheduler;
    if (schedule.struct_size == sizeof(schedule) && !schedule.intra &&
        schedule.submitted_schedule != ISO_GPU_SCHEDULE_NONE &&
        (!schedulerReported_ || schedule.codec != lastSchedulerReported_.codec ||
         schedule.submitted_schedule != lastSchedulerReported_.submitted_schedule ||
         schedule.lanes != lastSchedulerReported_.lanes ||
         schedule.search_workgroups != lastSchedulerReported_.search_workgroups ||
         schedule.dispatches != lastSchedulerReported_.dispatches)) {
        std::array<char, 256> message{};
        std::snprintf(message.data(), message.size(),
            "ISO DataMosh GPU scheduler: codec=%s; submitted=%s; lanes=%u; search_workgroups=%u; dispatches=%u; repair=%s",
            schedule.codec == 1 ? "MPEG-2" : "MPEG-4 Part 2",
            iso::gpuScheduleName(schedule.submitted_schedule), unsigned(schedule.lanes),
            unsigned(schedule.search_workgroups), unsigned(schedule.dispatches),
            schedule.guard_known ? "not-required" : "not-queried");
        FFGLLog::LogToHost(message.data());
        lastSchedulerReported_ = schedule;
        schedulerReported_ = true;
    }
}

void ISODatamosh::retireCpuJobs() {
    // Keep the displayed GL slot and original, including their last-use
    // fences. Release only jobs that cannot be presented after the restart.
    cpuReserved_.reset();
    for(auto& slot:readbacks_)slot.request={};
    if(worker_)worker_->requestRetirement();
}

void ISODatamosh::pollCpu(uint64_t trigger, uint64_t reset, const iso::Parameters& parameters) {
    auto& h=history_;
    if(h.stall || h.defer)return;
    receiveOutput(trigger,reset,parameters);
    // A superseded decoder result still proves progress. A queued input,
    // repeated poll of an early result, or dry draw does not.
    const auto completed=worker_->completedJobs();
    if(completed!=cpuCompletions_){
        h.recovery.completions+=unsigned(completed-cpuCompletions_);
        h.recovery.lastWork=h.recovery.active;
        cpuCompletions_=completed;
    }
    if(h.preparing() && !h.row.fresh && h.recovery.late>=2)
        h.pendingJob(h.oldestPending(temporalCurrent_));
}

void ISODatamosh::receiveOutput(uint64_t trigger, uint64_t reset, const iso::Parameters& parameters) {
    const int destination = freeOutputSlot();
    if (destination < 0) { ++stats_.outputBusy; return; }
    // The worker's mailbox is latest-only. Hold one early result outside
    // it so a newer completion cannot erase the picture that is due next.
    const bool reserved=bool(cpuReserved_);
    auto output = reserved ? std::move(cpuReserved_) : worker_->takeLatest();
    if (!output) return;
    struct RecycleOnExit {
        iso::MoshWorker& worker;
        std::unique_ptr<iso::FrameResult>& result;
        ~RecycleOnExit() { worker.recycleOutput(std::move(result)); }
    } recycle{*worker_, output};
    history_.row.candidate=output->temporal.source;
    if(!reserved)history_.row.completion_time=iso::temporalTime();
    if (output->formatEpoch != formatEpoch_ || output->triggerSerial != trigger ||
        output->resetSerial != reset || !sameProcessingGeneration(output->params, parameters) ||
        output->params.behavior!=parameters.behavior ||
        output->serial <= displayedSerial_) { history_.row.rejection=ISO_REJECT_OBSOLETE; ++stats_.staleResults; return; }
    if (!output->valid) {
        if (output->params.hasActiveMod()) outputReady_ = false;
        setCpuError(output->failure == iso::CpuError::None ? iso::CpuError::Frame : output->failure, output->serial);
        if (cpuError_ == iso::CpuError::Memory) FFGLLog::LogToHost(iso::cpuErrorLabel(cpuError_));
        else logOnce("ISO DataMosh codec: " + (output->error.empty() ? std::string(iso::cpuErrorLabel(cpuError_)) : output->error));
        return;
    }
    const size_t pixels = static_cast<size_t>(width_) * height_;
    if (output->width != width_ || output->height != height_) {
        setCpuError(iso::CpuError::Frame, output->serial);
        logOnce("ISO DataMosh: codec output dimensions did not match the current format.");
        return;
    }
    if (!gpuReady_ && output->payloadKind != iso::PayloadKind::Rgba8) {
        ++stats_.staleResults; return;
    }
    auto& h=history_;
    const auto& t=output->temporal;
    if(h.capacity && h.valid(t)){
        if(!reserved)h.recovery.classify(t.source<h.clock.visible);
        if(h.preparing() && t.source>h.due()){
            h.reservedJob(t.source);
            cpuReserved_=std::move(output);
            return;
        }
    }
    if(!h.eligible(t)){++stats_.staleResults;return;}
    auto& target = outputs_[destination];
    bool success = false;
    std::string error;
    const int query = beginGpuTime(true);
    if (output->payloadKind == iso::PayloadKind::Yuv420Rgb) {
        if (rgbOnlyGpuOutput_ && output->yuv.width == width_ && output->yuv.height == height_) {
            success = gpu_.convertOutputRgb(output->yuv.planes.data(), output->yuv.strides.data(),
                                           target.image, error);
            if (success) {
                stats_.uploadBytes += target.image.bytesUploaded;
                ++stats_.gpuOutputFrames;
            }
        } else error = "RGB-only decoded frame or presentation capability was invalid";
    } else if (output->payloadKind == iso::PayloadKind::Yuv420) {
        auto* alpha = findCapture(output->captureLease);
        const bool hasAlpha = alpha || (!output->captureLease && output->alpha.size() == pixels);
        if (output->yuv.width == width_ && output->yuv.height == height_ && hasAlpha) {
            success = gpu_.convertOutput(output->yuv.planes.data(), output->yuv.strides.data(),
                alpha ? nullptr : output->alpha.data(), width_, alpha ? alpha->texture : 0,
                alpha && alpha->fullRgba, target.image, error);
            if (alpha) markCaptureRead(*alpha);
            if (success) {
                stats_.uploadBytes += target.image.bytesUploaded;
                ++stats_.gpuOutputFrames;
            }
        } else error = "decoded frame or matching alpha was invalid";
    } else if (output->payloadKind == iso::PayloadKind::CapturedRgba) {
        auto* captured = findCapture(output->captureLease);
        if (captured && captured->fullRgba) {
            success = gpu_.copyCapture(captured->texture, target.image, error);
            markCaptureRead(*captured);
            if (success) ++stats_.gpuIdleFrames;
        } else error = "idle capture ownership did not match its result";
    } else if (output->wetRgba.size() == pixels*4) {
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, target.image.rgba);
        if (!glChecks_.check("rgba-bind")) {
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width_, height_, GL_RGBA, GL_UNSIGNED_BYTE,
                            output->wetRgba.data());
            success = !glChecks_.check("rgba-upload");
        }
        if (success) stats_.uploadBytes += pixels*4;
        else error = "RGBA texture upload failed";
    } else error = "RGBA result size did not match the current format";
    endGpuTime(query);
    if (!success) {
        history_.row.rejection=ISO_REJECT_UPLOAD;
        setCpuError(iso::CpuError::Frame, output->serial);
        target.fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        if (!target.fence) {
            target.poisoned = true;
            disableGpu("output-resource fence allocation failed");
        }
        if (output->payloadKind != iso::PayloadKind::Rgba8) disableGpu(error);
        else if (output->wetRgba.size() == pixels*4) transferFailure();
        else logOnce("ISO DataMosh: " + error);
        glFlush();
        return;
    }
    // Commit only a complete image. The former display keeps its own last-read
    // fence until it becomes a reusable destination on a subsequent host frame.
    temporalWet_=output->temporal;
    history_.accept(temporalWet_);
    displayedSlot_ = destination;
    wetTexture_ = target.image.rgba;
    displayedSerial_ = output->serial;
    displayedTrigger_ = trigger;
    displayedReset_ = reset;
    outputReady_ = true;
    if (output->params.behavior == parameters.behavior) logicalActive_ = output->active;
    logicalControlState_ = output->controlState;
    compatibilityInitialActive_ = -1;
    ++stats_.accepted;
    recordDelivery(output->active);
    if (profiling_) {
        const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - started_).count();
        stats_.lastFrameAgeMilliseconds = std::max(0.0, (now - output->timestampSeconds)*1000.0);
        stats_.lastStages = output->stages;
        stats_.workerMilliseconds += output->processingMilliseconds;
        const auto& from = output->stages;
        auto& total = stats_.accumulatedStages;
        total.inputMilliseconds += from.inputMilliseconds;
        total.encodeMilliseconds += from.encodeMilliseconds;
        total.parseMilliseconds += from.parseMilliseconds;
        total.motionMilliseconds += from.motionMilliseconds;
        total.scriptMilliseconds += from.scriptMilliseconds;
        total.rewriteMilliseconds += from.rewriteMilliseconds;
        total.packetMilliseconds += from.packetMilliseconds;
        total.decodeMilliseconds += from.decodeMilliseconds;
        total.outputMilliseconds += from.outputMilliseconds;
        total.packetCopies += from.packetCopies;
        total.packetBytesCopied += from.packetBytesCopied;
        total.packetScratchGrowths += from.packetScratchGrowths;
        total.packetScratchCapacity = std::max(total.packetScratchCapacity, from.packetScratchCapacity);
        total.emissionSkips += from.emissionSkips;
    }
}

void ISODatamosh::logProfile() {
    // Opt-in teardown logging avoids formatting/allocation in ProcessOpenGL.
    // Worker/stage means cover accepted results only; superseded results are
    // intentionally not represented as a measurement of total process CPU.
    const auto mean = [](double total, uint64_t count) { return count ? total / count : 0.0; };
    const auto number = [](uint64_t value) { return static_cast<unsigned long long>(value); };
    char message[2048];
    std::snprintf(message, sizeof(message),
        "ISO DataMosh profile: scope=instance_lifetime; scratch_reuse=%d upload_pbo=%d "
        "captures=%llu submitted=%llu accepted=%llu "
        "capture_drops=%llu stale_results=%llu output_busy_polls=%llu readback_bytes=%llu upload_bytes=%llu "
        "lease_high_water=%llu gpu_input_frames=%llu gpu_output_frames=%llu gpu_idle_frames=%llu fallbacks=%llu "
        "accepted_worker_mean_elapsed_ms=%.6f render_mean_elapsed_ms=%.6f render_samples=%llu "
        "capture_gpu_mean_ms=%.6f capture_gpu_samples=%llu output_gpu_mean_ms=%.6f output_gpu_samples=%llu "
        "last_accepted_age_ms=%.6f",
        int(reusePacketScratch_), int(uploadPbo_),
        number(stats_.captures), number(stats_.submitted), number(stats_.accepted),
        number(stats_.captureDrops), number(stats_.staleResults), number(stats_.outputBusy),
        number(stats_.readbackBytes), number(stats_.uploadBytes), number(stats_.leaseHighWater),
        number(stats_.gpuInputFrames), number(stats_.gpuOutputFrames), number(stats_.gpuIdleFrames),
        number(stats_.fallbackCount), mean(stats_.workerMilliseconds, stats_.accepted),
        mean(stats_.renderMilliseconds, stats_.renderSamples), number(stats_.renderSamples),
        mean(stats_.captureGpuMilliseconds, stats_.captureGpuSamples), number(stats_.captureGpuSamples),
        mean(stats_.outputGpuMilliseconds, stats_.outputGpuSamples), number(stats_.outputGpuSamples),
        stats_.lastFrameAgeMilliseconds);
    FFGLLog::LogToHost(message);
    const auto& total = stats_.accumulatedStages;
    std::snprintf(message, sizeof(message),
        "ISO DataMosh profile: scope=accepted_results; stage_mean_elapsed_ms "
        "input=%.6f encode=%.6f parse=%.6f motion=%.6f script=%.6f rewrite=%.6f packet=%.6f decode=%.6f output=%.6f; "
        "packet_copies=%llu packet_bytes_copied=%llu scratch_growths=%llu scratch_capacity_max=%llu emission_skips=%llu",
        mean(total.inputMilliseconds, stats_.accepted), mean(total.encodeMilliseconds, stats_.accepted),
        mean(total.parseMilliseconds, stats_.accepted), mean(total.motionMilliseconds, stats_.accepted),
        mean(total.scriptMilliseconds, stats_.accepted), mean(total.rewriteMilliseconds, stats_.accepted),
        mean(total.packetMilliseconds, stats_.accepted), mean(total.decodeMilliseconds, stats_.accepted),
        mean(total.outputMilliseconds, stats_.accepted), number(total.packetCopies), number(total.packetBytesCopied),
        number(total.packetScratchGrowths), number(total.packetScratchCapacity), number(total.emissionSkips));
    FFGLLog::LogToHost(message);
}

int ISODatamosh::beginGpuTime(bool output) {
    if (!profiling_) return -1;
    for (size_t i = 0; i < gpuQueries_.size(); ++i) {
        auto& query = gpuQueries_[i];
        if (!query.pending && query.first && query.last) {
            query.output = output;
            glQueryCounter(query.first, GL_TIMESTAMP);
            return static_cast<int>(i);
        }
    }
    return -1;
}

void ISODatamosh::endGpuTime(int index) {
    if (index < 0) return;
    auto& query = gpuQueries_[index];
    glQueryCounter(query.last, GL_TIMESTAMP);
    query.pending = true;
}

void ISODatamosh::collectGpuTimes() {
    if (!profiling_) return;
    for (auto& query : gpuQueries_) {
        if (!query.pending) continue;
        GLint available = 0;
        glGetQueryObjectiv(query.last, GL_QUERY_RESULT_AVAILABLE, &available);
        if (!available) continue;
        GLuint64 first = 0, last = 0;
        glGetQueryObjectui64v(query.first, GL_QUERY_RESULT, &first);
        glGetQueryObjectui64v(query.last, GL_QUERY_RESULT, &last);
        const double elapsed = last >= first ? static_cast<double>(last-first)/1000000.0 : 0.0;
        if (query.output) { stats_.outputGpuMilliseconds += elapsed; ++stats_.outputGpuSamples; }
        else { stats_.captureGpuMilliseconds += elapsed; ++stats_.captureGpuSamples; }
        query.pending = false;
    }
}

void ISODatamosh::draw(GLuint image, float maxU, float maxV,
                     int operation, iso::AlphaMode alphaMode) {
    glUseProgram(program_);
    glBindVertexArray(vao_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, image);
    glBindSampler(0, sampler_);
    glUniform2f(uvUniform_, maxU, maxV);
    glUniform1i(operationUniform_, operation);
    glUniform1i(alphaUniform_, alphaMode == iso::AlphaMode::Source ? 1 : 0);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

bool ISODatamosh::ensureSourceAlphaProgram() {
    if (!sourceAlphaProgram_ && !sourceAlphaFailed_) {
        sourceAlphaProgram_ = createProgram(SourceAlphaFragmentShader);
        if (sourceAlphaProgram_) {
            glUseProgram(sourceAlphaProgram_);
            glUniform1i(glGetUniformLocation(sourceAlphaProgram_, "moshImage"), 0);
            glUniform1i(glGetUniformLocation(sourceAlphaProgram_, "sourceImage"), 1);
            sourceAlphaUV_ = glGetUniformLocation(sourceAlphaProgram_, "sourceMaxUV");
            if (sourceAlphaUV_ < 0) {
                glDeleteProgram(sourceAlphaProgram_);
                sourceAlphaProgram_ = 0;
            }
        }
        if (!sourceAlphaProgram_) {
            sourceAlphaFailed_ = true;
            logOnce("Full-resolution source alpha shader unavailable; using captured alpha.");
        }
    }
    return sourceAlphaProgram_ != 0;
}

void ISODatamosh::drawOnlyMosh(const FFGLTextureStruct& source, iso::AlphaMode alphaMode) {
    if (alphaMode != iso::AlphaMode::Source) {
        draw(wetTexture_, 1, 1, 1, alphaMode);
        return;
    }
    if (!ensureSourceAlphaProgram()) {
        draw(wetTexture_, 1, 1, 1, alphaMode);
        return;
    }
    glUseProgram(sourceAlphaProgram_);
    glBindVertexArray(vao_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, wetTexture_);
    glBindSampler(0, sampler_);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, source.Handle);
    glBindSampler(1, sampler_);
    glUniform2f(sourceAlphaUV_, static_cast<float>(source.Width) / source.HardwareWidth,
                static_cast<float>(source.Height) / source.HardwareHeight);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void ISODatamosh::drawComposite(const FFGLTextureStruct& source, iso::AlphaMode alphaMode, int outputMode, float refreshMix) {
    // Shared by the combined outputs and the final blend during a timed reset.
    if (!compositeProgram_ && !compositeFailed_) {
        compositeProgram_ = createProgram(CompositeFragmentShader);
        if (compositeProgram_) {
            glUseProgram(compositeProgram_);
            glUniform1i(glGetUniformLocation(compositeProgram_, "moshImage"), 0);
            glUniform1i(glGetUniformLocation(compositeProgram_, "sourceImage"), 1);
            compositeUV_ = glGetUniformLocation(compositeProgram_, "sourceMaxUV");
            compositeAlpha_ = glGetUniformLocation(compositeProgram_, "sourceAlpha");
            compositeBlend_ = glGetUniformLocation(compositeProgram_, "blendMode");
            compositeOnTop_ = glGetUniformLocation(compositeProgram_, "outputMode");
            compositeRefresh_ = glGetUniformLocation(compositeProgram_, "refreshMix");
        } else {
            compositeFailed_ = true;
            logOnce("Output compositor unavailable; displaying Only Mosh.");
        }
    }
    if (!compositeProgram_) {
        drawOnlyMosh(source, alphaMode);
        return;
    }
    glUseProgram(compositeProgram_);
    glBindVertexArray(vao_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, wetTexture_);
    glBindSampler(0, sampler_);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, source.Handle);
    glBindSampler(1, sampler_);
    glUniform2f(compositeUV_, static_cast<float>(source.Width) / source.HardwareWidth,
                static_cast<float>(source.Height) / source.HardwareHeight);
    glUniform1i(compositeAlpha_, alphaMode == iso::AlphaMode::Source ? 1 : 0);
    glUniform1i(compositeBlend_, static_cast<int>(values_[OutputBlend].load(std::memory_order_relaxed)));
    glUniform1i(compositeOnTop_, outputMode);
    glUniform1f(compositeRefresh_, refreshMix);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

double ISODatamosh::effectiveFrameRate(double now) {
    const bool manual = values_[ProcessRate].load() == ManualRateMode;
    const float requested = values_[ManualMaxFps].load();
    if (!manual || !manualModeActive_) {
        pendingCap_ = appliedCap_ = requested;
    } else if (requested != pendingCap_) {
        pendingCap_ = requested;
        capChangedAt_ = now;
    } else if (now - capChangedAt_ >= 0.150) {
        appliedCap_ = pendingCap_;
    }
    manualModeActive_ = manual;
    return manual ? appliedCap_ : 0.0;
}

bool ISODatamosh::takeCaptureSlot(double now, double fps, bool urgent) {
    constexpr double earlyAllowance = 0.00075;
    const double period = fps > 0.0 ? 1.0 / fps : 0.0;
    if (urgent || fps != previousRate_) {
        previousRate_ = fps;
        nextCapture_.reset();
    }

    const double eligibleThrough = now + earlyAllowance;
    if (nextCapture_ && eligibleThrough < *nextCapture_) return false;
    if (!nextCapture_ || period == 0.0 || now - *nextCapture_ >= 4.0 * period) {
        nextCapture_ = now + period;
    } else {
        // Advance only the deadline; a late callback still receives exactly one slot.
        // The pause check bounds this to five additions even at the early boundary.
        do {
            *nextCapture_ += period;
        } while (*nextCapture_ <= eligibleThrough);
    }
    return true;
}

float ISODatamosh::advanceReset(double now, uint64_t trigger) {
    if (resetSerial_.load(std::memory_order_acquire) != observedReset_) {
        std::lock_guard<std::mutex> lock(resetRequestMutex_);
        observedReset_ = resetSerial_.load(std::memory_order_relaxed);
        if (requestedResetTime_ == 0) {
            committedReset_ = observedReset_;
            refreshDuration_ = 0;
        } else if (refreshDuration_ == 0) {
            refreshStart_ = now;
            refreshDuration_ = requestedResetTime_;
        }
        // During a refresh another reset changes the final action, retaining its clock.
        moshCapturePending_ = true;
    } else if (trigger != seenTrigger_) {
        refreshDuration_ = 0; // A new Trigger Mosh takes over immediately.
    }
    if (refreshDuration_ > 0) {
        const double progress = (now - refreshStart_) / refreshDuration_;
        if (progress < 1) return static_cast<float>(std::max(0.0, progress));
        committedReset_ = observedReset_;
        refreshDuration_ = 0;
    }
    return 0.0f;
}

#include "TemporalPresentation.inc"

FFResult ISODatamosh::ProcessOpenGL(ProcessOpenGLStruct* input) {
    if (!initialized_) return FF_FAIL;
    if (!input || input->numInputTextures < 1 ||
        !input->inputTextures || !input->inputTextures[0]) return invalidInput();
    const FFGLTextureStruct& texture = *input->inputTextures[0];
    if (!texture.Handle || !texture.Width || !texture.Height || !texture.HardwareWidth ||
        !texture.HardwareHeight || texture.Width > texture.HardwareWidth ||
        texture.Height > texture.HardwareHeight) return invalidInput();

    // Establish provenance BEFORE state capture or any plugin GL operations.
    history_.published={};
    if (!glChecks_.begin(texture.Width, texture.Height)) { historyDisconnected_=true;return FF_FAIL; }
    iso::GLTransferChecks::Exit glExit{glChecks_};

    // Admission follows the host callback clock. Uploading a previous result
    // or allocating a new format can take a different amount of time per frame.
    const auto renderStart = std::chrono::steady_clock::now();
    if (firstRender_) {
        // An untouched Off bay is now live. Later hidden automation writes must
        // not seed the first Mod auditioned in that bay.
        std::lock_guard<std::mutex> guard(modSelectionMutex_);
        for (auto& bay : bays_) {
            bay.acceptingInitialSlots = false;
            bay.initialSlotWrites.reset();
        }
        firstRender_ = false;
    }

    struct RenderProfile {
        TransferStats* stats;
        std::chrono::steady_clock::time_point started;
        ~RenderProfile() {
            if (!stats) return;
            stats->renderMilliseconds += std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - started).count();
            ++stats->renderSamples;
        }
    } profile{profiling_ ? &stats_ : nullptr, renderStart};
    DatamoshGLState state;
    state.prepare();
    if (glChecks_.check("host-state")) return FF_FAIL;
    // Reject an unusable host destination before consuming controls or jobs.
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, input->HostFBO);
    if (!glChecks_.complete(GL_DRAW_FRAMEBUFFER, "host-target")) return FF_FAIL;
    if (armHelpOnFrame_) {
        help_.arm();
        armHelpOnFrame_ = false;
    }
    collectGpuTimes();
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST) || (defined(__APPLE__) && defined(ISO_METAL_CODECS))
    // The setter FIFO and this render snapshot share one short critical
    // section. A later setter cannot be followed by an older render snapshot.
    std::unique_lock<std::mutex> controlSnapshotLock(asyncSetterMutex_);
#endif
    auto params = snapshotParameters();
    const double renderTime = std::chrono::duration<double>(renderStart - started_).count();
    const uint64_t trigger = triggerSerial_.load(std::memory_order_acquire);
    const auto profileEdits=profileEdits_.load(std::memory_order_acquire);
    const float fade = advanceReset(renderTime, trigger);
    const uint64_t reset = committedReset_;
    const bool newLogicalTrigger = trigger != seenTrigger_;
    const bool newLogicalReset = reset != seenReset_;
    params.resetCrossfade = refreshDuration_ > 0;
    const bool preferCompute = values_[EngineType].load(std::memory_order_acquire) != 0;
#if defined(__APPLE__) && defined(ISO_METAL_CODECS)
    ++metalCallback_;
    {
        asyncCommittedReset_.store(reset);
        asyncResetCrossfade_.store(params.resetCrossfade);
        if(preferCompute!=computePreference_ || (newLogicalReset && computeFallbackLatched_)){
            asyncControls_.baseline({params,trigger,reset,0});
            asyncControlsEnabled_.store(preferCompute);
        }else if(asyncControlsEnabled_.load())asyncControls_.observe({params,trigger,reset,0});
        pendingAsyncControl_=asyncControls_.front();
        controlSnapshotLock.unlock();
        if(newLogicalReset)cancelMetalStage();
    }
#endif
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
    bool retryWindowsGpu = false;
    asyncCommittedReset_.store(reset, std::memory_order_release);
    asyncResetCrossfade_.store(params.resetCrossfade, std::memory_order_release);
    if (asyncControlsEnabled_.load(std::memory_order_acquire))
        asyncControls_.observe({params, trigger, reset, 0});
    if (windowsGpu_ &&
        (preferCompute != computePreference_ || reset != computeReset_)) {
        retryWindowsGpu = preferCompute && (computeFailed_ ||
            windowsGpu_->status().state == iso::windows::WindowsGpuWorker::State::Failed);
        if (preferCompute != computePreference_ || retryWindowsGpu) {
            // A route handoff assigns its previous actions to the previous
            // route. Baseline inside this SAME snapshot lock, so no subsequent
            // setter can be erased by an older render snapshot.
            asyncControls_.baseline({params, trigger, reset, 0});
            asyncControlsEnabled_.store(preferCompute, std::memory_order_release);
        }
    }
    pendingAsyncControl_ = asyncControls_.front();
    if (windowsGpu_ && preferCompute) windowsGpu_->publishModIntent(params);
    controlSnapshotLock.unlock();
    if (newLogicalReset) invalidateWindowsGpu();
#endif
    if (logicalBehavior_ != params.behavior) {
        logicalBehavior_ = params.behavior;
        logicalActive_ = params.behavior == iso::Behavior::Continuous;
    }
    if (trigger != seenTrigger_) logicalActive_ = true;
    if (reset != seenReset_) logicalActive_ = (reset & 1u) != 0 || params.behavior == iso::Behavior::Continuous;
    if (trigger != seenTrigger_ || reset != seenReset_) {
        if (reset != seenReset_) {
            outputReady_ = false; // A reset returns immediately to clean input.
            engineFps_.reset();
        } else if (outputReady_) {
            // A trigger keeps the already accepted image on screen while the
            // codec captures new motion. Only this held display is retagged;
            // queued results from before the press are still rejected.
            displayedTrigger_ = trigger;
        }
        // Acknowledge the display transition now, and the capture separately
        // when a readback has been queued (including after a busy callback).
        moshCapturePending_ = true;
        seenTrigger_ = trigger;
        seenReset_ = reset;
    }
    const auto resolution = ResolutionScales[static_cast<int>(values_[MoshResolution].load())];
    // Resolve geometry before backend selection, ownership or allocation. Only
    // the wrapper can resample the complete input into the effective codec size.
    const auto geometry = iso::resolveProcessingGeometry(texture.Width, texture.Height,
        resolution.numerator, resolution.denominator, params.codec);
    const int width = geometry.width, height = geometry.height;
    const char* sizeWarning = iso::geometryWarning(geometry.blocked);
    updateProcessingGeometry(geometry);
    if (!sizeWarning && (logicalWidth_ != width || logicalHeight_ != height)) {
        if (logicalWidth_ && logicalHeight_) {
            // A true resolution change has the established fresh-format mode
            // behavior; switching only the engine preserves logical activity.
            logicalActive_ = params.behavior == iso::Behavior::Continuous;
            if (newLogicalTrigger && !newLogicalReset) logicalActive_ = true;
            if (newLogicalReset) logicalActive_ = (reset & 1u) != 0 || params.behavior == iso::Behavior::Continuous;
        }
        logicalWidth_ = width; logicalHeight_ = height;
    }
    if (preferCompute != computePreference_ || reset != computeReset_) {
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
        const bool engineChanged = preferCompute != computePreference_;
        if (windowsGpu_) {
            if (engineChanged) {
                invalidateWindowsGpu(true);
            }
            if (retryWindowsGpu) {
                windowsGpu_->requestRetry();
            }
        }
#endif
        computePreference_ = preferCompute;
        computeReset_ = reset;
        computeFallbackLatched_ = computeFailed_ = false;
        computeFailure_ = iso::GpuFailure::Unknown;
        moshCapturePending_ = true;
    }
    auto support = preferCompute ? iso::gpuSupport(params) : iso::GpuSupport::Compatibility;
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
    if (support == iso::GpuSupport::Ready && windowsGpu_) {
        if (windowsGpu_->status().state == iso::windows::WindowsGpuWorker::State::Stopped && !computeFallbackLatched_) {
            std::string error;
            if (!windowsGpu_->start(error)) {
                failCompute(iso::GpuFailure::Initialization);
                logOnce("ISO DataMosh Windows GPU initialization: " + error);
            }
        }
        serviceWindowsGpu();
        if (asyncControls_.overflowed()) {
            failCompute();
            logOnce("ISO DataMosh Windows GPU: control action backlog exceeded 256 entries; CPU fallback latched.");
        }
    }
    if (support == iso::GpuSupport::Ready && !windowsGpu_) {
        computeFailure_ = iso::GpuFailure::Initialization;
        support = iso::GpuSupport::Failed;
    }
#else
    if (support == iso::GpuSupport::Ready && !compute_.supportsCurrentContext())
        support = iso::GpuSupport::UnsupportedContext;
#endif
#if defined(__APPLE__) && defined(ISO_METAL_CODECS)
    if(preferCompute && asyncControls_.overflowed()){
        failCompute();logOnce("ISO DataMosh Metal: control queue exhausted. Reset Mosh retries the GPU.");
    }
#endif
    if (support == iso::GpuSupport::Ready && !ensureSourceAlphaProgram()) {
        if (!computeFailed_) computeFailure_ = iso::GpuFailure::Shader;
        support = iso::GpuSupport::Failed;
        computeFailed_ = true;
    }
    if (preferCompute && support != iso::GpuSupport::Ready) computeFallbackLatched_ = true;
    if (support == iso::GpuSupport::Ready && computeFallbackLatched_)
        support = computeFailed_ ? iso::GpuSupport::Failed : iso::GpuSupport::ResetRequired;
    history_.stall=history_.benchmark && internalOption("ISO_TEMPORAL_STALL",false);
    history_.defer=history_.benchmark && internalOption("ISO_TEMPORAL_DEFER",false);
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
    if(history_.benchmark && windowsGpu_)windowsGpu_->setDeferCompletionForTest(history_.defer);
#endif
    history_.fail=history_.benchmark && internalOption("ISO_TEMPORAL_FAIL",false);
    history_.forceCpu=history_.benchmark && internalOption("ISO_TEMPORAL_CPU",false);
    history_.reuse=history_.benchmark && internalOption("ISO_TEMPORAL_REUSE",false);
    if(history_.forceCpu && support==iso::GpuSupport::Ready)support=iso::GpuSupport::Failed;
    const bool useCompute = support == iso::GpuSupport::Ready;
#if defined(__APPLE__) && defined(ISO_METAL_CODECS)
    constexpr unsigned gpuRoute=ISO_ROUTE_METAL;
#elif defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
    constexpr unsigned gpuRoute=ISO_ROUTE_WINDOWS;
#else
    constexpr unsigned gpuRoute=ISO_ROUTE_GL;
#endif
    const iso::TemporalHistory::Profile profileId{useCompute?gpuRoute:unsigned(ISO_ROUTE_CPU),
        unsigned(params.codec),unsigned(params.motionQuality),unsigned(params.codecDetail),
        unsigned(width),unsigned(height),unsigned(preferCompute),reset,profileEdits};
    if(!beginHistory(texture,profileId,trigger,reset,
        std::chrono::duration<double>(renderStart.time_since_epoch()).count()))return invalidInput();
    auto& observation=history_.row;
    const double rate=effectiveFrameRate(renderTime);
    const bool intentionalHold=outputReady_ && ((params.freezeAllState&1u)!=0 ||
        (nextCapture_ && !std::isfinite(*nextCapture_)));
    auto& health=history_.recovery;
    health.advance(history_.callbackDelta,history_.interval,rate,intentionalHold || history_.blocked);
    bool observedInput=false;
    glChecks_.format(width, height, useCompute, int(params.codec), formatEpoch_);
    if (!useCompute) {
        deliveredMods_ = {};
        gpuDelivered_ = false;
        compute_.setModPreparationEnabled(false);
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
        if (windowsGpu_) windowsGpu_->setModPreparationEnabled(false);
        if (windowsModCompiler_) windowsModCompiler_->suspend();
#endif
    }
    const bool replaceCompute = useCompute && computeFormat_ && computeProfileReady_ &&
        (params.codec != computeCodec_ || params.motionQuality != computeQuality_ || params.codecDetail != computeDetail_);
    updateGpuStatus(support, sizeWarning);
    if ((computeFormat_ != useCompute || replaceCompute) && width_ && height_) {
        // A codec-engine switch has incompatible reference ownership. Start a
        // new format epoch and reject every outstanding result from the old
        // route. Never mix a CPU clean reference with a GPU moshed reference.
        outputReady_ = false;
        moshCapturePending_ = true;
    }
    try {
        if(history_.suspended()){
            // Do not enter allocation or reset a retiring format on this path.
            // Give in-flight playback one final chance before quarantine.
            if(useCompute && health.phase==iso::RecoveryPhase::Draining && outputReady_ && !history_.copyFault){
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
                receiveWindowsGpu(trigger,reset,params);
#elif defined(__APPLE__) && defined(ISO_METAL_CODECS)
                pumpMetal(trigger,reset,params);
#endif
            }
            if(!observation.fresh)serviceTemporalRecovery();
        }else if ((sizeWarning || useCompute || ensureWorker()) && allocateFormat(geometry, useCompute, replaceCompute)) {
            glChecks_.format(width, height, useCompute, int(params.codec), formatEpoch_);
            if (glChecks_.check("format")) return FF_FAIL;
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
            const auto previousSerial=displayedSerial_;
#endif
            if (!useCompute) {
                collectReadbacks(trigger, reset, params);
                pollCpu(trigger,reset,params);
            }
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
            else receiveWindowsGpu(trigger, reset, params);

#endif
#if defined(__APPLE__) && defined(ISO_METAL_CODECS)
            const auto beforeDelivery=displayedSerial_;
            if(useCompute)pumpMetal(trigger,reset,params);
#endif
            // Check opportunities before considering history pressure.
            const auto generation = params.modGeneration();
            const bool urgent = moshCapturePending_ ||
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST) || (defined(__APPLE__) && defined(ISO_METAL_CODECS))
                (useCompute && asyncControls_.urgentPending()) ||
#endif
                params.freezeAllState != seenFreezeAllState_ ||
                params.codec != seenCodec_ ||
                generation != seenScriptGeneration_ || params.mosh.captureLoopState != seenCaptureLoopState_ ||
                params.mosh.playbackLoopState != seenPlaybackLoopState_;
            const auto savedDeadline=nextCapture_;
            const auto savedRate=previousRate_;
            // Protect a chosen catch-up job from pending-input replacement.
            // We still poll completion and store full-resolution originals.
            const bool opportunity=(useCompute || !health.anchor) &&
#if defined(__APPLE__) && defined(ISO_METAL_CODECS)
                (!useCompute || (metalFrames_.canStage() &&
                 !(history_.preparing() && health.late && metalFrames_.busy()))) &&
#endif
                takeCaptureSlot(renderTime,rate,urgent);
            observation.capture_opportunity=opportunity;
            storeHistory(texture,rate,intentionalHold);
            observedInput=true;
            if(opportunity && !temporalCurrent_){
                nextCapture_=savedDeadline;previousRate_=savedRate;
                observation.capture_denied=1;
                ++stats_.captureDrops;
            }
            if(opportunity && temporalCurrent_){
                const auto before = captureSerial_;
                const double captureTime = std::chrono::duration<double>(std::chrono::steady_clock::now() - started_).count();
                if (useCompute) captureGpu(texture, captureTime, trigger, reset, params);
                else capture(texture, captureTime, trigger, reset, params);
                // A busy transfer pool must not consume the urgent edge. Retry
                // on the next render until a matching capture is actually queued.
                if (captureSerial_ != before) {
                    observation.submitted_source=temporalCurrent_.source;
                    history_.pendingJob(temporalCurrent_.source);
                    observation.submit_time=iso::temporalTime();
                    moshCapturePending_ =
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST) || (defined(__APPLE__) && defined(ISO_METAL_CODECS))
                        useCompute && asyncControls_.urgentPending();
#else
                        false;
#endif
                    seenFreezeAllState_ = params.freezeAllState;
                    seenScriptGeneration_ = generation;
                    seenCodec_ = params.codec;
                    seenCaptureLoopState_ = params.mosh.captureLoopState;
                    seenPlaybackLoopState_ = params.mosh.playbackLoopState;
                }
            }
            // One last nonblocking poll before a dry advance or a timeout.
            // A usable result at the deadline wins, with one credit per draw.
            if(!useCompute && !observation.fresh && (history_.preparing() ||
               health.overdue()!=iso::RecoveryCause::None ||
               iso::stalled(observation.input_time-history_.progress,rate>0?rate:1./history_.interval,intentionalHold)))
                pollCpu(trigger,reset,params);
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
            const bool finalCheck=latePoll_ || history_.preparing() ||
                health.overdue()!=iso::RecoveryCause::None ||
                iso::stalled(observation.input_time-history_.progress,rate>0?rate:1./history_.interval,intentionalHold);
            if(finalCheck && useCompute && computeFormat_ &&
               !computeFailed_ && !computeFallbackLatched_ && previousSerial==displayedSerial_)
                receiveWindowsGpu(trigger, reset, params);
#elif defined(__APPLE__) && defined(ISO_METAL_CODECS)
            // At most one new picture may be credited per host draw.
            if(useCompute && beforeDelivery==displayedSerial_)
                pumpMetal(trigger,reset,params);
#endif
        }
    } catch (const iso::GpuFault& fault) {
        if (useCompute) failCompute(fault.reason);
        else setCpuError(iso::CpuError::Internal);
        logOnce(std::string("ISO DataMosh frame transfer: ") + fault.what());
    } catch (...) {
        if (useCompute) failCompute();
        try { throw; }
        catch (const std::bad_alloc&) {
            if (!useCompute) setCpuError(iso::CpuError::Memory);
            FFGLLog::LogToHost("ISO DataMosh frame transfer: insufficient memory");
        } catch (const std::exception& error) {
            if (!useCompute) setCpuError(iso::CpuError::Internal);
            logOnce(std::string("ISO DataMosh frame transfer: ") + error.what());
        } catch (...) {
            if (!useCompute) setCpuError(iso::CpuError::Internal);
            FFGLLog::LogToHost("ISO DataMosh frame transfer: unexpected exception");
        }
    }

    // Retiring/blocked formats still see every valid full-size input.
    if(!observedInput)storeHistory(texture,rate,intentionalHold);
    checkTemporalHealth(rate,intentionalHold);
    if (glChecks_.check("processing")) return FF_FAIL;
    glBindFramebuffer(GL_FRAMEBUFFER, input->HostFBO);
    if (!glChecks_.complete(GL_DRAW_FRAMEBUFFER, "present-target")) return FF_FAIL;
    const auto& viewport = state.viewport();
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    bool wet=outputReady_ && params.mix>0.f && displayedTrigger_==trigger && displayedReset_==reset;
    const auto original=presentationSource(texture,wet);
    const int outputMode=static_cast<int>(values_[OutputMode].load(std::memory_order_relaxed));
    observation.mode=unsigned(outputMode);observation.alpha=unsigned(params.alphaMode);
    observation.blend=unsigned(values_[OutputBlend].load(std::memory_order_relaxed));
    observation.fade=wet?fade:0;
#if defined(__APPLE__) && defined(ISO_METAL_CODECS)
    presentedWet_=wet;
#endif
    if(wet){
        if (outputMode != 0 || fade > 0)
            drawComposite(original, params.alphaMode, outputMode, fade);
        else
            drawOnlyMosh(original, params.alphaMode);
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
        if (computeFormat_ && windowsGpu_) windowsGpu_->markPresented();
#endif
        if (displayedSlot_ >= 0) {
            auto& slot = outputs_[displayedSlot_];
            if (slot.fence) glDeleteSync(slot.fence);
            slot.fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
            if (!slot.fence) {
                slot.poisoned = true;
                disableGpu("presentation fence allocation failed");
            }
            glFlush();
        }
    } else {
        draw(original.Handle, static_cast<float>(original.Width) / original.HardwareWidth,
             static_cast<float>(original.Height) / original.HardwareHeight, 2, params.alphaMode);
    }
#if defined(__APPLE__) && defined(ISO_METAL_CODECS)
    if(liveCapture_){
        ISOGpuSchedulerInfo info{};info.struct_size=sizeof(info);info.abi_version=ISO_GPU_DIAGNOSTICS_ABI_VERSION;
        const bool active=useCompute && !computeFailed_ && gpuSchedulerInfo(info,0)==ISO_GPU_DIAGNOSTICS_OK;
        using namespace std::chrono;
        liveCapture_->add({duration_cast<nanoseconds>(renderStart.time_since_epoch()).count(),
            duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count(),
            formatEpoch_,info.frame_id,displayedSerial_,reset,uint64_t(params.freezeAllState),
            uint64_t(params.mosh.captureLoopState),uint64_t(params.mosh.playbackLoopState),
            width_,height_,int(params.codec),int(params.passes),active,presentedWet_,computeRetiring_});
    }
#endif
    if (glChecks_.check("presentation")) return FF_FAIL;
    publishPresentation();
    return FF_SUCCESS;
}

iso::Parameters ISODatamosh::snapshotParameters() const {
    const auto value = [&](Parameter id) { return values_[id].load(std::memory_order_relaxed); };
    iso::Parameters p;
    p.behavior = static_cast<iso::Behavior>(static_cast<int>(value(MoshBehavior)));
    p.bayOrder = static_cast<unsigned>(value(BayOrder));
    p.bayMix = value(BayMix) / 100.0f;
    p.passes = static_cast<int>(value(Passes));
    p.density = value(Density) / 100.0f;
    p.motionAmount = value(MotionAmount) / 100.0f;
    p.motionHold = value(MotionHold) / 100.0f;
    p.freezeMotion = value(FreezeMotion) >= 0.5f;
    p.driftX = value(DriftX) / 100.0f;
    p.driftY = value(DriftY) / 100.0f;
    const float uniformScale = value(Scale);
    p.scaleDriftX = std::clamp(uniformScale + value(ScaleDriftX), -400.0f, 400.0f) / 100.0f;
    p.scaleDriftY = std::clamp(uniformScale + value(ScaleDriftY), -400.0f, 400.0f) / 100.0f;
    p.rotationDegreesPerSecond = value(Rotation);
    p.driftAnchorX = value(AnchorX) / 100.0f;
    p.driftAnchorY = value(AnchorY) / 100.0f;
    p.freezeAllState = freezeAllState_.load(std::memory_order_acquire);
    p.refreshInterval = value(RefreshInterval);
    p.sliceRefreshSeconds = value(PatchRefresh);
    p.sliceDelaySeconds = value(SliceDelay);
    p.sliceTriggerMode = static_cast<iso::SliceTriggerMode>(static_cast<int>(value(SliceMode)));
    p.sliceTriggerState = sliceTriggerState_.load(std::memory_order_acquire);
    p.motionSense = value(MotionSense) / 100.0f;
    p.motionIntervalSeconds = value(MotionRate);
    p.staleThreshold = value(StaleThreshold) / 100.0f;
    p.staleDelaySeconds = value(StaleDelay);
    p.staleFadeSeconds = value(StaleFade);
    p.refreshMask = static_cast<iso::RefreshMaskMode>(static_cast<int>(value(MaskRefresh)));
    p.maskThreshold = value(MaskThreshold) / 100.0f;
    p.cutSensitivity = value(CutSense) / 100.0f;
    p.cutHandoffSeconds = value(CutHandoff);
    p.motionHandoffSeconds = value(MotionHandoff);
    p.detectCut = value(CutDetect) >= 0.5f;
    p.randomRefresh = value(RandomRefresh) / 100.0f;
    p.refreshPattern = static_cast<iso::RefreshPattern>(static_cast<int>(value(RefreshPattern)));
    p.patternDirection = static_cast<iso::PatternDirection>(static_cast<int>(value(PatternDirection)));
    p.mix = 1.0f; // Mix is retired: always full processed output.
    p.alphaMode = static_cast<iso::AlphaMode>(static_cast<int>(value(OutputAlpha)));
    p.motionQuality = static_cast<iso::MotionQuality>(static_cast<int>(value(MotionQuality)));
    p.codecDetail = static_cast<iso::CodecDetail>(static_cast<int>(value(CodecDetail)));
    p.codec = static_cast<iso::Codec>(static_cast<int>(value(Codec)));
    snapshotMods(p);
    auto& m = p.mosh;
    m.residualAmount = value(ResidualAmount) / 100.0f;
    m.lumaResidual = value(LumaResidual) / 100.0f;
    m.colorResidual = value(ColorResidual) / 100.0f;
    m.motionGrid = static_cast<int>(value(MotionGrid));
    m.gridAggregation = 0; // Average is permanent; the host selector was removed.
    m.motionStep = value(MotionStep);
    m.deadZone = value(MotionDeadZone);
    m.captureLoopState = captureLoopState_.load(std::memory_order_acquire);
    m.captureOnlyState = captureOnlyState_.load(std::memory_order_acquire);
    m.playbackLoopState = playbackLoopState_.load(std::memory_order_acquire);
    m.motionLoopLength = static_cast<int>(value(MotionLoopLength));
    m.motionLoopSpeed = value(MotionLoopSpeed);
    p.signalOrder = static_cast<unsigned>(value(SignalOrder));
    m.motionLoopDirection = static_cast<int>(value(MotionLoopDirection));
    m.motionDonorMix = value(MotionDonorMix) / 100.0f;
    m.acAmount = value(AcAmount) / 100.0f;
    return p;
}

void ISODatamosh::snapshotMods(iso::Parameters& parameters) const {
    std::lock_guard<std::mutex> guard(modSelectionMutex_);
    parameters.sliceOffset = values_[SliceOffset].load(std::memory_order_relaxed) / 100.0f;
    parameters.sliceTurns = sliceTurns_;
    for (unsigned bay=0; bay<iso::ModBayCount; ++bay) {
        const auto value=[&](unsigned first) { return values_[BayParameter(bay,first)].load(std::memory_order_relaxed); };
        auto& mod=parameters.mod(bay);
        mod.experiment=static_cast<int>(value(Experiment));
        auto& c=mod.script;
        c.customize=1;
        c.seed=1;
        c.resetSerial=bays_[bay].generation.load();
        c.modMix=value(ModMix)/100.0;
        const auto activation=bays_[bay].activation.load();
        c.deactivated=activation&1u;
        c.disableSerial=static_cast<uint32_t>(activation>>1);
        const auto trigger=bays_[bay].trigger.load();
        c.triggerHeld=mod.experiment!=0 && (trigger&255u)==static_cast<unsigned>(mod.experiment);
        c.triggerPress=static_cast<uint32_t>(trigger>>8);
        c.triggerThreshold=value(RandomThresh);
        c.burstFrames=static_cast<int>(value(RandomBurst));
        if (!mod.experiment) continue;
        const auto direction=ScriptParameter(mod.experiment,ScriptDirection);
        c.reverseDisplacement=direction!=ParameterCount && value(direction)==0;
        const auto field=[&](unsigned control) {
            const auto first=ScriptParameter(mod.experiment,control);
            return first<ParameterCount ? value(first) : legacyScriptControl(control).initial;
        };
        c.lengthFrames=static_cast<int>(field(ScriptLength));
        c.amount=field(ScriptAmount);
        c.threshold=field(ScriptThreshold);
        c.percent=field(ScriptPercent);
        c.feedback=field(ScriptFeedback)/100.0;
        if (const auto* def=iso_native_definition(mod.experiment)) {
            c.nativeValueCount=def->parameter_count;
            for (int j=0;j<c.nativeValueCount;++j) c.nativeValues[j]=value(SharedParameter(mod.experiment,j));
        }
    }
}

void ISODatamosh::requestReset(bool triggerAfterReset) {
    // One atomic token carries both generation and action through dropped jobs.
    // A later plain reset cancels a queued combined action; releases do not.
    std::lock_guard<std::mutex> lock(resetRequestMutex_);
    requestedResetTime_ = values_[ResetTime].load();
    const uint64_t generation = (resetSerial_.load(std::memory_order_relaxed) >> 1) + 1;
    resetSerial_.store((generation << 1) | uint64_t(triggerAfterReset), std::memory_order_release);
}

bool ISODatamosh::setFreezeAll(bool held) {
    // Both edges share one atomic generation/state token, including a quick click.
    uint64_t old = freezeAllState_.load(std::memory_order_relaxed);
    uint64_t next;
    do {
        if (((old & 1u) != 0) == held) return false;
        next = (((old >> 1) + 1) << 1) | (held ? 1u : 0u);
    } while (!freezeAllState_.compare_exchange_weak(old, next, std::memory_order_release, std::memory_order_relaxed));
    return held; // True only for a committed press, never on release or repeat.
}

bool ISODatamosh::setCaptureLoop(bool held) {
    // One coherent token carries both press/release edges across dropped jobs.
    uint64_t old = captureLoopState_.load(std::memory_order_relaxed);
    uint64_t next;
    do {
        if (((old & 1u) != 0) == held) return false;
        next = (((old >> 1) + 1) << 1) | (held ? 1u : 0u);
    } while (!captureLoopState_.compare_exchange_weak(old, next, std::memory_order_release, std::memory_order_relaxed));
    return held; // True only for a committed press, never on release or repeat.
}

bool ISODatamosh::setCaptureOnly(bool held) {
    // One coherent token carries both press/release edges across dropped jobs.
    uint64_t old = captureOnlyState_.load(std::memory_order_relaxed);
    uint64_t next;
    do {
        if (((old & 1u) != 0) == held) return false;
        next = (((old >> 1) + 1) << 1) | (held ? 1u : 0u);
    } while (!captureOnlyState_.compare_exchange_weak(old, next, std::memory_order_release, std::memory_order_relaxed));
    return held; // True only for a committed press, never on release or repeat.
}

bool ISODatamosh::setPlaybackLoop(bool held) {
    // One coherent token carries both press/release edges across dropped jobs.
    uint64_t old = playbackLoopState_.load(std::memory_order_relaxed);
    uint64_t next;
    do {
        if (((old & 1u) != 0) == held) return false;
        next = (((old >> 1) + 1) << 1) | (held ? 1u : 0u);
    } while (!playbackLoopState_.compare_exchange_weak(old, next, std::memory_order_release, std::memory_order_relaxed));
    return held; // True only for a committed press, never on release or repeat.
}

bool ISODatamosh::setTriggerSlice(bool held) {
    uint64_t old = sliceTriggerState_.load(std::memory_order_relaxed);
    uint64_t next;
    do {
        if (((old & 1u) != 0) == held) return false;
        next = held ? (((old >> 1) + 1) << 1) | 1u : old & ~uint64_t{1};
    } while (!sliceTriggerState_.compare_exchange_weak(old, next, std::memory_order_release, std::memory_order_relaxed));
    return held; // True only for a committed press, never on release or repeat.
}

FFResult ISODatamosh::SetFloatParameter(unsigned index, float value) {
    if (index >= ParameterCount || !std::isfinite(value)) return FF_FAIL;
    // UI-only writes never acquire the async setter lock, change a Mod intent,
    // take an engine snapshot or enter either platform's control queue.
    if (index >= HelpAttribute) return FF_SUCCESS;
    const auto session = help_.session();
#if defined(__APPLE__) && defined(ISO_METAL_CODECS)
    if(!asyncControlsEnabled_.load(std::memory_order_acquire))return setFloatParameterValue(index,value,session);
#endif
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST) || (defined(__APPLE__) && defined(ISO_METAL_CODECS))
    std::lock_guard<std::mutex> lock(asyncSetterMutex_);
    const auto result = setFloatParameterValue(index, value, session);
    if (result == FF_SUCCESS) recordAsyncControl(index);
    return result;
#else
    return setFloatParameterValue(index, value, session);
#endif
}

FFResult ISODatamosh::setFloatParameterValue(unsigned index, float value, HelpSession session) {
    if (index == OutputFps || index == EngineStatus || (index >= SignalFlowStage1 && index <= SignalFlowStage3)) return FF_SUCCESS;
    if (index >= RandomB1 && index <= RandomAllBays) return randomizeMods(index, value >= 0.5f, session);
    const unsigned bay=bayOf(index);
    const unsigned canonical=firstBayEquivalent(index);
    if (canonical == ThresholdEnabled) {
        const bool disable = value < 0.5f;
        auto old = bays_[bay].activation.load(std::memory_order_relaxed);
        while (bool(old & 1) != disable) {
            const auto next = disable ? (old + 2) | 1u : old & ~uint64_t{1};
            if (bays_[bay].activation.compare_exchange_weak(old, next, std::memory_order_release, std::memory_order_relaxed)) {
                if (session && values_[BayParameter(bay,Experiment)].load() != 0) describe(session, index);
                break;
            }
        }
        return FF_SUCCESS;
    }
    if (canonical == TriggerScript) {
        std::lock_guard<std::mutex> guard(modSelectionMutex_);
        // Accept explicit press/release messages and tag each press with its selection.
        if (value == 0) bays_[bay].trigger.fetch_and(~uint64_t{255}, std::memory_order_release);
        if (value == 1) {
            const auto script = static_cast<unsigned>(values_[BayParameter(bay,Experiment)].load(std::memory_order_acquire));
            if (script != 0) {
                auto old = bays_[bay].trigger.load(std::memory_order_relaxed);
                while ((old & 255u) != script) {
                    const auto next = ((old & ~uint64_t{255}) + 256) | script;
                    if (bays_[bay].trigger.compare_exchange_weak(old, next, std::memory_order_release,
                                                                 std::memory_order_relaxed)) {
                        if (session) describe(session, index);
                        break;
                    }
                }
            }
        }
        return FF_SUCCESS;
    }
    if (retiredParameter(index)) return FF_SUCCESS;
    if (index == FreezeAll) {
        if (setFreezeAll(value >= 0.5f) && session) describe(session, index);
        return FF_SUCCESS;
    }
    if (index == CaptureOnly) {
        if (setCaptureOnly(value >= 0.5f) && session) describe(session, index);
        return FF_SUCCESS;
    }
    if (index == CaptureMotion) {
        if (setCaptureLoop(value >= 0.5f) && session) describe(session, index);
        return FF_SUCCESS;
    }
    if (index == PlaybackLoop) {
        if (setPlaybackLoop(value >= 0.5f) && session) describe(session, index);
        return FF_SUCCESS;
    }
    if (index == SliceTrigger) {
        if (setTriggerSlice(value >= 0.5f) && session) describe(session, index);
        return FF_SUCCESS;
    }
    if (canonical == Experiment) return selectMod(bay,value,session);
    if (index == MaskRefresh && std::round(value) > 2) value = 0; // Retired Edges and Alpha modes restore as Off.
    if (index == RefreshPattern && (std::round(value) == 0 || std::round(value) == 3)) value = 1; // Former Random/Sweep become Rows.
    const auto& spec = Specs[index];
    if (index == SignalOrder && (std::round(value) < 0 || std::round(value) > spec.maximum)) value = spec.initial;
    if (index == OutputBlend && std::round(value) > spec.maximum) value = spec.initial; // Legacy Divide restores as Lighten.
    value = std::clamp(value, spec.minimum, spec.maximum);
    if (spec.type == FF_TYPE_OPTION || integerParameter(index)) value = std::round(value);
    if (index == ManualMaxFps) value = std::round(value * 100.0f) / 100.0f;
    bool capChanged = false;
    if (index == ProcessRate && value > 0 && value < ManualRateMode) {
        const float legacyCap = value == 1 ? 60.0f : 30.0f;
        capChanged = values_[ManualMaxFps].exchange(legacyCap) != legacyCap;
        if (capChanged)
            RaiseParamEvent(ManualMaxFps, FF_EVENT_FLAG_VALUE);
        value = ManualRateMode;
    }
    if (spec.type == FF_TYPE_BOOLEAN || spec.type == FF_TYPE_EVENT) value = value >= 0.5f ? 1.0f : 0.0f;
    if (index == SliceOffset) {
        std::lock_guard<std::mutex> guard(modSelectionMutex_);
        const float previous = values_[index].exchange(value);
        if (value != previous) {
            // Classify adjacent writes here. A whole 0, 50, 100 drag can
            // otherwise look like a single 0 -> 100 jump to the worker.
            const float from = previous / 100.0f, to = value / 100.0f;
            sliceTurns_.hostTracked = true;
            if (iso::sliceOffsetWrap(from, to)) {
                sliceTurns_.record(from, to);
                sliceDragDirection_ = 0;
            } else {
                const int direction = value > previous ? 1 : -1;
                if (sliceDragDirection_ && direction != sliceDragDirection_)
                    sliceTurns_.record(from);
                sliceDragDirection_ = direction;
            }
            if (session) describe(session, index);
        }
        return FF_SUCCESS;
    }
    if (index == BayOrder) {
        std::lock_guard<std::mutex> guard(modSelectionMutex_);
        if (values_[index].exchange(value) != value) {
            updateSignalFlowReadouts(true);
            if (session) describe(session, index);
        }
        return FF_SUCCESS;
    }
    if (canonical >= FirstSharedParameter && canonical < FirstExtraBay) {
        std::lock_guard<std::mutex> guard(modSelectionMutex_);
        auto& state = bays_[bay];
        if (state.acceptingInitialSlots) state.initialSlotWrites.set(canonical - FirstSharedParameter);
        if (!session) {
            values_[index].store(value);
        } else {
            const float previous = values_[index].exchange(value);
            if (previous != value && !state.acceptingInitialSlots) {
                const auto owner = static_cast<unsigned>(values_[BayParameter(bay, Experiment)].load());
                if (iso::sharedBindingForSlot(owner, canonical - FirstSharedParameter))
                    describe(session, index, owner);
            }
        }
        return FF_SUCCESS;
    }
    const float old = values_[index].exchange(value, std::memory_order_acq_rel);
    if(old!=value && (index==EngineType || index==Codec || index==MotionQuality || index==CodecDetail || index==MoshResolution))
        profileEdits_.fetch_add(1,std::memory_order_release);
    if (value > 0.5f && old <= 0.5f) {
        if (index == TriggerMosh) triggerSerial_.fetch_add(1, std::memory_order_release);
        if (index == ResetMosh) requestReset(false);
        if (index == ResetTriggerMosh) requestReset(true);
    }
    if (session && (old != value || capChanged) && (spec.type != FF_TYPE_EVENT || value > 0.5f)) {
        const bool common = canonical >= RandomThresh && canonical <= ModMix;
        if (!common || values_[BayParameter(bay, Experiment)].load() != 0) describe(session, index);
    }
    return FF_SUCCESS;
}

float ISODatamosh::GetFloatParameter(unsigned index) {
    if (index >= HelpAttribute) return 0.0f;
    const unsigned bay=bayOf(index);
    const unsigned canonical=firstBayEquivalent(index);
    if (canonical == ThresholdEnabled) return (bays_[bay].activation.load(std::memory_order_acquire) & 1) ? 0.f : 1.f;
    if (canonical == TriggerScript) {
        const auto id = bays_[bay].trigger.load(std::memory_order_acquire) & 255u;
        return id && id == static_cast<unsigned>(values_[BayParameter(bay,Experiment)].load(std::memory_order_acquire)) ? 1.0f : 0.0f;
    }
    if (index == SliceTrigger) return (sliceTriggerState_.load(std::memory_order_acquire) & 1u) ? 1.0f : 0.0f;
    if (index == PlaybackLoop) return (playbackLoopState_.load(std::memory_order_acquire) & 1u) ? 1.0f : 0.0f;
    if (index == CaptureOnly) return (captureOnlyState_.load(std::memory_order_acquire) & 1u) ? 1.0f : 0.0f;
    if (index == CaptureMotion) return (captureLoopState_.load(std::memory_order_acquire) & 1u) ? 1.0f : 0.0f;
    if (index == FreezeAll) return (freezeAllState_.load(std::memory_order_acquire) & 1u) ? 1.0f : 0.0f;
    return index < ParameterCount ? values_[index].load(std::memory_order_acquire) : 0.0f;
}

int ISODatamosh::engineMonitorReading() const {
    if (processingBlocked_.load()) return BlockedReading;
    return engineFps_.reading(iso::EngineFpsMeter::Clock::now());
}

char* ISODatamosh::GetParamElementName(unsigned index, unsigned element) {
    if (index == HelpAttribute || index == HelpDescription) {
        return element ? nullptr : const_cast<char*>(help_.label(index - HelpAttribute, iso::help::text));
    }
    if (index >= SignalFlowStage1 && index <= SignalFlowStage3) {
        if (element != 0) return nullptr;
        const unsigned state = signalFlowStates_[index - SignalFlowStage1].load(std::memory_order_acquire);
        const auto* option = scriptOption(static_cast<int>(state >> 2));
        thread_local char flow[96];
        std::snprintf(flow, sizeof(flow), "B%u: %s", (state & 3u) + 1, option ? option->label : "Off");
        return flow;
    }
    if (index == EngineStatus) {
        if (element != 0) return nullptr;
        thread_local char status[80];
        formatEngineLabel(engineStatus_.load(std::memory_order_acquire), status, sizeof(status));
        return status;
    }
    if (index != OutputFps) return CFFGLPlugin::GetParamElementName(index, element);
    if (element != 0) return nullptr;
    // The host copies this string after the FFGL call returns. Keep the render
    // thread from changing its backing storage while the host reads it.
    thread_local char label[48];
    const int rate = engineMonitorReading();
    if (const char* status = monitorStatusText(rate)) {
        std::snprintf(label, sizeof(label), "%s", status);
    } else {
        std::snprintf(label, sizeof(label), "%d.%02d fps", rate / 100, rate % 100);
    }
    return label;
}

FFUInt32 ISODatamosh::SetParamElementValue(unsigned index, unsigned element, float value) {
    if (index == HelpAttribute || index == HelpDescription || index == HelpVersion)
        return element == 0 && std::isfinite(value) ? FF_SUCCESS : FF_FAIL;
    if (index == OutputFps || index == EngineStatus || (index >= SignalFlowStage1 && index <= SignalFlowStage3))
        return element == 0 && std::isfinite(value) ? FF_SUCCESS : FF_FAIL;
    return CFFGLPlugin::SetParamElementValue(index, element, value);
}

FFUInt32 ISODatamosh::GetNumPendingParamEvents() const {
    const auto reading = engineMonitorReading();
    return CFFGLPlugin::GetNumPendingParamEvents() + help_.count() + (reading != reportedEngineFps_.load())
        + (engineStatus_.load() != reportedEngineStatus_.load());
}

FFUInt32 ISODatamosh::ConsumeParamEvents(ParamEventStruct* events, FFUInt32 capacity) {
    if (!events) return GetNumPendingParamEvents();
    if (!capacity) return 0;
    auto count = CFFGLPlugin::ConsumeParamEvents(events, capacity);
    if (count < capacity) {
        const auto label = engineStatus_.load(std::memory_order_acquire);
        if (reportedEngineStatus_.exchange(label) != label)
            events[count++] = {EngineStatus, FF_EVENT_FLAG_ELEMENTS};
    }
    if (count < capacity) {
        const auto reading = engineMonitorReading();
        if (reportedEngineFps_.exchange(reading) != reading)
            events[count++] = {OutputFps, FF_EVENT_FLAG_ELEMENTS};
    }
    if (count < capacity) {
        auto* extra = events + count;
        count += help_.consume(capacity - count, iso::help::text,
            [&](unsigned row) {
                *extra++ = {HelpAttribute + row, FF_EVENT_FLAG_ELEMENTS};
            });
    }
    return count;
}

char* ISODatamosh::GetParameterDisplay(unsigned index) {
    if (index == HelpAttribute || index == HelpDescription || index == HelpVersion)
        return GetParamElementName(index, 0);
    if (index == OutputFps || index == EngineStatus || (index >= SignalFlowStage1 && index <= SignalFlowStage3))
        return GetParamElementName(index, 0);
    if (index >= ParameterCount) return nullptr;
    const float value = GetFloatParameter(index);
    const unsigned bay=bayOf(index);
    const unsigned control = firstBayEquivalent(index);
    if (control == Experiment || index == EngineType || index == SliceMode || index == MaskRefresh || index == ProcessRate) {
        std::snprintf(display_.data(), display_.size(), "%s", optionName(index, static_cast<int>(value)));
    } else if (index == RefreshPattern) {
        const auto axis = static_cast<int>(value);
        for (const auto& option : SliceAxes)
            if (option.id == axis) {
                std::snprintf(display_.data(), display_.size(), "%s", option.label);
                break;
            }
    } else if (Specs[index].type == FF_TYPE_OPTION) {
        const unsigned element = static_cast<unsigned>(value - Specs[index].minimum);
        std::snprintf(display_.data(), display_.size(), "%s", GetParamElementName(index, element));
    } else if (Specs[index].type == FF_TYPE_BOOLEAN || Specs[index].type == FF_TYPE_EVENT) {
        std::snprintf(display_.data(), display_.size(), "%s", value >= 0.5f ? "On" : "Off");
    } else if(const auto* c=sharedControl(index)) {
        const auto* binding=iso::sharedBindingForSlot(static_cast<int>(values_[BayParameter(bay,Experiment)].load(std::memory_order_acquire)),control-FirstSharedParameter);
        std::snprintf(display_.data(),display_.size(),c->integer?"%.0f %s":"%.2f %s",static_cast<double>(value),binding?binding->unit:"");
    } else if (value == 0 && (index == MotionSense || index == RefreshInterval || index == RandomRefresh || index == MotionHandoff || index == StaleThreshold)) {
        std::snprintf(display_.data(), display_.size(), "Off");
    } else if (index == ManualMaxFps) {
        std::snprintf(display_.data(), display_.size(), "%.2f fps", static_cast<double>(value));
    } else if (index == MotionRate && value == 0) {
        std::snprintf(display_.data(), display_.size(), "0 s");
    } else if (index == MotionRate || (index == MotionHandoff && value < 0.01f)) {
        std::snprintf(display_.data(), display_.size(), "%.4g s", static_cast<double>(value));
    } else if (index == ResetTime || index == RefreshInterval || index == PatchRefresh || index == SliceDelay || index == CutHandoff || index == MotionHandoff || index == StaleDelay || index == StaleFade) {
        std::snprintf(display_.data(), display_.size(), "%.2f s", static_cast<double>(value));
    } else if (index == Rotation) {
        std::snprintf(display_.data(), display_.size(), "%.1f deg/s", static_cast<double>(value));
    } else if ((index >= MotionGrid && index <= LumaResidual) || (index >= CaptureOnly && index <= MotionLoopDirection)) {
        const char* unit = index == MotionGrid ? "blocks" :
                           index == MotionLoopLength ? "frames" :
                           (index == MotionStep || index == MotionDeadZone) ? "px" :
                           index == MotionLoopSpeed ? "x" : "%";
        std::snprintf(display_.data(), display_.size(), integerParameter(index) ? "%.0f %s" : "%.2f %s",
                      static_cast<double>(value), unit);
    } else if (integerParameter(index)) {
        std::snprintf(display_.data(), display_.size(), (control == ScriptLength || control == RandomBurst) ? "%.0f frames" : "%.0f", static_cast<double>(value));
    } else if (control == ScriptAmount || control == ScriptThreshold) {
        std::snprintf(display_.data(), display_.size(), "%.2f", static_cast<double>(value));
    } else {
        std::snprintf(display_.data(), display_.size(), "%.1f%%", static_cast<double>(value));
    }
    return display_.data();
}

void ISODatamosh::logOnce(const std::string& error) {
    if (lastError_ == error) return;
    lastError_ = error;
    FFGLLog::LogToHost(error.c_str());
}

std::int32_t ISODatamosh::gpuSchedulerInfo(ISOGpuSchedulerInfo& output,
                                         std::uint32_t flags) noexcept {
    if(flags==ISO_GPU_PRESENTATION){
        if(output.struct_size!=sizeof(ISOPresentationInfo) ||
            output.abi_version!=ISO_GPU_DIAGNOSTICS_ABI_VERSION || output.reserved)
            return ISO_GPU_DIAGNOSTICS_INVALID_ARGUMENT;
        auto& target=*reinterpret_cast<ISOPresentationInfo*>(&output);
        if(target.presentation_version!=ISO_PRESENTATION_VERSION)return ISO_GPU_DIAGNOSTICS_INVALID_ARGUMENT;
        if(!initialized_ || !history_.published.kind || historyDisconnected_.load())return ISO_GPU_DIAGNOSTICS_NO_FRAME;
        target=history_.published;return ISO_GPU_DIAGNOSTICS_OK;
    }
#if defined(__APPLE__) && defined(ISO_METAL_CODECS)
    const bool timing=flags==ISO_GPU_FRAME_TIMING && output.struct_size==sizeof(ISOMetalFrameTiming);
    if((timing || (flags==ISO_GPU_DELIVERY && output.struct_size==sizeof(ISOMetalDelivery))) &&
       output.abi_version==ISO_GPU_DIAGNOSTICS_ABI_VERSION && !output.reserved){
        if(!initialized_ || !computeFormat_ || computeFailed_)return ISO_GPU_DIAGNOSTICS_NO_FRAME;
        if(timing){
            auto& data=*reinterpret_cast<ISOMetalFrameTiming*>(&output);
            data={};data.callback=metalCallback_;data.source_callback=metalSourceCallback_;
            data.captures=captureSerial_;data.asynchronous=1;
            data.in_flight=metalFrames_.busy();data.staged=!metalFrames_.canStage();
        }
        auto& r=*reinterpret_cast<ISOMetalDelivery*>(&output);r={};
        r.epoch=formatEpoch_;r.serial=displayedSerial_;r.width=width_;r.height=height_;
        r.retiring=computeRetiring_;r.wet=presentedWet_;r.draw=0; // Synchronous tracing is unavailable on the queued path.
        r.scheduler.struct_size=sizeof(r.scheduler);r.scheduler.abi_version=ISO_GPU_DIAGNOSTICS_ABI_VERSION;
        compute_.deliveryInfo(r);
        if(!outputReady_ || !metalDisplayedSchedule_.frame_id)return ISO_GPU_DIAGNOSTICS_NO_FRAME;
        r.scheduler=metalDisplayedSchedule_;
        return ISO_GPU_DIAGNOSTICS_OK;
    }
#endif
    if (output.struct_size != sizeof(output) ||
        output.abi_version != ISO_GPU_DIAGNOSTICS_ABI_VERSION || output.reserved != 0 ||
        (flags & ~std::uint32_t(ISO_GPU_DIAGNOSTICS_READ_GUARD)) != 0)
        return ISO_GPU_DIAGNOSTICS_INVALID_ARGUMENT;
    if (!initialized_ || !computeFormat_ || computeRetiring_ || computeFailed_ || !outputReady_)
        return ISO_GPU_DIAGNOSTICS_NO_FRAME;
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
    return windowsGpu_ ? windowsGpu_->schedulerInfo(output, flags) : ISO_GPU_DIAGNOSTICS_NO_FRAME;
#elif defined(__APPLE__) && defined(ISO_METAL_CODECS)
    // Never associate a newer submission's repair flag with a held frame.
    if(!metalDisplayedSchedule_.frame_id)return ISO_GPU_DIAGNOSTICS_NO_FRAME;
    if((flags&ISO_GPU_DIAGNOSTICS_READ_GUARD) && !metalDisplayedSchedule_.guard_known)
        return ISO_GPU_DIAGNOSTICS_READBACK_FAILED;
    output=metalDisplayedSchedule_;
    return ISO_GPU_DIAGNOSTICS_OK;
#else
    return compute_.schedulerInfo(output, flags);
#endif
}

extern "C"
#if !defined(_WIN32)
__attribute__((visibility("default")))
#endif
std::int32_t ISODataMoshGetGpuSchedulerInfo(
    void* instance, ISOGpuSchedulerInfo* output, std::uint32_t flags) {
    if (!instance || !output) return ISO_GPU_DIAGNOSTICS_INVALID_ARGUMENT;
    return static_cast<ISODatamosh*>(static_cast<CFFGLPlugin*>(instance))->gpuSchedulerInfo(*output, flags);
}

std::int32_t ISODatamosh::gpuModInfo(ISOGpuModInfo& output) noexcept {
    if(output.struct_size!=sizeof(output)||output.abi_version!=ISO_GPU_MOD_DIAGNOSTICS_ABI_VERSION||output.reserved)
        return ISO_GPU_DIAGNOSTICS_INVALID_ARGUMENT;
    ISOGpuSchedulerInfo frame{};frame.struct_size=sizeof(frame);frame.abi_version=ISO_GPU_DIAGNOSTICS_ABI_VERSION;
    const auto status=gpuSchedulerInfo(frame,0);
    if(status!=ISO_GPU_DIAGNOSTICS_OK)return status;
    ISOGpuModInfo value{};value.struct_size=sizeof(value);value.abi_version=ISO_GPU_MOD_DIAGNOSTICS_ABI_VERSION;
    value.frame_id=frame.frame_id;value.pending_mask=deliveredMods_.pendingMask;value.failed_mask=deliveredMods_.failedMask;
    for(unsigned bay=0;bay<iso::ModBayCount;++bay){
        value.applied_ids[bay]=deliveredMods_.ids[bay];value.requested_ids[bay]=deliveredMods_.requestedIds[bay];
        value.applied_serials[bay]=deliveredMods_.appliedSerials[bay];value.request_serials[bay]=deliveredMods_.requestSerials[bay];
        value.revisions[bay]=deliveredMods_.revisions[bay];value.seeds[bay]=deliveredMods_.seeds[bay];
    }
    output=value;return ISO_GPU_DIAGNOSTICS_OK;
}
extern "C"
#if !defined(_WIN32)
__attribute__((visibility("default")))
#endif
std::int32_t ISODataMoshGetGpuModInfo(void* instance,ISOGpuModInfo* output) {
    if(!instance||!output)return ISO_GPU_DIAGNOSTICS_INVALID_ARGUMENT;
    return static_cast<ISODatamosh*>(static_cast<CFFGLPlugin*>(instance))->gpuModInfo(*output);
}
