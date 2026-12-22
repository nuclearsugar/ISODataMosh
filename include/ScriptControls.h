#pragma once
#include <stdint.h>
#include <math.h>

/* Only controls used by DD Instant, DD Random and DD Selective. */
typedef struct IsoScriptControls {
    int customize;
    int lengthFrames;
    int burstFrames; /* Shared automatic burst duration in eligible frames. */
    double modMix; /* Shared wet fraction after the selected script. */
    double amount, threshold, percent, feedback;
    uint32_t seed;
    uint64_t resetSerial;
    int triggerHeld;
    uint32_t triggerPress;
    int deactivated, reverseDisplacement;
    uint32_t disableSerial;
    double triggerThreshold; /* Shared automatic gate. Zero Max/Min use threshold for their Limit. */
    /* Native additions use their own independently registered control banks. */
    int nativeValueCount;
    double nativeValues[12];
} IsoScriptControls;

/* Both endpoints are encoded vector components. Interpolate once in codec units. */
static inline int32_t iso_mod_mix_component(int32_t dry, int32_t wet, double fraction) {
    return (int32_t)round(dry + ((double)wet - dry) * fraction);
}

enum IsoScriptControlMask {
    ISO_CTL_LENGTH = 1u << 0,
    ISO_CTL_AMOUNT = 1u << 1,
    ISO_CTL_THRESHOLD = 1u << 2,
    ISO_CTL_PERCENT = 1u << 3,
    ISO_CTL_FEEDBACK = 1u << 4,
    ISO_CTL_RANDOM = 1u << 15
};

static inline IsoScriptControls iso_script_controls_default(void) {
    IsoScriptControls c = {0};
    c.modMix=1.0; c.burstFrames=10; c.lengthFrames=20; c.amount=20; c.threshold=95; c.percent=10;
    c.triggerThreshold=0; c.feedback=0.5; c.seed=1;
    return c;
}
