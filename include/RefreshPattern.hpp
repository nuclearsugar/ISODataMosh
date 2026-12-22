#pragma once
#include "DatamoshTypes.hpp"
#include <algorithm>
#include <cstddef>
#include <cmath>
#include <numeric>
#include <random>
#include <vector>

namespace iso {
inline bool slicePingPong(PatternDirection direction) {
    return direction == PatternDirection::PingPong || direction == PatternDirection::PingPongDelay;
}
inline size_t slicePeriod(size_t bands, PatternDirection direction) {
    return slicePingPong(direction) && bands > 1 ? 2 * (bands - 1) : bands;
}

inline size_t sliceBand(size_t step, size_t bands, PatternDirection direction, size_t offset) {
    if (direction == PatternDirection::Backward) step = bands - 1 - step;
    else if (slicePingPong(direction) && step >= bands) step = 2 * (bands - 1) - step;
    return (step + offset) % bands;
}

// Independent directional and random clocks feed one intra-block mask.
class RefreshScheduler {
public:
    // GPU control-plane form of the same schedule. It contains no source
    // pixels or motion values. Geometry/permutation is uploaded once per size;
    // each frame uploads only emitted band IDs and a random-order interval.
    struct Plan {
        std::vector<int> bands;
        size_t randomStart = 0, randomCount = 0;
        bool all = false;
    };
    void clear() { *this = RefreshScheduler{}; }

    void resetForFrame(size_t width, size_t height) {
        clear();
        width_ = width; height_ = height;
        columns_ = (width + 15) / 16; rows_ = (height + 15) / 16;
        mask_.assign(columns_ * rows_, 0);
        scrubbed_.resize(std::max(columns_, rows_));
        plan_.bands.reserve(std::max(columns_, rows_) + 2);
        randomOrder_.resize(mask_.size());
        std::iota(randomOrder_.begin(), randomOrder_.end(), size_t{0});
        std::mt19937 rng(0x49534f31u);
        std::shuffle(randomOrder_.begin(), randomOrder_.end(), rng);
    }
    void reset(size_t columns, size_t rows) { resetForFrame(columns * 16, rows * 16); }
    const std::vector<uint8_t>& mask() const { return mask_; }
    const std::vector<size_t>& randomOrder() const { return randomOrder_; }
    const Plan& plan() const { return plan_; }
    bool sliceRunning() const { return manualActive_ || manualPending_; }
    void cancelManual() {
        havePosition_ = false; // Do not replay motion from an inactive engine.
        manualActive_ = manualPending_ = false;
        if (trigger_ == SliceTriggerMode::Manual) resetClock();
    }

