/* Selected motion geometry and forward-recorded donor loops from 1.16.0.
 * All storage is per instance. Only the captured vectors are retained; the
 * unused rolling age-map history, masks and diagnostic images are omitted. */
#include "MoshMotion.h"
#include "libavcodec/avcodec.h"
#include "libavcodec/ffedit.h"
#include "libavutil/json.h"
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Enough for all 120 frames at every supported <=16 MP / <=8192-side shape,
 * including padded macroblocks. Allocate only the requested shape and length. */
#define ISO_CAPTURE_BYTES (128u * 1024u * 1024u)
#define ISO_EMPTY INT32_MIN
#define ISO_SHORT_EMPTY INT16_MIN

typedef struct { int16_t xy[2]; } HandoffVector;
typedef struct { HandoffVector quad[4]; } HandoffBlock;
typedef struct {
    HandoffBlock *dir[3];
    unsigned valid;
} HandoffField;
typedef struct {
    HandoffField latest, anchor;
    double start, duration;
    int armed;
} MotionHandoff;

static void release_handoff(MotionHandoff *h) {
    for (int d = 0; d < 3; ++d) {
        free(h->latest.dir[d]);
        free(h->anchor.dir[d]);
    }
    memset(h, 0, sizeof(*h));
}

struct IsoMoshMotion {
    MotionHandoff handoff;
    IsoMoshControls controls;
    int width, height, mb_width, mb_height, active;
    size_t blocks;
    int32_t *work, *grid_work; /* three directions, four partitions, xy */
    int16_t *captured;        /* forward direction, four partitions, xy */
    int capacity, captured_count, recording_remaining, recording_background;
    /* Preserve a playing donor while the SAME recorder replaces stored motion. */
    int16_t *playing;
    int playing_count, playing_pinned;
    uint64_t seen_capture, seen_playback, seen_background;
    uint64_t blocked_capture, blocked_playback;
    double loop_phase;
};

static int clamp_int(int value, int low, int high) {
    return value < low ? low : value > high ? high : value;
}
static float finite_clamp(float value, float fallback, float low, float high) {
    return !isfinite(value) ? fallback : value < low ? low : value > high ? high : value;
}

IsoMoshMotion *iso_mosh_motion_create(void) {
    IsoMoshMotion *s = (IsoMoshMotion*)calloc(1, sizeof(*s));
    if (s) s->controls = iso_mosh_controls_defaults();
    return s;
}
void iso_mosh_motion_clear(IsoMoshMotion *s) {
    if (!s) return;
    uint64_t seen = s->seen_capture, playback = s->seen_playback, background = s->seen_background;
    uint64_t blocked_capture = s->blocked_capture, blocked_playback = s->blocked_playback;
    release_handoff(&s->handoff);
    free(s->work); free(s->grid_work); free(s->captured); free(s->playing);
    memset(s, 0, sizeof(*s));
    s->controls = iso_mosh_controls_defaults();
    s->seen_capture = seen;
    s->seen_background = background;
    s->seen_playback = playback;
    s->blocked_capture = blocked_capture;
    s->blocked_playback = blocked_playback;
}
void iso_mosh_motion_reset(IsoMoshMotion *s, uint64_t capture_state, uint64_t playback_state,
                           int preserve_capture, uint64_t capture_only_state) {
    if (!s) return;
    if (!preserve_capture) iso_mosh_motion_clear(s);
    s->recording_remaining = 0;
    s->recording_background = 0;
    s->seen_background = capture_only_state;
    free(s->playing); s->playing = NULL; s->playing_pinned = s->playing_count = 0;
    s->loop_phase = 0;
    s->seen_capture = capture_state;
    s->seen_playback = playback_state;
    s->blocked_capture = iso_mosh_loop_press(capture_state);
    s->blocked_playback = iso_mosh_loop_press(playback_state);
}
void iso_mosh_motion_destroy(IsoMoshMotion *s) {
    if (!s) return;
    iso_mosh_motion_clear(s);
    free(s);
}

