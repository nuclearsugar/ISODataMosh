#pragma once

#include "DatamoshTypes.hpp"
#include <cstdint>

namespace iso {

// Visible working geometry, shared by the FFGL wrapper and direct callers.
// Macroblock storage may be padded beyond the codec's visible-side limit.
inline constexpr std::uint64_t MaxProcessingPixels = 16777216;
inline constexpr int MaxProcessingSide = 8192;
inline constexpr int MaxMpeg4VisibleSide = 8190;

enum class GeometryBlock { None, Area, Width, Height, InvalidScale };
enum class GeometryAdjustment { None, Width, Height, Both };

struct ProcessingGeometry {
    std::uint64_t requestedWidth = 0, requestedHeight = 0;
    int width = 0, height = 0;
    Codec codec = Codec::MPEG4;
    GeometryAdjustment adjustment = GeometryAdjustment::None;
    GeometryBlock blocked = GeometryBlock::None;
    constexpr bool valid() const noexcept {
        return blocked == GeometryBlock::None && width >= 16 && height >= 16;
    }
};

constexpr const char* geometryWarning(GeometryBlock blocked) noexcept {
    switch (blocked) {
    case GeometryBlock::Area: return "Too many pixels: reduce Engine Rez";
    case GeometryBlock::Width: return "Frame too wide: reduce Engine Rez";
    case GeometryBlock::Height: return "Frame too tall: reduce Engine Rez";
    case GeometryBlock::InvalidScale: return "Invalid input";
    case GeometryBlock::None: return nullptr;
    }
    return "Invalid input";
}

// Apply the requested rational scale once, without narrowing or multiplying
// the area until both dimensions are known to fit the shared bounds.
constexpr ProcessingGeometry resolveProcessingGeometry(
    std::uint32_t sourceWidth, std::uint32_t sourceHeight,
    std::uint32_t numerator, std::uint32_t denominator, Codec codec) noexcept {
    ProcessingGeometry result;
    result.codec = codec;
    if (!sourceWidth || !sourceHeight || !numerator || !denominator) {
        result.blocked = GeometryBlock::InvalidScale;
        return result;
    }
    const auto scaledWidth = (std::uint64_t(sourceWidth) * numerator / denominator) & ~std::uint64_t{1};
    const auto scaledHeight = (std::uint64_t(sourceHeight) * numerator / denominator) & ~std::uint64_t{1};
    result.requestedWidth = scaledWidth < 16 ? 16 : scaledWidth;
    result.requestedHeight = scaledHeight < 16 ? 16 : scaledHeight;
    // Requested area has priority: a codec adjustment must never admit an
    // input that already exceeds the host's general processing budget.
    if (result.requestedWidth > MaxProcessingPixels / result.requestedHeight)
        result.blocked = GeometryBlock::Area;
    else if (result.requestedWidth > MaxProcessingSide)
        result.blocked = GeometryBlock::Width;
    else if (result.requestedHeight > MaxProcessingSide)
        result.blocked = GeometryBlock::Height;
    if (result.blocked != GeometryBlock::None) return result;
    result.width = static_cast<int>(result.requestedWidth);
    result.height = static_cast<int>(result.requestedHeight);
    if (codec == Codec::MPEG4) {
        const bool widthLimited = result.width == MaxProcessingSide;
        const bool heightLimited = result.height == MaxProcessingSide;
        if (widthLimited) result.width = MaxMpeg4VisibleSide;
        if (heightLimited) result.height = MaxMpeg4VisibleSide;
        result.adjustment = widthLimited
            ? (heightLimited ? GeometryAdjustment::Both : GeometryAdjustment::Width)
            : (heightLimited ? GeometryAdjustment::Height : GeometryAdjustment::None);
    }
    return result;
}

// Direct engine callers own their exact packed rows/textures. Reject invalid
// geometry rather than changing their stride or silently cropping a resource.
constexpr const char* exactWorkingSizeError(int width, int height, Codec codec) noexcept {
    const int visibleLimit = codec == Codec::MPEG4 ? MaxMpeg4VisibleSide : MaxProcessingSide;
    if (width < 16 || height < 16 || (width & 1) || (height & 1) ||
        width > visibleLimit || height > visibleLimit)
        return codec == Codec::MPEG4
            ? "MPEG-4 requires even working sides from 16 through 8190"
            : "MPEG-2 requires even working sides from 16 through 8192";
    if (std::uint64_t(width) * std::uint64_t(height) > MaxProcessingPixels)
        return "Codec working area exceeds 16777216 pixels";
    return nullptr;
}

} // namespace iso
