#pragma once

#include "DatamoshTypes.hpp"
#include "GpuOptimizationLog.hpp"
#include "GpuFailure.hpp"
#include "mods/GpuModCompiler.hpp"
#include "mods/GpuModCompilerRetirement.hpp"
#include "../../include/ISOGpuDiagnostics.h"
#include <cstdint>
#include <memory>
#include <string>

namespace iso {
namespace regression { struct GpuCodecTestAccess; }

// Capability/error reporting keeps the original engine available. All shipped
// feature controls have GPU implementations; an unknown Mod ID is rejected.
enum class GpuSupport : int {
    Ready = 0, Compatibility, Mods, CutDetection, BlockRefresh, SliceRefresh,
    MotionRefresh, RefreshMask, FreezeAll, MotionLooper, UnsupportedContext,
    Failed, ResetRequired
};
const char* gpuSupportLabel(GpuSupport status) noexcept;
GpuSupport gpuSupport(const Parameters& parameters) noexcept;

struct GpuCodecResult {
    std::uint32_t texture = 0;
    bool active = false;
    bool clean = false;
    std::uint64_t frame = 0;
    CodecControlState controlState;
    GpuModDelivery mods;
    // Submitted schedule only; guarded GPU repair remains unknown until the
    // separate, explicitly requested scalar diagnostic query.
    ISOGpuSchedulerInfo scheduler{};
};

// All methods that own GL resources run on ONE owning context/thread. The
// Windows shared-context route owns this engine exclusively on its worker;
// direct OpenGL and Metal routes use the FFGL render/context thread. Callers
// must never use a worker engine for host-thread diagnostics or destruction.
// CPU work is scalar state/command submission; image, motion, coefficients and
// both prediction histories remain in GL resources throughout process().
class GpuCodecEngine final {
public:
    // False preserves the labs' scalar transform profile for reference gates.
    // The plugin requests the native x64 profile; this is not a host parameter.
    explicit GpuCodecEngine(bool nativeTransform = true);
    ~GpuCodecEngine();
    GpuCodecEngine(const GpuCodecEngine&) = delete;
    GpuCodecEngine& operator=(const GpuCodecEngine&) = delete;
    static bool contextSupported() noexcept;
    // Existing Metal instances validate their retained CGL/device identity and
    // reuse only that lifetime's mapping. A fresh engine uses the static probe.
    bool supportsCurrentContext() const noexcept;
    void setModCompiler(std::shared_ptr<GpuModCompiler> compiler);
    void setModIntentValidator(GpuModIntentValidator validator) { modIntentValidator_=std::move(validator); }
    void setModPreparationEnabled(bool enabled) noexcept;
    GpuModDelivery modStatus() const noexcept;
    std::vector<std::string> takeModDiagnostics();
    std::vector<std::string> takeOptimizationDiagnostics() noexcept { return optimizationLog_.take(); }
    void resetOptimizationDiagnostics() noexcept { optimizationLog_.clear(); }
    // An explicit engine handoff may restore CPU-resident control metadata on
    // the first frame. Picture/reference history still starts with a clean I.
    // A nonzero destination is an active-frame-only RGBA8 texture borrow at the
    // visible engine size. The caller owns it and synchronizes all consumers;
    // inactive output remains the captured input. Zero keeps owned output.
    bool process(std::uint32_t straightTexture, int width, int height,
                 const Parameters& parameters, double now,
                 std::uint64_t trigger, std::uint64_t reset, bool triggerAfterReset,
                 GpuCodecResult& result, std::string& error, int initialActive = -1,
                 const CodecControlState* initialControlState = nullptr,
                 std::uint32_t destinationTexture = 0);
    GpuFailure lastFailure() const noexcept { return lastFailure_; }
    void releaseGL() noexcept;
#if defined(__APPLE__) && defined(ISO_METAL_CODECS)
    void stageMetal(std::uint32_t input,int w,int h,Codec codec);
    bool metalInputReady();
    bool metalOutputReady();
    bool metalInFlight() const noexcept;
    void cancelMetalInput() noexcept;
    bool receiveMetal(bool publish,std::uint32_t& output);
    void deliveryInfo(ISOMetalDelivery&) const noexcept;
#endif
    std::uint64_t allocatedBytes() const noexcept;
    // Read-only on the owning context thread after process() returns. Flags=0
    // is CPU metadata only. READ_GUARD opts into four-byte scalar telemetry,
    // potentially waiting; it is intended for untimed diagnostic tools.
    std::int32_t schedulerInfo(ISOGpuSchedulerInfo& output,
                               std::uint32_t flags=0) noexcept;
private:
    friend struct regression::GpuCodecTestAccess;
    GpuFailure lastFailure_ = GpuFailure::Unknown;
    struct Impl;
    std::unique_ptr<Impl> impl_;
    GpuOptimizationLog optimizationLog_;
    bool nativeTransform_ = true;
    std::shared_ptr<GpuModCompiler> modCompiler_;
    GpuModIntentValidator modIntentValidator_;
    bool modPreparationEnabled_ = false;
    // Keep the public class layout identical for graphics owners and external
    // fixtures. This standard-library-only service starts no thread until a
    // Metal compiler is retired; backend operations remain in the .cpp file.
    GpuModCompilerRetirement modRetirement_;
    std::shared_ptr<GpuModCompiler> deferredModRetirement_;
    bool modCompilerUnavailable_ = false;
};
} // namespace iso
