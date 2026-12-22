#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace iso {

// A compiler instance is a cache for one source revision and one graphics
// lifetime. IDs 1..3 are common programs; native keys are catalog IDs. No bay,
// seed, codec, grid or control value participates in executable identity.
constexpr int GpuModMixKey = 1;
constexpr int GpuModGateKey = 2;
constexpr int GpuModLegacyKey = 3;
constexpr unsigned GpuModSourceRevision = 1;
using GpuModIntentValidator = std::function<bool(unsigned,int,std::uint64_t)>;

struct GpuModProgramRequest {
    int key = 0;
    std::string source;
    std::string label;
    std::uint64_t retryToken = 0;
    unsigned bay = 0;
    int modId = 0;
    std::uint64_t requestSerial = 0;
    std::uint64_t traceSession = 0;
};

enum class GpuModProgramState { Missing, Queued, Building, Waiting, Ready, Failed };
struct GpuModProgramView {
    GpuModProgramState state = GpuModProgramState::Missing;
    std::uint32_t program = 0; // Borrowed; compiler/cache owns it for its lifetime.
    std::string error;
};

class GpuModCompiler {
public:
    virtual ~GpuModCompiler() = default;
    // Owner-only calls. poll never waits: GL fences use timeout=0. Demand is
    // at most three distinct selected programs plus gate/mix, replaced whole.
    virtual void setDemand(const std::vector<GpuModProgramRequest>&) = 0;
    virtual void poll() = 0;
    virtual GpuModProgramView lookup(int key) const = 0;
    // Nonblocking cancellation; successful programs remain cached. Final
    // destruction alone may join an unavoidable driver operation.
    virtual void suspend() noexcept = 0;
    virtual std::vector<std::string> takeDiagnostics() { return {}; }
};

// Exact production source and builder are also used by qualification tools.
// Only a dedicated compiler or an explicit synchronous test fixture calls build.
GpuModProgramRequest gpuModProgramRequest(int key, unsigned bay = 0,
                                        int modId = 0, std::uint64_t serial = 0);
std::uint32_t buildGpuModProgram(const GpuModProgramRequest& request);
int gpuModProgramKey(int modId) noexcept;

struct GpuModDelivery {
    std::array<int, 3> ids{};
    std::array<std::uint32_t, 3> seeds{};
    std::array<std::uint64_t, 3> appliedSerials{};
    std::array<std::uint64_t, 3> revisions{};
    std::array<int, 3> requestedIds{};
    std::array<std::uint64_t, 3> requestSerials{};
    std::uint8_t pendingMask = 0;
    std::uint8_t failedMask = 0;
    std::uint64_t traceSession = 0;
};

} // namespace iso
