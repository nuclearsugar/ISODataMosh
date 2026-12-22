#pragma once
#include "DatamoshTypes.hpp"
#include "GpuModCompiler.hpp"
#include <functional>

namespace iso {

// Scalar selection policy, independent of GL/Metal and codec. The frame owner
// alone calls resolve; an immutable result is used by every pass of that frame.
class GpuModCoordinator final {
public:
    using SourceFactory = std::function<GpuModProgramRequest(int,unsigned,int,std::uint64_t)>;
    // A false return MUST preserve the live bay. Success commits an already
    // prepared candidate; no fallible work may follow destruction of old state.
    using Activate = std::function<bool(unsigned,const ModSettings&,int,int,
                                       std::uint32_t,std::uint32_t,std::uint32_t,std::string&)>;
    explicit GpuModCoordinator(SourceFactory factory);
    void setCompiler(std::shared_ptr<GpuModCompiler> compiler);
    Parameters resolve(const Parameters& requested, int gridWidth, int gridHeight,
                       std::uint64_t resetToken, bool admissionEnabled,
                       const Activate& activate);
    const GpuModDelivery& status() const noexcept { return delivery_; }
    std::vector<std::string> takeDiagnostics();
    void suspend() noexcept;
private:
    struct Bay {
        ModSettings active;
        int wanted = 0;
        std::uint64_t serial = 0, epoch = 0, revision = 0;
        bool failed = false, traceReady = false, traceDemanded = false;
        std::string error;
    };
    SourceFactory factory_;
    std::shared_ptr<GpuModCompiler> compiler_;
    std::array<Bay,3> bays_{};
    GpuModDelivery delivery_{};
    std::vector<std::pair<int,std::uint64_t>> demandSignature_;
    std::vector<GpuModProgramRequest> demand_;
    std::vector<std::string> diagnostics_;
    std::uint64_t epoch_ = 0, resetToken_ = 0;
    bool haveReset_ = false;
    std::uint64_t traceSession_ = 0;
    void appendDiagnostic(std::string message);
    void trace(const char* stage,unsigned bay,int id,std::uint64_t serial,
               std::uint64_t revision=0,int key=0) noexcept;
};
} // namespace iso
