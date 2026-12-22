#pragma once
// Small common scheduling vocabulary and shader-variant construction. Codec
// arithmetic, predictor dependencies and persistent caches remain codec-owned.
#include "../../include/ISOGpuDiagnostics.h"
#include <cstring>
#include <stdexcept>
#include <string>

namespace iso {
inline const char* gpuScheduleName(int mode) noexcept {
    switch (mode) {
    case ISO_GPU_SCHEDULE_INTRA: return "intra";
    case ISO_GPU_SCHEDULE_RASTER: return "raster";
    case ISO_GPU_SCHEDULE_WAVEFRONT: return "wavefront";
    case ISO_GPU_SCHEDULE_INDEPENDENT_GUARDED: return "independent-guarded";
    case ISO_GPU_SCHEDULE_INDEPENDENT: return "independent";
    default: return "none";
    }
}

inline int epzsLaneOverride(const char* text) {
    if (!text || !*text) return 0;
    if (std::strcmp(text, "32") == 0) return 32;
    if (std::strcmp(text, "64") == 0) return 64;
    throw std::invalid_argument("ISO_DATAMOSH_EPZS_LANES must be exactly 32 or 64, or unset.");
}

inline std::string epzsShaderVariant(const char* source, const char* macroName,
                                     int lanes, int defaultLanes) {
    if (!source || !macroName || (lanes != 32 && lanes != 64))
        throw std::invalid_argument("EPZS shader lanes must be 32 or 64.");
    std::string result(source);
    if (lanes == defaultLanes) return result;
    const auto end = result.find('\n');
    if (result.rfind("#version ", 0) != 0 || end == std::string::npos)
        throw std::invalid_argument("EPZS shader must begin with a version directive.");
    result.insert(end + 1, std::string("#define ") + macroName + " " + std::to_string(lanes) + "\n");
    return result;
}
} // namespace iso
