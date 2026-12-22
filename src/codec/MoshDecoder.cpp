#include "MoshDecoder.h"

extern "C" {
#include "libavcodec/avcodec.h"
}

#include <algorithm>
#include <cmath>
#include <cstring>

#if !defined(ISO_DATAMOSH_COEFFICIENT_SCALAR) && \
    (defined(__SSE2__) || defined(_M_X64) || \
     (defined(_M_IX86_FP) && _M_IX86_FP >= 2))
#include <emmintrin.h>
#define ISO_MOSH_COEFFICIENT_SSE2 1
#else
#define ISO_MOSH_COEFFICIENT_SSE2 0
#endif

namespace iso {
namespace {
float finiteClamp(float value, float fallback, float low, float high) noexcept {
    return std::isfinite(value) ? std::clamp(value, low, high) : fallback;
}

int16_t boundedCoefficient(float value, int16_t original) noexcept {
    // Preserve unchanged codec data exactly; only newly modified values are
    // bounded to the MPEG residual domain before SIMD IDCT.
    if (value == static_cast<float>(original)) return original;
    if (!std::isfinite(value)) return 0;
    return static_cast<int16_t>(std::lround(std::clamp(value, -2048.0f, 2047.0f)));
}

int hasCoefficients(const int16_t block[64]) noexcept {
#if ISO_MOSH_COEFFICIENT_SSE2
    const __m128i zero = _mm_setzero_si128();
    for (int i = 0; i < 64; i += 8) {
        const __m128i words = _mm_loadu_si128(reinterpret_cast<const __m128i*>(block + i));
        if (_mm_movemask_epi8(_mm_cmpeq_epi16(words, zero)) != 0xffff) return 1;
    }
#else
    for (int i = 0; i < 64; ++i) if (block[i]) return 1;
#endif
    return 0;
}

int16_t transformCoefficient(int16_t original, float ac, float residual,
                             bool dc) noexcept {
    if (!original) return 0;
    float value = original;
    if (!dc) value *= ac;
    value *= residual;
    // Do not combine these gains or simplify this accumulation: the original
    // float round-off near half integers is part of the existing effect.
    const float mixed = static_cast<float>(original) + (value - original);
    return boundedCoefficient(mixed, original);
}

#if ISO_MOSH_COEFFICIENT_SSE2
template<bool ApplyAc, bool ApplyResidual>
int transformBlock(int16_t block[64], int dc, float ac, float residual) noexcept {
    const __m128i zero = _mm_setzero_si128();
    const __m128 acGain = _mm_set1_ps(ac), residualGain = _mm_set1_ps(residual);
    const __m128 low = _mm_set1_ps(-2048.0f), high = _mm_set1_ps(2047.0f);
    const __m128 half = _mm_set1_ps(.5f), negativeHalf = _mm_set1_ps(-.5f);
    const __m128i dcIndex = _mm_set1_epi32(dc);
    __m128i nonzero = zero;
    for (int i = 0; i < 64; i += 8) {
        const __m128i words = _mm_loadu_si128(reinterpret_cast<const __m128i*>(block + i));
        // Uncoded/sparse groups need no float work, clipping or rounding.
        if (_mm_movemask_epi8(_mm_cmpeq_epi16(words, zero)) == 0xffff) continue;
        const __m128i sign = _mm_cmpgt_epi16(zero, words);
        const __m128i originals[2] = {
            _mm_unpacklo_epi16(words, sign), _mm_unpackhi_epi16(words, sign)
        };
        __m128i results[2];
        for (int group = 0; group < 2; ++group) {
            const int first = i + group * 4;
            const __m128 source = _mm_cvtepi32_ps(originals[group]);
            __m128 value = source;
            if constexpr (ApplyAc) {
                value = _mm_mul_ps(value, acGain);
                if (dc >= first && dc < first + 4) {
                    const __m128 dcMask = _mm_castsi128_ps(_mm_cmpeq_epi32(
                        _mm_set_epi32(first + 3, first + 2, first + 1, first), dcIndex));
                    value = _mm_or_ps(_mm_and_ps(dcMask, source), _mm_andnot_ps(dcMask, value));
                }
            }
            if constexpr (ApplyResidual) value = _mm_mul_ps(value, residualGain);
            const __m128 mixed = _mm_add_ps(source, _mm_sub_ps(value, source));
            const __m128 unchanged = _mm_cmpeq_ps(mixed, source);
            // Sanitized gains and int16 input keep every intermediate finite.
            const __m128 clamped = _mm_min_ps(high, _mm_max_ps(low, mixed));
            const __m128i integral = _mm_cvttps_epi32(clamped);
            const __m128 fraction = _mm_sub_ps(clamped, _mm_cvtepi32_ps(integral));
            // lround is ties-away-from-zero, independently of MXCSR rounding.
            // Adding +/-0.5 first would misround the float immediately below
            // a half integer; compare the exact remainder after truncation.
            __m128i rounded = _mm_sub_epi32(integral,
                _mm_castps_si128(_mm_cmpge_ps(fraction, half)));
            rounded = _mm_add_epi32(rounded,
                _mm_castps_si128(_mm_cmple_ps(fraction, negativeHalf)));
            const __m128i keep = _mm_castps_si128(unchanged);
            results[group] = _mm_or_si128(_mm_and_si128(keep, originals[group]),
                                          _mm_andnot_si128(keep, rounded));
        }
        const __m128i output = _mm_packs_epi32(results[0], results[1]);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(block + i), output);
        nonzero = _mm_or_si128(nonzero, output);
    }
    return _mm_movemask_epi8(_mm_cmpeq_epi16(nonzero, zero)) != 0xffff;
}
#endif
} // namespace