int iso_mosh_motion_prepare(IsoMoshMotion *s, const IsoMoshControls *controls,
                           int width, int height, int active) {
    if (!s || !controls || width < 1 || height < 1 || width > 8192 || height > 8192 ||
        (uint64_t)width * height > 16u * 1024u * 1024u)
        return 0;
    if (width != s->width || height != s->height) {
        iso_mosh_motion_clear(s);
        s->width = width; s->height = height;
        s->mb_width = (width + 15) / 16; s->mb_height = (height + 15) / 16;
        s->blocks = (size_t)s->mb_width * s->mb_height;
    }
    s->controls = *controls;
    s->controls.motionGrid = clamp_int(controls->motionGrid, 1, 8);
    s->controls.gridAggregation = clamp_int(controls->gridAggregation, 0, 2);
    s->controls.motionStep = finite_clamp(controls->motionStep, 0, 0, 32);
    s->controls.deadZone = finite_clamp(controls->deadZone, 0, 0, 32);
    s->controls.motionLoopLength = clamp_int(controls->motionLoopLength, 1, 120);
    s->controls.motionLoopSpeed = finite_clamp(controls->motionLoopSpeed, 1, 0, 4);
    s->controls.motionLoopDirection = clamp_int(controls->motionLoopDirection, 0, 2);
    s->controls.motionDonorMix = finite_clamp(controls->motionDonorMix, 1, 0, 1);
    s->active = active != 0;
    return 1;
}

static json_mv2darray_t *field(const AVFrame *frame, int direction) {
    static const char *names[3] = {"forward", "backward", "direct"};
    json_t *feature = frame ? frame->ffedit_sd[FFEDIT_FEAT_MV] : NULL;
    json_t *value = feature ? json_object_get(feature, names[direction]) : NULL;
    return value && JSON_TYPE(value->flags) == JSON_TYPE_MV_2DARRAY ? value->mv2darray : NULL;
}
static int compatible(const IsoMoshMotion *s, const json_mv2darray_t *mv) {
    return mv && mv->width == s->mb_width && mv->height == s->mb_height &&
        mv->nb_blocks_array && mv->max_nb_blocks >= 1 && mv->max_nb_blocks <= 4;
}
static int present(const json_mv2darray_t *mv, int partition, size_t block) {
    if (!mv || partition < 0 || partition >= mv->max_nb_blocks || !mv->mvs[partition] ||
        (uint32_t)mv->mvs[partition][block * 2] == MV_NULL) return 0;
    /* QuickJS single-vector serialization leaves nb_blocks_array zero. The
     * actual importer honors MV_NULL for that format; match its semantics. */
    return mv->max_nb_blocks == 1 || partition < mv->nb_blocks_array[block];
}
uint64_t iso_mosh_motion_suppress_cut(const IsoMoshMotion *s, AVFrame *frame) {
    uint64_t changed = 0;
    for (int d = 0; d < 3; ++d) {
        json_mv2darray_t *mv = field(frame, d);
        if (!compatible(s, mv)) continue;
        for (int partition = 0; partition < mv->max_nb_blocks; ++partition) {
            for (size_t block = 0; block < s->blocks; ++block) {
                if (!present(mv, partition, block)) continue;
                int32_t *pair = &mv->mvs[partition][block * 2];
                if (pair[0] || pair[1]) {
                    pair[0] = pair[1] = 0;
                    ++changed;
                }
            }
        }
    }
    return changed;
}

/* A cached block always has four quadrant vectors. Missing positions are zero.
 * The cache owns values, never pointers into the parser's recyclable arena. */
static double anchor_component(const HandoffBlock *anchor, int count, int k, int axis) {
    if (count != 1) return anchor->quad[k].xy[axis];
    return 0.25 * (anchor->quad[0].xy[axis] + anchor->quad[1].xy[axis] +
                   anchor->quad[2].xy[axis] + anchor->quad[3].xy[axis]);
}

