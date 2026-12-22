#include "ColorConversion.hpp"

#include <algorithm>
#include <cstring>

#if !defined(ISO_COLOR_CONVERSION_FORCE_SCALAR) && \
    (defined(__SSE2__) || defined(_M_X64) || \
     (defined(_M_IX86_FP) && _M_IX86_FP >= 2))
#define ISO_COLOR_SSE2 1
#include <emmintrin.h>
#else
#define ISO_COLOR_SSE2 0
#endif

namespace iso {
namespace {

uint8_t byteClamp(int value) noexcept {
    return static_cast<uint8_t>(std::clamp(value, 0, 255));
}

void scalarInputPair(const uint8_t* row0, const uint8_t* row1,
                     uint8_t* y0, uint8_t* y1, uint8_t* u, uint8_t* v,
                     int x) noexcept {
    int r = 0, g = 0, b = 0;
    for (int dy = 0; dy != 2; ++dy) {
        const uint8_t* row = dy ? row1 : row0;
        uint8_t* luma = dy ? y1 : y0;
        for (int dx = 0; dx != 2; ++dx) {
            const uint8_t* p = row + (x + dx) * 4;
            luma[x + dx] = byteClamp(16 + ((11966*p[0] + 40254*p[1] +
                                          4064*p[2] + 32768) >> 16));
            r += p[0]; g += p[1]; b += p[2];
        }
    }
    u[x/2] = byteClamp(128 + ((-6596*r - 22189*g + 28784*b + 131072) >> 18));
    v[x/2] = byteClamp(128 + ((28784*r - 26145*g - 2639*b + 131072) >> 18));
}

#if ISO_COLOR_SSE2

__m128i coefficients(int16_t a, int16_t b) noexcept {
    return _mm_setr_epi16(a, b, a, b, a, b, a, b);
}

// The green luma coefficient does not fit a signed 16-bit lane. Splitting
// 40254*g into -25282*g + (g<<16) permits exact PMADDWD arithmetic, with no
// coefficient approximation and no instruction beyond the x86-64 baseline.
__m128i lumaFour(__m128i rb, __m128i ga) noexcept {
    const __m128i yrb = coefficients(11966, 4064);
    const __m128i yga = coefficients(-25282, 0);
    __m128i y = _mm_add_epi32(_mm_madd_epi16(rb, yrb), _mm_madd_epi16(ga, yga));
    y = _mm_srai_epi32(_mm_add_epi32(y, _mm_set1_epi32(32768)), 16);
    y = _mm_add_epi32(y, _mm_and_si128(ga, _mm_set1_epi32(255)));
    return _mm_add_epi32(y, _mm_set1_epi32(16));
}

void storeFourBytes(uint8_t* destination, __m128i value) noexcept {
    value = _mm_packs_epi32(value, _mm_setzero_si128());
    value = _mm_packus_epi16(value, _mm_setzero_si128());
    const uint32_t bytes = static_cast<uint32_t>(_mm_cvtsi128_si32(value));
    std::memcpy(destination, &bytes, sizeof(bytes));
}

void storeTwoChroma(uint8_t* destination, __m128i value) noexcept {
    // Neighbor addition produces the two non-overlapping 2x2 sums in lanes
    // zero and two. Ignore the intermediate overlapping sum in lane one.
    value = _mm_shuffle_epi32(value, _MM_SHUFFLE(2, 0, 2, 0));
    value = _mm_packs_epi32(value, _mm_setzero_si128());
    value = _mm_packus_epi16(value, _mm_setzero_si128());
    const uint16_t bytes = static_cast<uint16_t>(_mm_cvtsi128_si32(value));
    std::memcpy(destination, &bytes, sizeof(bytes));
}

__m128i packedBytes(__m128i lo, __m128i hi) noexcept {
    const __m128i words = _mm_packs_epi32(lo, hi);
    return _mm_packus_epi16(words, words);
}

#endif

template<bool CopyAlpha>
void outputRows(const uint8_t* const planes[3], const int strides[3],
                uint8_t* rgba, std::ptrdiff_t rgbaStride, int width, int height,
                const uint8_t* sourceAlphaRgba,
                std::ptrdiff_t sourceAlphaStride) noexcept {
    for (int y = 0; y < height; ++y) {
        const uint8_t* py = planes[0] + static_cast<std::ptrdiff_t>(y)*strides[0];
        const uint8_t* pu = planes[1] + static_cast<std::ptrdiff_t>(y/2)*strides[1];
        const uint8_t* pv = planes[2] + static_cast<std::ptrdiff_t>(y/2)*strides[2];
        uint8_t* dst = rgba + static_cast<std::ptrdiff_t>(y)*rgbaStride;
        const uint8_t* alpha = nullptr;
        if constexpr (CopyAlpha)
            alpha = sourceAlphaRgba + static_cast<std::ptrdiff_t>(y)*sourceAlphaStride;
        int x = 0;
#if ISO_COLOR_SSE2
        const __m128i zero = _mm_setzero_si128();
        const __m128i cy = coefficients(19077, 0);
        const __m128i cr = coefficients(29372, 0);
        const __m128i cg = coefficients(-3494, -8731);
        const __m128i cb = coefficients(17305, 17305);
        const __m128i rounding = _mm_set1_epi32(8192);
        const __m128i alphaMask = _mm_set1_epi32(static_cast<int>(0xff000000u));
        const __m128i a = CopyAlpha ? zero : _mm_set1_epi8(static_cast<char>(255));
        for (; x + 8 <= width; x += 8) {
            const __m128i ybytes = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(py + x));
            __m128i l = _mm_sub_epi16(_mm_unpacklo_epi8(ybytes, zero), _mm_set1_epi16(16));
            uint32_t ubytes, vbytes;
            std::memcpy(&ubytes, pu + x/2, sizeof(ubytes));
            std::memcpy(&vbytes, pv + x/2, sizeof(vbytes));
            __m128i u = _mm_unpacklo_epi8(_mm_cvtsi32_si128(static_cast<int>(ubytes)), zero);
            __m128i v = _mm_unpacklo_epi8(_mm_cvtsi32_si128(static_cast<int>(vbytes)), zero);
            u = _mm_sub_epi16(_mm_unpacklo_epi16(u, u), _mm_set1_epi16(128));
            v = _mm_sub_epi16(_mm_unpacklo_epi16(v, v), _mm_set1_epi16(128));
            const __m128i llo = _mm_add_epi32(_mm_madd_epi16(_mm_unpacklo_epi16(l, zero), cy), rounding);
            const __m128i lhi = _mm_add_epi32(_mm_madd_epi16(_mm_unpackhi_epi16(l, zero), cy), rounding);
            const __m128i rlo = _mm_srai_epi32(_mm_add_epi32(llo, _mm_madd_epi16(_mm_unpacklo_epi16(v, zero), cr)), 14);
            const __m128i rhi = _mm_srai_epi32(_mm_add_epi32(lhi, _mm_madd_epi16(_mm_unpackhi_epi16(v, zero), cr)), 14);
            const __m128i glo = _mm_srai_epi32(_mm_add_epi32(llo, _mm_madd_epi16(_mm_unpacklo_epi16(u, v), cg)), 14);
            const __m128i ghi = _mm_srai_epi32(_mm_add_epi32(lhi, _mm_madd_epi16(_mm_unpackhi_epi16(u, v), cg)), 14);
            // 34610*u = 17305*u + 17305*u: both coefficients fit signed words.
            const __m128i blo = _mm_srai_epi32(_mm_add_epi32(llo, _mm_madd_epi16(_mm_unpacklo_epi16(u, u), cb)), 14);
            const __m128i bhi = _mm_srai_epi32(_mm_add_epi32(lhi, _mm_madd_epi16(_mm_unpackhi_epi16(u, u), cb)), 14);
            const __m128i rg = _mm_unpacklo_epi8(packedBytes(rlo, rhi), packedBytes(glo, ghi));
            const __m128i ba = _mm_unpacklo_epi8(packedBytes(blo, bhi), a);
            __m128i pixels0 = _mm_unpacklo_epi16(rg, ba);
            __m128i pixels1 = _mm_unpackhi_epi16(rg, ba);
            if constexpr (CopyAlpha) {
                pixels0 = _mm_or_si128(pixels0, _mm_and_si128(_mm_loadu_si128(
                    reinterpret_cast<const __m128i*>(alpha + x*4)), alphaMask));
                pixels1 = _mm_or_si128(pixels1, _mm_and_si128(_mm_loadu_si128(
                    reinterpret_cast<const __m128i*>(alpha + x*4 + 16)), alphaMask));
            }
            _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + x*4), pixels0);
            _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + x*4 + 16), pixels1);
        }
