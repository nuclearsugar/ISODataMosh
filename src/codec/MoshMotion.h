#pragma once

#include "MoshControls.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
struct AVFrame;
typedef struct IsoMoshMotion IsoMoshMotion;

IsoMoshMotion *iso_mosh_motion_create(void);
void iso_mosh_motion_destroy(IsoMoshMotion *state);
/* Drop captures/scratch while retaining the last consumed button generation. */
void iso_mosh_motion_clear(IsoMoshMotion *state);
/* Cancel recording/playback until a new press. Visual resets retain stored
 * vectors; destructive resets and incompatible formats still discard them. */
void iso_mosh_motion_reset(IsoMoshMotion *state, uint64_t capture_state, uint64_t playback_state,
                           int preserve_capture, uint64_t capture_only_state);

int iso_mosh_motion_prepare(IsoMoshMotion *state, const IsoMoshControls *controls,
                           int width, int height, int active);
/* Remove displacement between unrelated pictures before any live-vector consumer. */
uint64_t iso_mosh_motion_suppress_cut(const IsoMoshMotion *state, struct AVFrame *frame);
/* Run before Core edits and routed stages. NULL frame invalidates
 * the history. Zero seconds disables the handoff and releases its storage. */
int iso_mosh_motion_handoff(IsoMoshMotion *state, struct AVFrame *frame, double now, double seconds,
                            int cut, uint64_t *edited);
/* Record the field arriving at the Looper before mixing in a recorded donor. */
int iso_mosh_motion_capture(IsoMoshMotion *state, const struct AVFrame *frame);
/* Looper-last may blend and finish geometry using a single snapshot. */
int iso_mosh_motion_needs_loop_field(const IsoMoshMotion *state);
uint64_t iso_mosh_motion_play(IsoMoshMotion *state, struct AVFrame *frame);
uint64_t iso_mosh_motion_finish(IsoMoshMotion *state, struct AVFrame *frame);
uint64_t iso_mosh_motion_apply(IsoMoshMotion *state, struct AVFrame *frame);

int iso_mosh_motion_recorded(const IsoMoshMotion *state);
int iso_mosh_motion_capacity(const IsoMoshMotion *state);
uint64_t iso_mosh_motion_bytes(const IsoMoshMotion *state);
#ifdef __cplusplus
}
#endif