static uint64_t cache_direction(json_mv2darray_t *mv, size_t blocks, HandoffBlock *latest,
                                const HandoffBlock *anchor, double incoming) {
    uint64_t edits = 0;
    for (size_t b = 0; b < blocks; ++b) {
        HandoffBlock block = {0};
        const int count = mv->max_nb_blocks == 1 ? 1 : mv->nb_blocks_array[b];
        for (int k = 0; k < count && k < mv->max_nb_blocks; ++k) {
            if (!present(mv, k, b)) continue;
            int32_t *pair = &mv->mvs[k][b * 2];
            if (incoming < 1) {
                int changed = 0;
                for (int axis = 0; axis < 2; ++axis) {
                    // Keep a four-partition average fractional until the final rounding.
                    const double old = anchor ? anchor_component(&anchor[b], count, k, axis) : 0;
                    const int blended = (int)lround(old + incoming * (pair[axis] - old));
                    changed |= blended != pair[axis];
                    pair[axis] = blended;
                }
                edits += changed;
            }
            for (int axis = 0; axis < 2; ++axis)
                block.quad[k].xy[axis] = (int16_t)clamp_int(pair[axis], INT16_MIN, INT16_MAX);
        }
        if (count == 1) block.quad[1] = block.quad[2] = block.quad[3] = block.quad[0];
        latest[b] = block;
    }
    return edits;
}

int iso_mosh_motion_handoff(IsoMoshMotion *s, AVFrame *frame, double now, double seconds,
                            int cut, uint64_t *edited) {
    MotionHandoff *h = &s->handoff;
    if (seconds <= 0) {
        if (h->armed) release_handoff(h);
        return 1;
    }
    h->armed = 1;
    if (!frame) {
        h->latest.valid = h->anchor.valid = 0;
        h->duration = 0;
        return 1;
    }
    if (cut) {
        // On retrigger, the latest admitted blend becomes the new fixed anchor.
        const HandoffField spare = h->anchor;
        h->anchor = h->latest;
        h->latest = spare;
        h->start = now;
        h->duration = seconds;
    }
    const double elapsed = now - h->start;
    if (elapsed >= h->duration) h->duration = 0;
    const double incoming = h->duration > 0 ? fmax(0, elapsed / h->duration) : 1;
    h->latest.valid = 0;
    for (int d = 0; d < 3; ++d) {
        json_mv2darray_t *mv = field(frame, d);
        if (!compatible(s, mv)) continue;
        if (!h->latest.dir[d]) {
            h->latest.dir[d] = malloc(s->blocks * sizeof(HandoffBlock));
            if (!h->latest.dir[d]) return 0;
        }
        const HandoffBlock *anchor = (h->anchor.valid & (1u << d)) ? h->anchor.dir[d] : NULL;
        *edited += cache_direction(mv, s->blocks, h->latest.dir[d], anchor, incoming);
        h->latest.valid |= 1u << d;
    }
    return 1;
}

static size_t address(const IsoMoshMotion *s, int direction, int partition, size_t block) {
    return (((size_t)direction * 4 + partition) * s->blocks + block) * 2;
}

static int ensure_capture(IsoMoshMotion *s) {
    const size_t words = s->blocks * 8;
    const size_t bytes = words * sizeof(int16_t);
    const int capacity = s->controls.motionLoopLength;
    if (capacity < 1 || (size_t)capacity > ISO_CAPTURE_BYTES / bytes) return 0;
    if (s->capacity == capacity && s->captured) return 1;
    int16_t *changed = (int16_t*)realloc(s->captured, bytes * (size_t)capacity);
    if (!changed) return 0;
    s->captured = changed;
    if (s->captured_count > capacity) s->captured_count = capacity;
    if (s->recording_remaining) s->recording_remaining = capacity - s->captured_count;
    s->capacity = capacity;
    if (!s->captured_count) s->loop_phase = 0;
    return 1;
}

static int loop_held(const IsoMoshMotion *s);