#endif
        for (; x < width; ++x) {
            const int luma = 19077*(int(py[x])-16);
            const int u = int(pu[x/2])-128, v = int(pv[x/2])-128;
            dst[x*4] = byteClamp((luma + 29372*v + 8192) >> 14);
            dst[x*4+1] = byteClamp((luma - 3494*u - 8731*v + 8192) >> 14);
            dst[x*4+2] = byteClamp((luma + 34610*u + 8192) >> 14);
            dst[x*4+3] = CopyAlpha ? alpha[x*4+3] : 255;
        }
    }
}

} // namespace

template<bool CopyAlpha>
void inputRows(const uint8_t* rgba, std::ptrdiff_t rgbaStride,
                  uint8_t* const planes[3], const int strides[3],
                  int width, int height, uint8_t* alpha,
                  std::ptrdiff_t alphaStride) noexcept {
    for (int y = 0; y < height; y += 2) {
        const uint8_t* row0 = rgba + static_cast<std::ptrdiff_t>(y)*rgbaStride;
        const uint8_t* row1 = row0 + rgbaStride;
        uint8_t* y0 = planes[0] + static_cast<std::ptrdiff_t>(y)*strides[0];
        uint8_t* y1 = y0 + strides[0];
        uint8_t* u = planes[1] + static_cast<std::ptrdiff_t>(y/2)*strides[1];
        uint8_t* v = planes[2] + static_cast<std::ptrdiff_t>(y/2)*strides[2];
        uint8_t* a0=nullptr; uint8_t* a1=nullptr;
        if constexpr (CopyAlpha) {
            a0=alpha+static_cast<std::ptrdiff_t>(y)*alphaStride;
            a1=a0+alphaStride;
        }
        int x = 0;
#if ISO_COLOR_SSE2
        const __m128i channelMask = _mm_set1_epi32(0x00ff00ff);
        const __m128i urb = coefficients(-6596, 28784);
        const __m128i uga = coefficients(-22189, 0);
        const __m128i vrb = coefficients(28784, -2639);
        const __m128i vga = coefficients(-26145, 0);
        for (; x + 4 <= width; x += 4) {
            const __m128i p0 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(row0 + x*4));
            const __m128i p1 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(row1 + x*4));
            if constexpr (CopyAlpha) {
                storeFourBytes(a0+x,_mm_srli_epi32(p0,24));
                storeFourBytes(a1+x,_mm_srli_epi32(p1,24));
            }
            const __m128i rb0 = _mm_and_si128(p0, channelMask);
            const __m128i rb1 = _mm_and_si128(p1, channelMask);
            const __m128i ga0 = _mm_and_si128(_mm_srli_epi32(p0, 8), channelMask);
            const __m128i ga1 = _mm_and_si128(_mm_srli_epi32(p1, 8), channelMask);
            storeFourBytes(y0 + x, lumaFour(rb0, ga0));
            storeFourBytes(y1 + x, lumaFour(rb1, ga1));
            __m128i rb = _mm_add_epi16(rb0, rb1);
            __m128i ga = _mm_add_epi16(ga0, ga1);
            rb = _mm_add_epi16(rb, _mm_srli_si128(rb, 4));
            ga = _mm_add_epi16(ga, _mm_srli_si128(ga, 4));
            __m128i uv = _mm_add_epi32(_mm_madd_epi16(rb, urb), _mm_madd_epi16(ga, uga));
            __m128i vv = _mm_add_epi32(_mm_madd_epi16(rb, vrb), _mm_madd_epi16(ga, vga));
            uv = _mm_add_epi32(_mm_srai_epi32(_mm_add_epi32(uv, _mm_set1_epi32(131072)), 18), _mm_set1_epi32(128));
            vv = _mm_add_epi32(_mm_srai_epi32(_mm_add_epi32(vv, _mm_set1_epi32(131072)), 18), _mm_set1_epi32(128));
            storeTwoChroma(u + x/2, uv);
            storeTwoChroma(v + x/2, vv);
        }
