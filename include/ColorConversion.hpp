#pragma once

#include <cstddef>
#include <cstdint>

namespace iso {

// Exact fixed-point BT.709 limited-range conversion used by the codec. Width
// and height are positive and even (YUV420); every row must contain width
// samples (width / 2 for U/V). Arbitrary positive/negative row strides and
// unaligned buffers are supported. Buffers must not overlap.
//
// SSE2 is the x86-64 baseline; other targets use the same scalar arithmetic.
// There is no allocation, resampling, threading, or CPU-specific build flag.
void rgbaToYuv420(const uint8_t* rgba, std::ptrdiff_t rgbaStride,
                  uint8_t* const planes[3], const int strides[3],
                  int width, int height,
                  uint8_t* compactAlpha = nullptr,
                  std::ptrdiff_t alphaStride = 0) noexcept;

// Nearest-neighbor chroma matches the original decoder conversion exactly.
// Alpha is copied from the matching source frame when supplied; otherwise 255.
// The caller owns/reuses the tightly or loosely packed destination storage.
void yuv420ToRgba(const uint8_t* const planes[3], const int strides[3],
                  uint8_t* rgba, std::ptrdiff_t rgbaStride,
                  int width, int height,
                  const uint8_t* sourceAlphaRgba = nullptr,
                  std::ptrdiff_t sourceAlphaStride = 0) noexcept;

const char* colorConversionBackend() noexcept;

} // namespace iso
