#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>

// No SDK or graphics dependencies. All labels point into immutable, compiled
// storage. Only a route, never a pointer into the mutable Mod menu, is queued.
namespace iso::help {
inline constexpr char initialPrompt[] = "Move a slider for help";

template<class Clock = std::chrono::steady_clock>
class HelpState {
public:
    using Session = std::uint64_t;
    using Time = typename Clock::time_point;
    static constexpr std::chrono::milliseconds interval{250};

    // The readouts are always visible. Ignore preset restoration until the
    // first valid frame, and reject setters that span a GL reinitialization.
    Session session() const noexcept {
        const auto token = gate_.load(std::memory_order_acquire);
        return (token & Armed) ? token : 0;
    }

    void reset() {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto old = gate_.load(std::memory_order_relaxed);
        gate_.store((old & ~Armed) + 2, std::memory_order_release);
        pending_ = 0;
        deadline_ = lastPoll_ = Time{};
        polled_ = false;
        if (published_) {
            published_ = 0;
            labels_[0] = labels_[1] = initialPrompt;
            elements_ = Both;
        }
    }
    void arm() {
        std::lock_guard<std::mutex> lock(mutex_);
        gate_.fetch_or(Armed, std::memory_order_release);
    }

    // The caller has already committed the value. Lookup runs only in the
    // session in which the edit began, under the Mod lock for shared slots.
    template<class Lookup>
    void offer(Session token, Lookup lookup) {
        if (!token) return;
        std::lock_guard<std::mutex> lock(mutex_);
        if (token != gate_.load(std::memory_order_relaxed)) return;
        const unsigned route = lookup();
        if (route) pending_ = route == published_ ? 0 : route;
    }

    unsigned count() const {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto mask = due() ? Both : elements_;
        return (mask & 1u) + ((mask >> 1) & 1u);
    }

    template<class Resolve, class Emit>
    unsigned consume(unsigned capacity, Resolve resolve, Emit emit) {
        if (!capacity) return 0;
        std::lock_guard<std::mutex> lock(mutex_);
        const auto now = Clock::now();
        lastPoll_ = now;
        polled_ = true;
        if (pending_ && !partial() && (!published_ || now >= deadline_))
            publish(now, resolve);
        unsigned sent = 0;
        for (unsigned row = 0; row < 2 && sent < capacity; ++row) {
            const unsigned bit = 1u << row;
            if (!(elements_ & bit)) continue;
            emit(row);
            elements_ &= ~bit;
            ++sent;
        }
        return sent;
    }

    template<class Resolve>
    const char* label(unsigned row, Resolve resolve) {
        std::lock_guard<std::mutex> lock(mutex_);
        // Some hosts query element names directly without ever draining
        // events. Fall back on a read, never via a worker or a render timer.
        if (pending_ && !partial()) {
            const auto now = Clock::now();
            if (!polled_ || now - lastPoll_ >= interval * 2) publish(now, resolve);
        }
        return labels_[row];
    }

    // Only used by the separate FFGL test host. No override of the production
    // clock, no run-time switches, and no test counters on engine paths.
    void expireForTest() { std::lock_guard<std::mutex> lock(mutex_); deadline_ = Time{}; }
    unsigned pendingForTest() const { std::lock_guard<std::mutex> lock(mutex_); return pending_; }

private:
    static constexpr Session Armed = 1;
    static constexpr unsigned Both = 3;
    bool partial() const noexcept { return elements_ && elements_ != Both; }
    bool due() const {
        return pending_ && !partial() && (!published_ || Clock::now() >= deadline_);
    }
    template<class Resolve>
    void publish(Time now, Resolve resolve) {
        const auto pair = resolve(pending_);
        labels_[0] = pair.attribute;
        labels_[1] = pair.description && *pair.description ? pair.description : "Help unavailable";
        published_ = pending_;
        pending_ = 0;
        elements_ = Both;
        deadline_ = now + interval;
    }

    std::atomic<Session> gate_{0};
    mutable std::mutex mutex_;
    unsigned pending_ = 0, published_ = 0, elements_ = 0;
    const char* labels_[2]{initialPrompt, initialPrompt};
    Time deadline_{}, lastPoll_{};
    bool polled_ = false;
};
} // namespace iso::help
