#pragma once

#include "DatamoshTypes.hpp"
#include "mods/GpuModCompiler.hpp"
#include <cstdint>
#include <memory>
#include <string>

namespace iso {

// Non-owning GPU view. Never contains or returns CPU image/motion data.
// MPEG-4: sourceBuffer is int[macroblocks*416], destinationBuffer int[macroblocks*8].
// MPEG-2: sourceBuffer and destinationBuffer are ivec4[macroblocks];
// metadataBuffer is ivec4[macroblocks] with intra/forward/backward/coded flags.
struct GpuMotionView {
    Codec codec = Codec::MPEG4;
    uint32_t sourceBuffer = 0;
    uint32_t metadataBuffer = 0; // ignored for MPEG-4
    uint32_t destinationBuffer = 0;
    int width = 0, height = 0;
    int codedWidth = 0, codedHeight = 0;
    int fcode = 6; // MPEG-4 uses each record's actual f_code; MPEG-2 uses this value.
    bool intra = false;
    bool active = true;
    bool changeMotion = true;
    bool resetLoop = false;
    uint32_t analysisControlBuffer = 0;
    bool handoffEligible = false;
    double timestampSeconds = 0;
};

// Shared Core, Drift, Mod bays, Looper, handoff and final motion geometry.
// Caller owns the context and must call releaseGL before destroying that context.
// Scalars/clock stay on the CPU; all vector/history fields stay on the GPU.
class GpuMotionController final {
public:
    GpuMotionController();
    ~GpuMotionController();
    GpuMotionController(const GpuMotionController&) = delete;
    GpuMotionController& operator=(const GpuMotionController&) = delete;

    bool initialize(std::string& error);
    void setModCompiler(std::shared_ptr<GpuModCompiler>);
    Parameters resolveMods(const Parameters&,int gridWidth,int gridHeight,
                           std::uint64_t resetToken,bool admissionEnabled,
                           const GpuModIntentValidator& stillWanted = {});
    GpuModDelivery modStatus() const noexcept;
    std::vector<std::string> takeModDiagnostics();
    bool process(const GpuMotionView& view, const Parameters& parameters,
                 double deltaSeconds, std::string& error);
    void reset() noexcept; // invalidate history without any GPU readback
    // A same-size codec switch keeps the format-independent Looper; a quality
    // or size restart clears it, matching the production codec lifecycle.
    void restart(bool preserveLooper) noexcept;
    void releaseGL() noexcept;
    int recordedCountForControlEvent(std::string& error);
    uint64_t allocatedBytes() const noexcept;

    // Validate selected catalog IDs before allocating or dispatching shaders.
    static bool supports(const Parameters& parameters, std::string* reason = nullptr);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace iso