    size_t prepare(float sliceSeconds, float randomRate, double dt,
                   RefreshPattern pattern, PatternDirection direction, bool allowed,
                   SliceTriggerMode trigger = SliceTriggerMode::Auto,
                   bool pressed = false, bool held = false, float sliceOffset = 0, float delay = 0,
                   bool controlPlanOnly = false, const SliceTurns* turns = nullptr) {
        planOnly_ = controlPlanOnly;
        plan_.bands.clear(); plan_.randomStart = randomCursor_; plan_.randomCount = 0; plan_.all = false;
        if (!planOnly_) std::fill(mask_.begin(), mask_.end(), 0);
        marked_ = 0;
        if (mask_.empty()) return 0;
        if (trigger != trigger_) {
            manualActive_ = manualPending_ = false;
            resetClock();
            lastStep_ = 0;
            trigger_ = trigger;
        }
        if (trigger == SliceTriggerMode::Manual && pressed) manualPending_ = true;
        const double offset = std::isfinite(sliceOffset) ? std::clamp(double(sliceOffset), 0.0, 1.0) : 0.0;
        const auto serial = turns ? turns->count : 0;
        if (!allowed) {
            // Establish the initial position even on the clean reference frame.
            // An existing position stays paused through Freeze All.
            if (!havePosition_) {
                lastOffset_ = offset;
                lastTurn_ = serial;
                havePosition_ = true;
                offsetPattern_ = pattern;
                offsetDirection_ = direction;
            }
            return 0;
        }
        if (pattern != pattern_ || direction != direction_) {
            resetClock();
            lastStep_ = 0;
            manualPending_ = manualPending_ || manualActive_;
            manualActive_ = false;
            pattern_ = pattern; direction_ = direction;
        }
        if (pattern != offsetPattern_ || direction != offsetDirection_) {
            havePosition_ = false; // A change of axes is not a slider drag.
            offsetPattern_ = pattern;
            offsetDirection_ = direction;
        }
        size_t bands = pattern == RefreshPattern::Columns ? columns_ : rows_;
        if (pattern == RefreshPattern::Radial) {
            if (rings_.empty()) buildRings();
            bands = rings_.size();
        }
        // The wrap windows are independent of image size and slice axis.
        const auto position = [bands](double value) { return size_t(value * bands); };
        const size_t target = position(offset);
        const bool moved = target % bands != offsetBands_;
        bool wrapped = false;
        scrubbing_ = false;
        if (manualPending_) lastStep_ = 0; // A fresh tap starts at the origin.
        if (havePosition_ && bands > 1) {
            double from = lastOffset_;
            // Callers without FFGL history supply one sample per segment.
            // The host path already classified each write before coalescing.
            const bool inferWrap = !turns || !turns->hostTracked;
            const auto sweepTo = [&](double to) {
                if (inferWrap && sliceOffsetWrap(from, to)) {
                    from = to;
                    wrapped = true;
                    return;
                }
                size_t cursor = position(from);
                const size_t next = position(to);
                from = to;
                if (cursor == next) return;
                if (!scrubbing_) {
                    std::fill_n(scrubbed_.begin(), bands, uint8_t{0});
                    scrubbing_ = true;
                }
                while (cursor != next) {
                    if (cursor < next) ++cursor; else --cursor;
                    offsetBands_ = cursor % bands;
                    emitBand(lastStep_, bands);
                }
            };
            if (turns && serial > lastTurn_) {
                const auto count = std::min<uint64_t>(serial - lastTurn_, turns->positions.size());
                // If the ring overflowed, the missing path may include a wrap.
                // Resume at the earliest known event without guessing that path.
                if (serial - lastTurn_ > count)
                    from = turns->positions[(serial - count) % turns->positions.size()];
                for (auto i = serial - count; i < serial; ++i) {
                    const auto slot = i % turns->positions.size();
                    sweepTo(turns->positions[slot]);
                    if (turns->resumeAt[slot] != turns->positions[slot]) {
                        from = turns->resumeAt[slot];
                        wrapped = true;
                    }
                }
            }
            sweepTo(offset);
        }
        lastTurn_ = serial;
        lastOffset_ = offset;
        havePosition_ = true;
        offsetBands_ = target % bands;
        // Merge the scrub at the previous clock position with ordinary timed
        // motion. Neither an offset move nor a reversal advances the clock.
        scheduleSlice(sliceSeconds, delay, dt, bands, held);
        // The two ends of a wrap can now occupy different physical bands.
        if (moved && !marked_ && !wrapped) emitBand(lastStep_, bands);
        if (randomRate > 0) {
            const size_t n = mask_.size();
            randomBudget_ += static_cast<double>(randomRate) * dt * n;
            const size_t count = std::min(n, static_cast<size_t>(randomBudget_));
            randomBudget_ -= count;
            plan_.randomStart = randomCursor_; plan_.randomCount = count;
            if (planOnly_) marked_ += count;
            else for (size_t i = 0; i < count; ++i) mark(randomOrder_[(randomCursor_ + i) % n]);
            randomCursor_ = (randomCursor_ + count) % n;
        }
        return marked_;
    }

private:
    void buildRings() {
        // Clip the last macroblock's footprint to the image. Codec padding must
        // not displace the origin or distort the radius on a widescreen frame.
        for (size_t y = 0; y < rows_; ++y) {
            const double dy = (16.0*y + std::min(16*(y+1), height_) - height_) / 32.0;
            for (size_t x = 0; x < columns_; ++x) {
                const double dx = (16.0*x + std::min(16*(x+1), width_) - width_) / 32.0;
                const size_t ring = static_cast<size_t>(std::hypot(dx, dy));
                if (rings_.size() <= ring) rings_.resize(ring + 1);
                rings_[ring].push_back(y * columns_ + x);
            }
        }
    }
    void mark(size_t index) {
        if (!mask_[index]) { mask_[index] = 1; ++marked_; }
    }
    void emitBand(size_t step, size_t bands) {
        lastStep_ = step;
        const size_t band = sliceBand(step, bands, direction_, offsetBands_);
        if (scrubbing_) {
            if (scrubbed_[band]) return;
            scrubbed_[band] = 1;
        }
        plan_.bands.push_back(static_cast<int>(band));
        if (planOnly_) { ++marked_; return; }
        if (pattern_ == RefreshPattern::Radial) {
            for (size_t index : rings_[band]) mark(index);
        } else if (pattern_ == RefreshPattern::Columns) {
            for (size_t y = 0; y < rows_; ++y) mark(y * columns_ + band);
        } else {
            for (size_t x = 0; x < columns_; ++x) mark(band * columns_ + x);
        }
    }
    void resetClock() {
        phase_ = 0;
        waitElapsed_ = -1;
        endpointWait_ = false;
    }
    bool finishWait(double delay, double& dt) {
        if (waitElapsed_ < 0) return true;
        const double remaining = std::max(0.0, delay - waitElapsed_);
        if (dt + 1e-12 < remaining) {
            waitElapsed_ += dt;
            return false;
        }
        dt = std::max(0.0, dt - remaining);
        waitElapsed_ = -1;
        return true;
    }

