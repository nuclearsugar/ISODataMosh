#pragma once

#include "DatamoshTypes.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace iso {

// All pointers describe this processed source frame, before motion edits or
// decoder feedback. Pixel rows keep the codec's original capture orientation.
struct RefreshSourceView {
    const uint8_t* planes[3]{};
    int strides[3]{};
    int width = 0, height = 0;
};

// A hard eligibility gate for local intra-block refresh. It does not schedule
// extra refreshes, change the source pixels or mask final presentation alpha.
class RefreshMaskAnalysis {
public:
    void clear() noexcept { enabled_ = false; }
    bool allows(size_t block) const noexcept {
        return !enabled_ || (block < mask_.size() && mask_[block] != 0);
    }
    const std::vector<uint8_t>& mask() const noexcept { return mask_; }
    bool enabled() const noexcept { return enabled_; }

    void prepare(const RefreshSourceView& source, const Parameters& parameters,
                 bool localRefreshAllowed) {
        const auto mode = parameters.refreshMask;
        enabled_ = localRefreshAllowed && (mode == RefreshMaskMode::Bright ||
                   mode == RefreshMaskMode::Dark);
        if (!enabled_) return; // Off retains the original selection fast path.
        const int columns = (source.width + 15) / 16;
        const int rows = (source.height + 15) / 16;
        mask_.resize(static_cast<size_t>(columns) * rows);
        const double threshold = std::isfinite(parameters.maskThreshold)
            ? std::clamp(double(parameters.maskThreshold), 0.0, 1.0) : 0.25;
        const double lumaThreshold = 16.0 + 219.0 * threshold;
        for (int by = 0; by < rows; ++by) {
            const int y0 = by * 16, y1 = std::min(y0 + 16, source.height);
            for (int bx = 0; bx < columns; ++bx) {
                const int x0 = bx * 16, x1 = std::min(x0 + 16, source.width);
                uint32_t sum = 0;
                for (int y = y0; y < y1; ++y) {
                    const auto* row = source.planes[0] + static_cast<ptrdiff_t>(y) * source.strides[0];
                    for (int x = x0; x < x1; ++x) sum += row[x];
                }
                const unsigned count = unsigned((x1 - x0) * (y1 - y0));
                const double cutoff = lumaThreshold * count;
                const bool selected = mode == RefreshMaskMode::Bright ? sum >= cutoff : sum <= cutoff;
                mask_[static_cast<size_t>(by) * columns + bx] = uint8_t(selected);
            }
        }
    }

private:
    bool enabled_ = false;
    std::vector<uint8_t> mask_;
};

// A bounded source-only hard-cut detector. Spatial change must cover much of
// the frame and be abrupt relative to recent change; a large distribution change
// also permits successive cuts. Chroma catches cuts with similar luminance.
// No lookahead is used: the reported cut belongs to the current source frame.
class SourceCutDetector {
public:
    void clear() noexcept { valid_ = false; previousDifference_ = 0; }

    bool update(const RefreshSourceView& source, bool enabled, float sensitivity,
                bool resetBaseline = false) noexcept {
        if (!enabled) { clear(); return false; }
        const int columns = std::min(64, source.width);
        const int rows = std::min(36, source.height);
        const size_t count = static_cast<size_t>(columns) * rows;
        std::array<std::array<unsigned, 16>, 3> hist{};
        for (int y = 0; y < rows; ++y) {
            const int y0 = y * source.height / rows, y1 = (y + 1) * source.height / rows;
            for (int x = 0; x < columns; ++x) {
                const int x0 = x * source.width / columns, x1 = (x + 1) * source.width / columns;
                std::array<unsigned, 3> sum{};
                // Four spatial samples per thumbnail cell reduce phase aliasing
                // without scanning or retaining another full source image.
                for (int sy : {1, 3}) for (int sx : {1, 3}) {
                    const int xx = std::min(source.width - 1, x0 + (x1 - x0) * sx / 4);
                    const int yy = std::min(source.height - 1, y0 + (y1 - y0) * sy / 4);
                    sum[0] += source.planes[0][static_cast<ptrdiff_t>(yy) * source.strides[0] + xx];
                    sum[1] += source.planes[1][static_cast<ptrdiff_t>(yy / 2) * source.strides[1] + xx / 2];
                    sum[2] += source.planes[2][static_cast<ptrdiff_t>(yy / 2) * source.strides[2] + xx / 2];
                }
                auto& pixel = current_[static_cast<size_t>(y) * columns + x];
                for (int plane = 0; plane < 3; ++plane) {
                    pixel[plane] = uint8_t((sum[plane] + 2) / 4);
                    ++hist[plane][pixel[plane] / 16];
                }
            }
        }
        const bool baseline = resetBaseline || !valid_ || width_ != source.width || height_ != source.height;
        bool cut = false;
        double difference = 0;
        if (!baseline) {
            const double sense = std::isfinite(sensitivity)
                ? std::clamp(double(sensitivity), 0.0, 1.0) : 1.0;
            const double threshold = 0.32 - 0.24 * sense;
            const double minimumCoverage = 0.70 - 0.20 * sense;
            size_t changed = 0;
            for (size_t i = 0; i < count; ++i) {
                const double luma = std::abs(int(current_[i][0]) - int(previous_[i][0])) / 219.0;
                const double chroma = (std::abs(int(current_[i][1]) - int(previous_[i][1])) +
                                       std::abs(int(current_[i][2]) - int(previous_[i][2]))) / 448.0;
                const double change = std::max(luma, chroma);
                difference += change;
                changed += change >= threshold * 0.75;
            }
            difference /= count;
            std::array<double, 3> distribution{};
            for (int plane = 0; plane < 3; ++plane) {
                for (int bin = 0; bin < 16; ++bin)
                    distribution[plane] += std::abs(int(hist[plane][bin]) - int(previousHistogram_[plane][bin]));
                distribution[plane] /= 2.0 * count;
            }
            const double histogramChange = std::max(distribution[0], 0.5 * (distribution[1] + distribution[2]));
            const double coverage = double(changed) / count;
            const bool abrupt = difference >= 1.6 * previousDifference_ + 0.02;
            const bool newDistribution = histogramChange >= 0.65;
            cut = difference >= threshold && coverage >= minimumCoverage &&
                  (abrupt || newDistribution);
        }
        // Updating during idle and packet replay prevents a cut from being
        // queued and spuriously applied later when ordinary moshing resumes.
        std::copy_n(current_.begin(), count, previous_.begin());
        previousHistogram_ = hist;
        previousDifference_ = baseline ? 0 : difference;
        width_ = source.width; height_ = source.height; valid_ = true;
        return cut;
    }

private:
    using Sample = std::array<uint8_t, 3>;
    std::array<Sample, 64 * 36> previous_{}, current_{};
    std::array<std::array<unsigned, 16>, 3> previousHistogram_{};
    bool valid_ = false;
    int width_ = 0, height_ = 0;
    double previousDifference_ = 0;
};

} // namespace iso