int iso_mosh_motion_capture(IsoMoshMotion *s, const AVFrame *frame) {
    if (!s) return 1;
    const uint64_t playback = s->controls.playbackLoopState;
    if (playback != s->seen_playback) {
        if (playback & 1u) {
            s->loop_phase = 0; // Every explicit Play press selects the latest recording.
            free(s->playing); s->playing = NULL; s->playing_pinned = s->playing_count = 0;
        }
        s->seen_playback = playback;
    }
    const uint64_t state = s->controls.captureLoopState;
    const uint64_t background = s->controls.captureOnlyState;
    const int new_background = iso_mosh_loop_press(background) != iso_mosh_loop_press(s->seen_background);
    s->seen_background = background;
    if (!s->active && !new_background && !s->recording_background) return 1;
    const int new_capture = s->active && iso_mosh_loop_press(state) != iso_mosh_loop_press(s->seen_capture);
    if (new_capture || !loop_held(s)) {
        free(s->playing); s->playing = NULL; s->playing_pinned = s->playing_count = 0;
    }
    // Capture-only never replaces the donor already visible in a held playback.
    // This is a playback snapshot, not another recording path or stored loop.
    if (new_background && !new_capture && loop_held(s) && !s->playing_pinned) {
        // An unfinished Capture + Play previews frame zero in every direction.
        const int count = s->recording_remaining && s->captured_count ? 1 : s->captured_count;
        const size_t bytes = (size_t)count * s->blocks * 8 * sizeof(int16_t);
        if (bytes) {
            s->playing = (int16_t*)malloc(bytes);
            if (!s->playing) return 1; // Keep current visuals if a snapshot cannot be allocated.
            memcpy(s->playing, s->captured, bytes);
        }
        s->playing_count = count;
        s->playing_pinned = 1;
    }
    const int held = (state & 1u) && iso_mosh_loop_press(state) != s->blocked_capture;
    s->seen_capture = state;
    // Release ends the visible preview, but the armed recording keeps filling.
    // The press serial also survives a press/release coalesced into one request.
    if (!new_capture && !new_background && (!s->captured || (!s->recording_remaining && !held))) return 1;
    if (!ensure_capture(s)) return 0;
    if (new_capture || new_background) {
        s->captured_count = 0;
        s->recording_remaining = s->capacity;
        s->recording_background = !new_capture;
        if (!s->playing_pinned) s->loop_phase = 0;
    }
    if (s->recording_remaining > 0) {
        int16_t *out = s->captured + (size_t)s->captured_count * s->blocks * 8;
        const json_mv2darray_t *mv = field(frame, 0);
        int any = 0;
        for (size_t i = 0; i < s->blocks * 8; ++i) out[i] = ISO_SHORT_EMPTY;
        if (compatible(s, mv)) for (int k = 0; k < mv->max_nb_blocks; ++k)
            for (size_t b = 0; b < s->blocks; ++b) if (present(mv, k, b)) {
                any = 1;
                const size_t a = ((size_t)k * s->blocks + b) * 2;
                out[a] = (int16_t)clamp_int(mv->mvs[k][b * 2], -32767, 32767);
                out[a + 1] = (int16_t)clamp_int(mv->mvs[k][b * 2 + 1], -32767, 32767);
            }
        // Intra/reference frames have no source prediction to capture. Do not
        // make an empty first frame the preview for the entire recording.
        if (!any) return 1;
        ++s->captured_count;
        --s->recording_remaining;
    }
    return 1;
}

static int loop_index(const IsoMoshMotion *s, int n) {
    if (n < 2) return 0;
    const int length = s->controls.motionLoopDirection == 2 ? (n - 1) * 2 : n;
    int index = (int)floor(fmod(s->loop_phase, length));
    if (index < 0) index += length;
    if (s->controls.motionLoopDirection == 1) return n - 1 - index;
    if (s->controls.motionLoopDirection == 2 && index >= n) return length - index;
    return index;
}

static int snapshot(IsoMoshMotion *s, const AVFrame *frame) {
    if (!s->work) s->work = (int32_t*)malloc(s->blocks * 24 * sizeof(int32_t));
    if (!s->work) return 0;
    for (size_t i = 0; i < s->blocks * 24; ++i) s->work[i] = ISO_EMPTY;
    for (int d = 0; d < 3; ++d) {
        const json_mv2darray_t *mv = field(frame, d);
        if (!compatible(s, mv)) continue;
        for (int k = 0; k < mv->max_nb_blocks; ++k)
            for (size_t b = 0; b < s->blocks; ++b) if (present(mv, k, b)) {
                const size_t a = address(s, d, k, b);
                s->work[a] = mv->mvs[k][b * 2];
                s->work[a + 1] = mv->mvs[k][b * 2 + 1];
            }
    }
    return 1;
}

