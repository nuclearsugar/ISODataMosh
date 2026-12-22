#pragma once
#include "../GpuModRuntime.hpp"

namespace iso {
bool gpuLegacyModSupported(int scriptId) noexcept;
// Provider state and all frame/history arithmetic remain GPU resident.
// Single-invocation reference kernels retain exact ordered RNG/recurrences.
// Supports reports only IDs admitted by the checked-in differential gate.
// Explicit private profile supports testing the Windows LLP64 lround edge on
// a Linux oracle. Production uses its target's native long width automatically.
std::unique_ptr<GpuModProvider> createGpuLegacyModProvider(bool nativeLong32=sizeof(long)==4);
}
