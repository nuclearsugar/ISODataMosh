#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>

namespace iso {

class EngineFpsMeter {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr int Measuring = -3;
    static constexpr int Waiting = -2;
    static constexpr int Idle = -1;

    void reset() {
        std::lock_guard<std::mutex> guard(mutex_);
        reading_ = Waiting;
    }

    void accepted(bool active, Clock::time_point now) {
        std::lock_guard<std::mutex> guard(mutex_);
        if (!active) {
            reading_ = Idle;
            return;
        }
        lastDelivery_ = now;
        if (reading_ == Waiting || reading_ == Idle) {
            // One delivery establishes the start; each later delivery closes an interval.
            windowStart_ = now;
            intervals_ = 0;
            staleSeconds_ = 2.0; // Allow the first interval at the 1 fps manual limit.
            reading_ = Measuring;
            return;
        }
        ++intervals_;
        const double seconds = std::chrono::duration<double>(now - windowStart_).count();
        if (seconds >= 1.0) {
            // Round once so the displayed value and host change events agree.
            reading_ = static_cast<int>(std::lround(100.0 * intervals_ / seconds));
            // At a 1 fps limit the next delivery can land just over a second later.
            staleSeconds_ = std::clamp(2.0 * seconds / intervals_, 1.0, 2.0);
            windowStart_ = now;
            intervals_ = 0;
        }
    }

    int reading(Clock::time_point now) const {
        std::lock_guard<std::mutex> guard(mutex_);
        // A host may keep polling the UI after it stops rendering this effect.
        if ((reading_ >= 0 || reading_ == Measuring) && std::chrono::duration<double>(now - lastDelivery_).count() >= staleSeconds_)
            return 0;
        return reading_;
    }

private:
    mutable std::mutex mutex_;
    Clock::time_point windowStart_{}, lastDelivery_{};
    std::uint64_t intervals_ = 0;
    double staleSeconds_ = 1.0;
    int reading_ = Waiting; // Hundredths of a frame per second, or a negative status.
};

} // namespace iso
