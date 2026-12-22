#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace iso {
// Opt-in scalar diagnostics only. No shader work, host callbacks, graphics
// commands, locks or waiting are performed by these helpers.
inline bool gpuModTraceEnabled() noexcept {
    static const bool enabled=[] {
        const char* value=std::getenv("ISO_DATAMOSH_DIAGNOSTICS");
        return value&&*value&&*value!='0';
    }();
    return enabled;
}
inline std::uint64_t gpuModTraceTimestampUs() noexcept {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}
inline std::uint64_t gpuModNextTraceSession() noexcept {
    static std::atomic<std::uint64_t> next{1};
    return next.fetch_add(1,std::memory_order_relaxed);
}
// Callers gate this formatter and append to their existing bounded diagnostic
// mailbox. The monotonic epoch is common to compiler, frame and delivery owners.
inline std::string gpuModTraceLine(const char* stage,std::uint64_t session,unsigned bay,
                                   int id,std::uint64_t requestSerial,std::uint64_t revision=0,
                                   int key=0) {
    char line[320]{};
    std::snprintf(line,sizeof(line),
        "ModTrace stage=%s time_us=%llu session=%llu bay=B%u id=%d request=%llu revision=%llu key=%d",
        stage?stage:"unknown",static_cast<unsigned long long>(gpuModTraceTimestampUs()),
        static_cast<unsigned long long>(session),bay+1,id,
        static_cast<unsigned long long>(requestSerial),static_cast<unsigned long long>(revision),key);
    return line;
}
} // namespace iso