static int apply_grid(IsoMoshMotion *s) {
    const int grid = s->controls.motionGrid;
    if (!s->grid_work) s->grid_work = (int32_t*)malloc(s->blocks * 24 * sizeof(int32_t));
    if (!s->grid_work) return 0;
    memcpy(s->grid_work, s->work, s->blocks * 24 * sizeof(int32_t));
    // Each input participates once per partition, independent of grid size.
    for (int d = 0; d < 3; ++d) for (int k = 0; k < 4; ++k)
        for (int gy = 0; gy < s->mb_height; gy += grid)
            for (int gx = 0; gx < s->mb_width; gx += grid) {
                const int x1 = clamp_int(gx + grid, 0, s->mb_width);
                const int y1 = clamp_int(gy + grid, 0, s->mb_height);
                double sumx = 0, sumy = 0, strongest = -1;
                int count = 0;
                for (int y = gy; y < y1; ++y) for (int x = gx; x < x1; ++x) {
                    const size_t b = (size_t)y * s->mb_width + x;
                    size_t a = address(s, d, k, b);
                    if (s->work[a] == ISO_EMPTY) a = address(s, d, 0, b);
                    if (s->work[a] == ISO_EMPTY) continue;
                    const double vx = s->work[a], vy = s->work[a + 1];
                    if (s->controls.gridAggregation == 1) {
                        const double magnitude = vx * vx + vy * vy;
                        if (magnitude > strongest) {sumx = vx; sumy = vy; strongest = magnitude;}
                    } else if (s->controls.gridAggregation == 2) {
                        if (!count) {sumx = vx; sumy = vy;}
                    } else {sumx += vx; sumy += vy;}
                    ++count;
                }
                if (!count) continue;
                if (s->controls.gridAggregation == 0) {sumx /= count; sumy /= count;}
                const int32_t vx = (int32_t)lrint(sumx), vy = (int32_t)lrint(sumy);
                for (int y = gy; y < y1; ++y) for (int x = gx; x < x1; ++x) {
                    const size_t a = address(s, d, k, (size_t)y * s->mb_width + x);
                    if (s->work[a] == ISO_EMPTY) continue;
                    s->grid_work[a] = vx; s->grid_work[a + 1] = vy;
                }
            }
    int32_t *swap = s->work; s->work = s->grid_work; s->grid_work = swap;
    return 1;
}

static int loop_held(const IsoMoshMotion *s) {
    return ((s->controls.captureLoopState & 1u) &&
                iso_mosh_loop_press(s->controls.captureLoopState) != s->blocked_capture) ||
           ((s->controls.playbackLoopState & 1u) &&
                iso_mosh_loop_press(s->controls.playbackLoopState) != s->blocked_playback);
}

static void advance_phase(IsoMoshMotion *s, int count) {
    s->loop_phase += s->controls.motionLoopSpeed;
    if (fabs(s->loop_phase) > 1000000) s->loop_phase = fmod(s->loop_phase, 2 * count);
}

int iso_mosh_motion_needs_loop_field(const IsoMoshMotion *s) {
    return s && (s->recording_remaining || loop_held(s) ||
        iso_mosh_loop_press(s->controls.captureLoopState) != iso_mosh_loop_press(s->seen_capture) ||
        iso_mosh_loop_press(s->controls.captureOnlyState) != iso_mosh_loop_press(s->seen_background));
}