    void scheduleSlice(double duration, double delay, double dt, size_t bands, bool held) {
        const bool manual = trigger_ == SliceTriggerMode::Manual;
        if (!manual && duration <= 0) return;
        const bool freshPress = manual && manualPending_;
        if (freshPress) {
            resetClock(); // A deliberate tap always overrides the repeat wait.
            manualActive_ = false;
            manualPending_ = false;
        }
        if (manual && !manualActive_ && !held && !freshPress) {
            resetClock();
            return;
        }
        const bool wasWaiting = waitElapsed_ >= 0;
        const bool wasEndpointWait = endpointWait_;
        if (!finishWait(delay, dt)) return;
        endpointWait_ = false;
        const bool roundTrip = slicePingPong(direction_) && bands > 1;
        const bool delayedTurns = direction_ == PatternDirection::PingPongDelay && roundTrip && delay > 0;
        const bool terminalOrigin = !manual && roundTrip && delay > 0;
        if (wasWaiting && terminalOrigin && !wasEndpointWait) {
            emitBand(0, bands);
            phase_ = 1; // The origin at the end of the wait also starts this round trip.
        }
        if (manual && duration <= 0) {
            plan_.all = true;
            if (!planOnly_) std::fill(mask_.begin(), mask_.end(), 1);
            marked_ = mask_.size();
            lastStep_ = 0;
            phase_ = 0;
            manualActive_ = false;
            waitElapsed_ = held && delay > 0 ? (wasWaiting ? std::fmod(dt, delay) : 0.0) : -1;
            return;
        }
        if (manual && !manualActive_) {
            manualActive_ = true;
            // A delayed turn already emitted its endpoint before the pause.
            // Resuming the held cycle must continue from it, not refresh it twice.
            if (!wasEndpointWait) emitBand(0, bands);
            if (!wasWaiting) return; // The first visible band starts at the press.
        }
        const size_t period = slicePeriod(bands, direction_);
        // Continuous Auto shares its origin between successive round trips. A
        // delayed Auto pass emits its return to the origin before going quiet.
        const size_t end = period + (terminalOrigin ? 1 : 0);
        // An edit from a delayed to a continuous Auto round trip can remove the
        // final origin interval while it is in flight.
        if (phase_ >= end) phase_ = 0;
        double motionTime = duration; // At most one directional pass per processed frame.
        while (dt > 0 && motionTime > 0) {
            const double interval = duration / bands;
            // Auto emits step i at the end of its interval; Manual emits the
            // origin immediately, then step i+1. Stop the same motion clock at
            // the far endpoint, insert the pause, and resume its unchanged speed.
            const size_t turn = manual ? bands - 1 : bands;
            const size_t boundary = delayedTurns && phase_ < turn ? turn : end;
            const double used = std::min({dt, motionTime, (boundary - phase_) * interval});
            const size_t before = static_cast<size_t>(phase_);
            const double next = phase_ + used / interval;
            // Snap only sub-nanoband rounding errors at a band boundary.
            const double nearest = std::round(next);
            phase_ = std::min(double(boundary), std::abs(next - nearest) < 1e-9 ? nearest : next);
            const size_t after = static_cast<size_t>(phase_);
            for (size_t i = before; i < after; ++i) {
                const size_t step = manual ? i + 1 : i;
                if (step < period) emitBand(step, bands);
                else if (roundTrip) emitBand(0, bands);
            }
            if (after < boundary) break;
            dt = std::max(0.0, dt - used);
            motionTime = std::max(0.0, motionTime - used);
            if (boundary < end) {
                waitElapsed_ = 0;
                endpointWait_ = true;
                // A released tap remains active through its far-end pause,
                // completing the backward leg before it becomes idle.
                if (!finishWait(delay, dt)) break;
                endpointWait_ = false;
                continue;
            }
            phase_ = 0;
            if (manual && !held) { manualActive_ = false; break; }
            waitElapsed_ = 0;
            if (delayedTurns) {
                endpointWait_ = true;
                if (terminalOrigin) phase_ = 1;
            }
            if (!finishWait(delay, dt)) { manualActive_ = false; break; }
            endpointWait_ = false;
            if (!delayedTurns && (manual || terminalOrigin)) emitBand(0, bands);
            if (terminalOrigin) phase_ = 1;
        }
    }

    size_t width_ = 0, height_ = 0, columns_ = 0, rows_ = 0;
    size_t marked_ = 0, offsetBands_ = 0, lastStep_ = 0, randomCursor_ = 0;
    double randomBudget_ = 0, phase_ = 0, waitElapsed_ = -1;
    RefreshPattern pattern_ = RefreshPattern::Rows;
    PatternDirection direction_ = PatternDirection::Forward;
    SliceTriggerMode trigger_ = SliceTriggerMode::Auto;
    bool manualActive_ = false, manualPending_ = false;
    bool endpointWait_ = false;
    bool planOnly_ = false, havePosition_ = false, scrubbing_ = false;
    RefreshPattern offsetPattern_ = RefreshPattern::Rows;
    PatternDirection offsetDirection_ = PatternDirection::Forward;
    double lastOffset_ = 0;
    uint64_t lastTurn_ = 0;
    std::vector<uint8_t> scrubbed_;
    Plan plan_;
    std::vector<uint8_t> mask_;
    std::vector<size_t> randomOrder_;
    std::vector<std::vector<size_t>> rings_;
};
}
