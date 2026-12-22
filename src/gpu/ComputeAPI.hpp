#pragma once
// Keep the platform switch private to the compute translation units. The
// FFGL wrapper and its capture/composite passes always call the real host GL.
#if defined(ISO_METAL_CODECS)
#include "metal/MetalComputeAPI.hpp"
#include "metal/MetalComputeRemap.hpp"
#else
#include "FFGLSDK.h"
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
#include "windows/WindowsComputeRemap.hpp"
#endif
#endif