void MoshDecoder::configure(const IsoMoshControls& controls, int width, int height,
                            bool moshActive) noexcept {
    const float residual = finiteClamp(controls.residualAmount, 1, 0, 3);
    const float luma = finiteClamp(controls.lumaResidual, 1, 0, 3);
    const float color = finiteClamp(controls.colorResidual, 1, 0, 3);
    planeResidual_[0] = residual * luma;
    planeResidual_[1] = residual * color;
    ac_ = finiteClamp(controls.acAmount, 1, 0, 4);
    mbWidth_ = width > 0 && width <= 8192 ? (width + 15) / 16 : 0;
    mbHeight_ = height > 0 && height <= 8192 ? (height + 15) / 16 : 0;
    enabled_ = moshActive && mbWidth_ && mbHeight_ &&
        (residual != 1 || luma != 1 || color != 1 || ac_ != 1);
}

void MoshDecoder::attach(AVCodecContext* decoder) noexcept {
    if (!decoder) return;
    decoder->iso_reconstruct_block_callback = enabled_ ? &MoshDecoder::reconstruct : nullptr;
    decoder->iso_reconstruct_block_opaque = enabled_ ? this : nullptr;
}

int MoshDecoder::reconstruct(void* opaque, int16_t block[64],
                             const uint8_t permutation[64], int blockIndex,
                             int mbX, int mbY, int mbWidth, int mbHeight,
                             int intra) noexcept {
    auto& self = *static_cast<MoshDecoder*>(opaque);
    if (!self.enabled_ || blockIndex < 0 || blockIndex >= 6 ||
        mbX < 0 || mbY < 0 || mbX >= self.mbWidth_ || mbY >= self.mbHeight_ ||
        mbWidth != self.mbWidth_ || mbHeight != self.mbHeight_) {
        return hasCoefficients(block);
    }

    const float residual = intra ? 1 : self.planeResidual_[blockIndex < 4 ? 0 : 1];
    if (residual == 1 && self.ac_ == 1) return hasCoefficients(block);
    if (residual == 0) {
        std::memset(block, 0, 64 * sizeof(*block));
        return 0;
    }
    // FFmpeg's IDCT permutation is a bijection. AC gain treats all 63 AC
    // entries identically, so contiguous traversal only needs the DC location.
    const int dc = permutation[0];
    if (self.ac_ == 0) {
        const int16_t value = transformCoefficient(block[dc], 1, residual, true);
        std::memset(block, 0, 64 * sizeof(*block));
        block[dc] = value;
        return value != 0;
    }
#if ISO_MOSH_COEFFICIENT_SSE2
    if (self.ac_ == 1) return transformBlock<false, true>(block, dc, self.ac_, residual);
    if (residual == 1) return transformBlock<true, false>(block, dc, self.ac_, residual);
    return transformBlock<true, true>(block, dc, self.ac_, residual);
#else
    bool nonzero = false;
    for (int i = 0; i < 64; ++i) {
        block[i] = transformCoefficient(block[i], self.ac_, residual, i == dc);
        nonzero |= block[i] != 0;
    }
    return nonzero ? 1 : 0;
#endif
}

} // namespace iso
