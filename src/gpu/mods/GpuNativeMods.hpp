#pragma once
#include "GpuModRuntime.hpp"
namespace iso {
// IDs admitted by the exact production-runtime differential gate. No GL work.
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
void checkNativeModProgram(int scriptId, unsigned bay);
#endif
bool gpuNativeModSupported(int scriptId) noexcept;
std::unique_ptr<GpuModProvider> createGpuNativeModProvider();
}
