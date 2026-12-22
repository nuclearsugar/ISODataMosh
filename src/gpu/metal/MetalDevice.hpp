#pragma once
#include <cstdint>
#include "../../../include/ISOGpuDiagnostics.h"
#include <memory>
#include <string>
#ifdef ISO_GPU_OPTIMIZATION_DIAGNOSTICS
#include <vector>
#endif

namespace iso { class GpuModCompiler; }

namespace iso::metal {
// Owns one compute device and its GPU-only CGL/IOSurface bridge. The FFGL host
// remains OpenGL; only the internal codec scheduling API is mapped to Metal.
// Call on the thread where this instance's original CGL context is current.
class Device final {
public:
    struct Impl;
    Device();
    ~Device();
    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;
    static bool contextSupported() noexcept;
    std::uint32_t beginFrame(std::uint32_t glTexture, int width, int height);
#if defined(__APPLE__)
    // Async uses the same codec and command queue. Only the owner touches GL.
    void stageInput(std::uint32_t input,int width,int height);
    bool inputReady();
    bool outputReady();
    bool inFlight() const noexcept;
    bool receive(bool publish,std::uint32_t& output);
    void cancelInput() noexcept;
#endif
    // Adapter-owned virtual texture, borrowed only between beginFrame and
    // finishFrame. Never delete/reallocate it or persist it across frames.
    std::uint32_t outputTarget() const noexcept;
    std::uint32_t finishFrame(std::uint32_t metalTexture, bool present);
    struct SubmissionStats {
        std::uint64_t computeDispatches=0,computeEncoders=0,blitEncoders=0;
        std::uint64_t commandBuffers=0,outputCopies=0;
    };
    SubmissionStats submissionStats() const noexcept;
    struct RefreshSelection {
        bool requestedParallel=false,selectedParallel=false,resolved=false;
        std::uint64_t staticThreadgroupBytes=0;
        std::string reason;
    };
    // Process-local override is sampled once per Device. No host parameter,
    // preset value or per-frame compile is introduced by variant selection.
    RefreshSelection refreshSelection() const;
#ifdef ISO_GPU_OPTIMIZATION_DIAGNOSTICS
    // Dedicated untimed test builds only. The production adapter retains its
    // four-byte readback ceiling and has no full-buffer diagnostic entrypoint.
    void snapshotBuffer(std::uint32_t name,std::vector<std::uint8_t>& bytes);
#endif
#if defined(__APPLE__)
    void deliveryInfo(ISOMetalDelivery&) const noexcept;
    void traceFrame(std::uint64_t frame);
    bool parityReplay() const noexcept;
    void traceCounters(std::uint32_t name,std::uint64_t offset,bool mpeg4);
#endif
    void drain();
    std::uint64_t allocatedBytes() const noexcept;
    // Read-only qualification telemetry; no host control or startup work.
    std::uint64_t modCompilationCount() const noexcept;
    std::string name() const;
    // Compiles every shipped kernel on the selected native Metal driver.
    // Used by the standalone qualification tool, never on the render path.
    bool validateAllShaders(std::string& error);
private:
    std::unique_ptr<Impl> impl_;
    friend class Scope;
    friend std::shared_ptr<GpuModCompiler> createMetalModCompiler(Device&);
};

// A TLS scope prevents different plugin instances (and nested calls) from
// sharing bindings, uniforms, memory or command queues. It changes no GL state.
class Scope final {
public:
    explicit Scope(Device& device) noexcept;
    ~Scope();
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
private:
    Device::Impl* previous_;
};
// Created on the frame owner, but starts its isolated worker only on demand.
// The caller retains the compiler until final plugin teardown. Device teardown
// invalidates owner adoption without waiting for an in-flight driver call.
std::shared_ptr<GpuModCompiler> createMetalModCompiler(Device& device);
void* resolve(const char* name, void* unused = nullptr) noexcept;
#ifdef ISO_GPU_OPTIMIZATION_DIAGNOSTICS
using DispatchObserver=void(*)(const char* shader,int phase,std::uint32_t gx,std::uint32_t gy,
                              std::uint32_t gz,double gpuMilliseconds,void* user);
// Observer-free normal runs keep the existing single encoder/command buffer.
// A non-null observer explicitly requests intrusive per-dispatch stage replay.
void setDispatchObserver(DispatchObserver observer,void* user) noexcept;
#endif
} // namespace iso::metal
