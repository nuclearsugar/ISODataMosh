#pragma once
#include <memory>
#include <string>

namespace iso::windows {
// A single private drawable belongs to its worker. The thread with the
// matching FFGL context creates the unbound child using that drawable.
// Only the worker binds, uses and destroys it. Host callbacks never wait
// for activation. Cancel before joining, including partial startup.
class SharedComputeContext final {
public:
    SharedComputeContext();
    ~SharedComputeContext();
    SharedComputeContext(const SharedComputeContext&) = delete;
    SharedComputeContext& operator=(const SharedComputeContext&) = delete;
    bool captureHost(std::string& error);
    bool createChild(std::string& error);
    // On the FFGL thread, service at most one ready request. The return
    // value indicates a consumed request, not successful worker activation.
    bool serviceHostCreation() noexcept;
    bool creationPending() const noexcept;
    void cancelCreation() noexcept;
    bool matchesHost() const noexcept;
    bool childCurrent() const noexcept;
    // Worker-only recovery before teardown if another operation changed current.
    bool makeChildCurrent(std::string& error) noexcept;
    void destroyChild() noexcept;
    void clearHost() noexcept;
    int pixelFormat() const noexcept;
    static void* currentContext() noexcept;
    static void* resolveProcedure(const char* name) noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace iso::windows
