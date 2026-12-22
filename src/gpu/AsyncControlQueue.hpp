#pragma once

#include "DatamoshTypes.hpp"
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>

namespace iso {
// A texture queue may skip ordinary captures; user actions may not be coalesced.
// This bounded metadata FIFO is independent of the three GPU texture leases.
// Setters retain both edges. The render thread removes an action only after a
// frame bearing that exact snapshot has acquired a transport lease.
struct AsyncControlSnapshot {
    Parameters parameters;
    std::uint64_t trigger = 0, reset = 0, sequence = 0;
    bool urgent = true;
};

inline bool sameAsyncActions(const AsyncControlSnapshot& a,
                             const AsyncControlSnapshot& b) noexcept {
    const auto& x = a.parameters;
    const auto& y = b.parameters;
    if (a.trigger != b.trigger || a.reset != b.reset || x.behavior != y.behavior ||
        x.freezeAllState != y.freezeAllState || x.freezeMotion != y.freezeMotion ||
        x.sliceTriggerState != y.sliceTriggerState ||
        x.mosh.captureOnlyState != y.mosh.captureOnlyState ||
        x.mosh.captureLoopState != y.mosh.captureLoopState ||
        x.mosh.playbackLoopState != y.mosh.playbackLoopState ||
        x.bayOrder != y.bayOrder || x.signalOrder != y.signalOrder)
        return false;
    for (unsigned bay = 0; bay < ModBayCount; ++bay) {
        const auto& p = x.mod(bay);
        const auto& q = y.mod(bay);
        if (p.experiment != q.experiment || p.script.seed != q.script.seed ||
            p.script.resetSerial != q.script.resetSerial ||
            p.script.triggerPress != q.script.triggerPress ||
            p.script.triggerHeld != q.script.triggerHeld ||
            p.script.disableSerial != q.script.disableSerial ||
            p.script.deactivated != q.script.deactivated)
            return false;
    }
    return true;
}

class AsyncControlQueue final {
public:
    static constexpr std::size_t Capacity = 256;
    // The first snapshot establishes a baseline without inventing a user event.
    void baseline(const AsyncControlSnapshot& snapshot) {
        std::lock_guard<std::mutex> lock(mutex_);
        pending_.clear(); last_ = snapshot; overflow_ = false;
    }
    bool observe(AsyncControlSnapshot snapshot) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (last_ && sameAsyncActions(*last_, snapshot)) return !overflow_;
        if (pending_.size() == Capacity) { overflow_ = true; return false; }
        snapshot.sequence = ++serial_;
        try { pending_.push_back(snapshot); }
        catch (...) { overflow_ = true; return false; }
        last_ = std::move(snapshot);
        return true;
    }
    std::optional<AsyncControlSnapshot> front() const {
        std::lock_guard<std::mutex> lock(mutex_);
        if (pending_.empty()) return std::nullopt;
        return pending_.front();
    }
    // Sequence guard makes a setter racing a capture unable to pop another edge.
    bool accepted(std::uint64_t sequence) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (pending_.empty() || pending_.front().sequence != sequence) return false;
        pending_.pop_front();
        return true;
    }
    bool pending() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return !pending_.empty();
    }
    bool urgentPending() const {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& event : pending_) if (event.urgent) return true;
        return false;
    }
    bool overflowed() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return overflow_;
    }
    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        pending_.clear(); last_.reset(); overflow_ = false;
    }
private:
    mutable std::mutex mutex_;
    std::deque<AsyncControlSnapshot> pending_;
    std::optional<AsyncControlSnapshot> last_;
    std::uint64_t serial_ = 0;
    bool overflow_ = false;
};
} // namespace iso
