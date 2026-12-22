#pragma once
#include <stdint.h>

/* Selected 1.16 controls. UI percentages become fractions at the FFGL
 * boundary. No master switch is needed: the defaults are exact no-ops. */
typedef struct IsoMoshControls {
    float residualAmount, lumaResidual, colorResidual; /* 0..3; neutral 1 */
    int motionGrid, gridAggregation; /* macroblocks; Average/Strongest/Sampled */
    float motionStep, deadZone; /* processing pixels */
    uint64_t captureOnlyState; /* Same recorder, no mosh activation or playback. */
    uint64_t captureLoopState; /* Low bit: held; high bits: generation of both edges. */
    uint64_t playbackLoopState; /* Held playback of stored motion; never records. */
    int motionLoopLength; /* eligible processed frames recorded per press */
    float motionLoopSpeed;
    int motionLoopDirection; /* Forward/Reverse/Ping-Pong */
    float motionDonorMix, acAmount; /* neutral 1 */
} IsoMoshControls;

/* Each press advances this serial; its following release has the same serial.
 * A tap coalesced into a released worker request still starts one recording. */
static inline uint64_t iso_mosh_loop_press(uint64_t state) {
    return (state >> 2) + (state & 1u);
}

static inline IsoMoshControls iso_mosh_controls_defaults(void) {
    IsoMoshControls x = {0};
    x.residualAmount = x.lumaResidual = x.colorResidual = 1.0f;
    x.motionGrid = 1;
    x.motionLoopLength = 30;
    x.motionLoopSpeed = x.motionDonorMix = x.acAmount = 1.0f;
    return x;
}
