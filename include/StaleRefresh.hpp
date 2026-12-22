#pragma once

#include "RefreshAnalysis.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace iso {

// Mutable, completed decoder reference, before presentation. The owner must
// supply the complete coded allocation (including partial edge macroblocks).
// Source analysis always uses the visible dimensions; padding is never counted.
struct StaleYuvFrame {
    uint8_t* planes[3]{};
    int strides[3]{};
    int width = 0, height = 0, codedWidth = 0, codedHeight = 0;
};

struct StaleBlockState {
    double quietSeconds = 0, progress = 0;
    double quietCompensation = 0;
    bool valid = false;
};

// The CPU implementation and shaders/common/stale_refresh.glsl.inc share this
// contract. Observe full-pixel YUV differences between the current reconstructed
// mosh and the PREVIOUS FINAL mosh. In particular, our own fade is not motion.
// Blend into the actual decoder reference once, after all predictive Passes.
class StaleRefresh {
public:
    void clear() noexcept { valid_ = false; }
    const std::vector<StaleBlockState>& blocks() const noexcept { return blocks_; }
    size_t allocatedBytes() const noexcept {
        return previous_.capacity() * sizeof(float) + blocks_.capacity() * sizeof(StaleBlockState);
    }

    uint64_t apply(const RefreshSourceView& source, const StaleYuvFrame& wet,
                   const Parameters& p, double now, bool active, bool clean,
                   const RefreshMaskAnalysis& mask, const uint8_t* refreshed = nullptr) {
#if defined(__clang__)
        // Match the separate operations in the GPU shader without changing
        // floating-point behavior of any existing codec or Mod implementation.
#pragma clang fp contract(off)
#endif
        const float threshold = finite(p.staleThreshold, 0, 1);
        if (!active || threshold == 0 || !std::isfinite(now)) {
            clear();
            return 0;
        }
        const float delay = finite(p.staleDelaySeconds, 0, MaxStaleSeconds);
        const float fade = finite(p.staleFadeSeconds, DefaultStaleFadeSeconds, MaxStaleSeconds);
        const int columns = (wet.width + 15) / 16, rows = (wet.height + 15) / 16;
        const bool seed = clean || !valid_ || wet.width != width_ || wet.height != height_ ||
            wet.codedWidth != codedWidth_ || wet.codedHeight != codedHeight_ || now < previousTime_ ||
            threshold != threshold_ || delay != delay_ || fade != fade_;
        const double seconds = seed ? 0 : std::max(0.0, now - previousTime_);
        const size_t codedPixels = size_t(wet.codedWidth) * wet.codedHeight;
        previous_.resize(codedPixels + codedPixels / 2);
        blocks_.resize(size_t(columns) * rows);
        uint64_t faded = 0;
        for (int by = 0; by < rows; ++by) for (int bx = 0; bx < columns; ++bx) {
            const size_t block = size_t(by) * columns + bx;
            auto& state = blocks_[block];
            const bool allowed = clean || mask.allows(block);
            bool reset = seed || !allowed || !state.valid || (refreshed && refreshed[block]);
            if (!reset) {
                uint32_t sums[3]{};
                unsigned samples[3]{};
                for (int plane = 0; plane < 3; ++plane) {
                    const int shift = plane ? 1 : 0;
                    const int stride = wet.codedWidth >> shift;
                    const int x0 = bx * (16 >> shift), y0 = by * (16 >> shift);
                    const int x1 = std::min(x0 + (16 >> shift), wet.width >> shift);
                    const int y1 = std::min(y0 + (16 >> shift), wet.height >> shift);
                    const size_t offset = plane ? codedPixels + size_t(plane - 1) * (codedPixels / 4) : 0;
                    for (int y = y0; y < y1; ++y) {
                        const auto* pixels = wet.planes[plane] + ptrdiff_t(y) * wet.strides[plane];
                        const auto* previous = previous_.data() + offset + size_t(y) * stride;
                        for (int x = x0; x < x1; ++x)
                            sums[plane] += unsigned(std::abs(int(pixels[x]) - rounded(previous[x])));
                    }
                    samples[plane] = unsigned((x1 - x0) * (y1 - y0));
                }
                const double luma = double(sums[0]) / (double(samples[0]) * 219.0);
                const double chroma = double(sums[1] + sums[2]) / (double(samples[1]) * 448.0);
                reset = std::max(luma, chroma) > double(threshold);
            }
            double weight = 0;
            if (reset) {
                state = {};
                state.valid = allowed;
            } else {
                const double old = state.progress;
                const double adjusted = seconds - state.quietCompensation;
                const double accumulated = state.quietSeconds + adjusted;
                state.quietCompensation = (accumulated - state.quietSeconds) - adjusted;
                state.quietSeconds = std::min(double(delay) + double(fade), accumulated);
                if (state.quietSeconds == double(delay) + double(fade)) state.quietCompensation = 0;
                if (state.quietSeconds + 1e-5 >= double(delay) + double(fade)) state.progress = 1;
                else if (fade > 0) state.progress = std::clamp((state.quietSeconds - double(delay)) / double(fade), 0.0, 1.0);
                else state.progress = 0;
                weight = old >= 1 ? 1 : std::clamp((state.progress - old) / (1 - old), 0.0, 1.0);
                if (weight > 0) ++faded;
            }
            for (int plane = 0; plane < 3; ++plane) {
                const int shift = plane ? 1 : 0, side = 16 >> shift;
                const int stride = wet.codedWidth >> shift;
                const int sourceWidth = source.width >> shift, sourceHeight = source.height >> shift;
                const int x0 = bx * side, y0 = by * side;
                const size_t offset = plane ? codedPixels + size_t(plane - 1) * (codedPixels / 4) : 0;
                for (int y = y0; y < y0 + side; ++y) {
                    auto* pixels = wet.planes[plane] + ptrdiff_t(y) * wet.strides[plane];
                    auto* previous = previous_.data() + offset + size_t(y) * stride;
                    const auto* live = source.planes[plane] + ptrdiff_t(std::min(y, sourceHeight - 1)) * source.strides[plane];
                    for (int x = x0; x < x0 + side; ++x) {
                        if (!reset && state.progress > 0) {
                            // Carry sub-byte blending error in the same history
                            // storage. Long/low-contrast fades must not stall
                            // because each individual step rounds to zero.
                            const double candidate = double(pixels[x]) +
                                (double(previous[x]) - double(rounded(previous[x])));
                            const double value = candidate + (double(live[std::min(x, sourceWidth - 1)]) - candidate) * weight;
                            previous[x] = float(std::clamp(value, 0.0, 255.0));
                            pixels[x] = uint8_t(rounded(previous[x]));
                        } else previous[x] = float(pixels[x]);
                    }
                }
            }
        }
        width_ = wet.width; height_ = wet.height;
        codedWidth_ = wet.codedWidth; codedHeight_ = wet.codedHeight;
        threshold_ = threshold; delay_ = delay; fade_ = fade;
        previousTime_ = now; valid_ = true;
        return faded;
    }

private:
    static float finite(float value, float fallback, float maximum) noexcept {
        return std::isfinite(value) ? std::clamp(value, 0.0f, maximum) : fallback;
    }
    static int rounded(float value) noexcept {
        const int whole = int(value);
        return whole + (value - float(whole) >= 0.5f ? 1 : 0);
    }
    bool valid_ = false;
    int width_ = 0, height_ = 0, codedWidth_ = 0, codedHeight_ = 0;
    float threshold_ = 0, delay_ = 0, fade_ = 1;
    double previousTime_ = 0;
    std::vector<float> previous_;
    std::vector<StaleBlockState> blocks_;
};

} // namespace iso