static uint64_t apply_motion(IsoMoshMotion *s, AVFrame *frame, int playback, int finish) {
    if (!s || !s->active || !s->blocks) return 0;
    const float mix = s->controls.motionDonorMix;
    const int count = s->playing_pinned ? s->playing_count : s->captured_count;
    const int recording = !s->playing_pinned && s->recording_remaining;
    const int donor = playback && loop_held(s) && count && mix > 0;
    const int geometry = s->controls.motionGrid > 1 || s->controls.motionStep > 0 || s->controls.deadZone > 0;
    if (!donor && !(finish && geometry)) {
        // Historically a held zero-mix loop advances while geometry is active.
        if (playback && geometry && loop_held(s) && count && !recording) advance_phase(s, count);
        return 0;
    } // Neutral path allocates no vector scratch.
    if (!snapshot(s, frame)) return 0;
    if (playback && recording) s->loop_phase = 0;
    // Preview the first captured motion from the very first eligible frame,
    // including Reverse/Ping-Pong, while the rest of the loop records.
    const int index = recording ? 0 : loop_index(s, count);
    if (donor) {
        const int16_t *recorded = (s->playing_pinned ? s->playing : s->captured) + (size_t)index * s->blocks * 8;
        for (int k = 0; k < 4; ++k) for (size_t b = 0; b < s->blocks; ++b) {
            const size_t a = address(s, 0, k, b);
            if (s->work[a] == ISO_EMPTY || recorded[a] == ISO_SHORT_EMPTY) continue;
            s->work[a] = (int32_t)lrint((double)s->work[a] + ((double)recorded[a] - s->work[a]) * mix);
            s->work[a + 1] = (int32_t)lrint((double)s->work[a + 1] + ((double)recorded[a + 1] - s->work[a + 1]) * mix);
        }
    }
    if (finish && s->controls.motionGrid > 1 && !apply_grid(s)) return 0;
    json_t *feature = frame ? frame->ffedit_sd[FFEDIT_FEAT_MV] : NULL;
    json_t *overflow = feature ? json_object_get(feature, "overflow") : NULL;
    if (overflow && frame->jctx) {
        overflow->str = json_allocator_strdup(frame->jctx, "truncate");
        json_set_len(overflow, 8);
    }
    uint64_t changed = 0;
    for (int d = 0; d < 3; ++d) {
        json_mv2darray_t *mv = field(frame, d);
        if (!compatible(s, mv)) continue;
        for (int k = 0; k < mv->max_nb_blocks; ++k) for (size_t b = 0; b < s->blocks; ++b) {
            const size_t a = address(s, d, k, b);
            if (!present(mv, k, b) || s->work[a] == ISO_EMPTY) continue;
            double x = s->work[a], y = s->work[a + 1];
            if (finish && s->controls.deadZone > 0 && hypot(x, y) < 2 * s->controls.deadZone) x = y = 0;
            if (finish && s->controls.motionStep > 0) {
                const double step = 2 * fmax(.5, s->controls.motionStep);
                x = round(x / step) * step; y = round(y / step) * step;
            }
            const int32_t vx = (int32_t)lrint(fmax(-4095, fmin(4095, x)));
            const int32_t vy = (int32_t)lrint(fmax(-4095, fmin(4095, y)));
            int32_t *out = mv->mvs[k] + b * 2;
            if (out[0] != vx || out[1] != vy) ++changed;
            out[0] = vx; out[1] = vy;
        }
    }
    if (playback && loop_held(s) && count && !recording) advance_phase(s, count);
    return changed;
}

uint64_t iso_mosh_motion_apply(IsoMoshMotion *s, AVFrame *frame) {
    return apply_motion(s, frame, 1, 1);
}

uint64_t iso_mosh_motion_play(IsoMoshMotion *s, AVFrame *frame) {
    return apply_motion(s, frame, 1, 0);
}

uint64_t iso_mosh_motion_finish(IsoMoshMotion *s, AVFrame *frame) {
    return apply_motion(s, frame, 0, 1);
}

int iso_mosh_motion_recorded(const IsoMoshMotion *s) { return s ? s->captured_count : 0; }
int iso_mosh_motion_capacity(const IsoMoshMotion *s) { return s ? s->capacity : 0; }
uint64_t iso_mosh_motion_bytes(const IsoMoshMotion *s) {
    if (!s) return 0;
    uint64_t bytes = s->captured ? (uint64_t)s->capacity * s->blocks * 8 * sizeof(int16_t) : 0;
    if (s->playing) bytes += (uint64_t)s->playing_count * s->blocks * 8 * sizeof(int16_t);
    if (s->work) bytes += (uint64_t)s->blocks * 24 * sizeof(int32_t);
    if (s->grid_work) bytes += (uint64_t)s->blocks * 24 * sizeof(int32_t);
    for (int d = 0; d < 3; ++d) {
        if (s->handoff.latest.dir[d]) bytes += s->blocks * sizeof(HandoffBlock);
        if (s->handoff.anchor.dir[d]) bytes += s->blocks * sizeof(HandoffBlock);
    }
    return bytes;
}
