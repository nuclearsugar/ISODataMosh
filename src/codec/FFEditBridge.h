#pragma once
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
struct AVFrame;
struct AVPacket;
struct AVCodecContext;
typedef struct IsoMotionState IsoMotionState;
typedef struct IsoMotionOptions {
    float amount;
    float hold;
    float density;
    float drift_x_pixels;
    float drift_y_pixels;
    double scale_x_step; // Backward sampling factor minus one, for this frame.
    double scale_y_step;
    double rotation_cos_minus_one; // Inverse rotation in bottom-up capture space.
    double rotation_sin;
    double anchor_x_pixels; // Scale/rotation pivot in bottom-up processing pixels.
    double anchor_y_pixels;
    int image_width;
    int image_height;
    double delta_seconds;
    int freeze;
} IsoMotionOptions;
IsoMotionState *iso_motion_create(void);
void iso_motion_destroy(IsoMotionState *state);
void iso_motion_clear(IsoMotionState *state);
void iso_motion_invalidate(IsoMotionState *state);
uint64_t iso_motion_edit(IsoMotionState *state, struct AVFrame *frame,
                         const IsoMotionOptions *options);
uint64_t iso_motion_drift(struct AVFrame *frame, const IsoMotionOptions *options);
void iso_motion_attach(struct AVPacket *packet, const struct AVFrame *frame);
void iso_motion_release_frame(struct AVFrame *frame);
/* Opaque access keeps FFglitch's C-only JSON implementation out of C++. */
void *iso_feature_arena_create(int large);
void iso_feature_arena_free(void *arena);
int iso_feature_arena_rewind(void *arena, size_t maximum_bytes);
uint64_t iso_motion_count_intra(const struct AVFrame *frame);
/* Pinned MPEG decoder reference view for post-reconstruction Live Refresh.
 * Validates that frame is the actual latest reference before it is modified;
 * returns the coded allocation extent and the actual per-block intra flags. */
int iso_decoder_reference_info(const struct AVCodecContext *decoder,
    const struct AVFrame *frame, uint8_t *intra, size_t capacity,
    int *coded_width, int *coded_height);
#ifdef __cplusplus
}
#endif
