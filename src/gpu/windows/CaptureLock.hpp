#pragma once
#include <chrono>
#include <thread>

namespace iso::windows {
// The caller tries once before entering this path. Never block on the mutex,
// wait on a fence or sleep for a timer tick. The OS can preempt a caller,
// so the time budget limits *new attempts*, not an absolute wall-time bound.
template<class Clock = std::chrono::steady_clock, class Lock>
bool retryCaptureLock(Lock& lock) {
    const auto until = Clock::now() + std::chrono::microseconds(75);
    unsigned attempts = 0;
    do {
        ++attempts;
        if (lock.try_lock()) return true;
        if ((attempts & 15) == 0) std::this_thread::yield();
    } while (attempts < 2048 && Clock::now() < until);
    return false;
}
} // namespace iso::windows
