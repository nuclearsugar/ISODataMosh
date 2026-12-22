#pragma once
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
#include "../mods/GpuModCompiler.hpp"
#include <memory>

namespace iso::windows {
// Capture on the FFGL host; consume from either that host or its codec worker.
// The compiler child always shares directly with the captured host, so compute
// and compiler children are siblings. Destruction joins only at final teardown.
class WindowsModCompiler final : public GpuModCompiler {
public:
    struct Options {
        bool refuseContext = false;
        bool holdCompletion = false;
        int failKey = 0;
    };
    WindowsModCompiler();
    explicit WindowsModCompiler(const Options&);
    ~WindowsModCompiler() override;
    void setDemand(const std::vector<GpuModProgramRequest>&) override;
    void poll() override;
    GpuModProgramView lookup(int key) const override;
    void suspend() noexcept override;
    std::vector<std::string> takeDiagnostics() override;
    // FFGL host thread only. Never waits for worker initialization.
    bool serviceHostCreation() noexcept;
    bool matchesCurrentHost() const noexcept;
    void setHoldCompletionForTest(bool) noexcept;
    void setFailureKeyForTest(int) noexcept;
    std::uint64_t buildCountForTest() const noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
std::shared_ptr<WindowsModCompiler> makeWindowsModCompiler();
} // namespace iso::windows
#endif
