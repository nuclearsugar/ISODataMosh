#pragma once

#include "MoshControls.h"
#include <cstdint>

struct AVCodecContext;

namespace iso {

// The final decoder alone receives this callback. Neutral controls leave it
// null, retaining the original reconstruction path without per-block work.
class MoshDecoder {
public:
    void configure(const IsoMoshControls& controls, int width, int height,
                   bool moshActive) noexcept;
    void attach(AVCodecContext* decoder) noexcept;
    bool active() const noexcept { return enabled_; }
private:
    static int reconstruct(void* opaque, int16_t block[64],
                           const uint8_t permutation[64], int blockIndex,
                           int mbX, int mbY, int mbWidth, int mbHeight,
                           int intra) noexcept;
    // Multiplication order is unchanged: total * plane once per configure,
    // then original * AC * planeResidual at reconstruction time.
    float planeResidual_[2] = {1, 1};
    float ac_ = 1;
    int mbWidth_ = 0, mbHeight_ = 0;
    bool enabled_ = false;
};

} // namespace iso