#endif
        for (; x < width; x += 2) {
            scalarInputPair(row0, row1, y0, y1, u, v, x);
            if constexpr (CopyAlpha) {
                a0[x]=row0[x*4+3]; a0[x+1]=row0[(x+1)*4+3];
                a1[x]=row1[x*4+3]; a1[x+1]=row1[(x+1)*4+3];
            }
        }
    }
}

void rgbaToYuv420(const uint8_t* rgba, std::ptrdiff_t rgbaStride,
                  uint8_t* const planes[3], const int strides[3],
                  int width, int height, uint8_t* compactAlpha,
                  std::ptrdiff_t alphaStride) noexcept {
    if(compactAlpha)
        inputRows<true>(rgba,rgbaStride,planes,strides,width,height,compactAlpha,
                        alphaStride ? alphaStride : width);
    else inputRows<false>(rgba,rgbaStride,planes,strides,width,height,nullptr,0);
}

void yuv420ToRgba(const uint8_t* const planes[3], const int strides[3],
                  uint8_t* rgba, std::ptrdiff_t rgbaStride, int width, int height,
                  const uint8_t* sourceAlphaRgba,
                  std::ptrdiff_t sourceAlphaStride) noexcept {
    if (sourceAlphaRgba)
        outputRows<true>(planes, strides, rgba, rgbaStride, width, height,
                         sourceAlphaRgba, sourceAlphaStride);
    else
        outputRows<false>(planes, strides, rgba, rgbaStride, width, height, nullptr, 0);
}

const char* colorConversionBackend() noexcept {
    return ISO_COLOR_SSE2 ? "SSE2 exact integer" : "portable exact integer";
}

} // namespace iso
