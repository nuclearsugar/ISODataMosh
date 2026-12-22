/* ISO Datamosh: typed C bridge to FFglitch's compact JSON features. */
#include "FFEditBridge.h"
#include "libavcodec/avcodec.h"
#include "libavcodec/ffedit.h"
#include "libavcodec/mpegvideo.h"
#include "libavutil/json.h"
#include "libavutil/mem.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

struct IsoMotionState {
    int width, height;
    float *history;
    uint8_t *valid;
};

IsoMotionState *iso_motion_create(void) {
    return calloc(1, sizeof(IsoMotionState));
}
void iso_motion_clear(IsoMotionState *s) {
    if (!s) return;
    free(s->history); free(s->valid);
    memset(s, 0, sizeof(*s));
}
void iso_motion_destroy(IsoMotionState *s) {
    if (!s) return;
    iso_motion_clear(s); free(s);
}
void iso_motion_invalidate(IsoMotionState *s) {
    if (!s || !s->valid) return;
    memset(s->valid, 0, (size_t)s->width * s->height * 3 * 4);
}
static uint32_t block_hash(uint32_t v) {
    v ^= v >> 16; v *= 0x7feb352du;
    v ^= v >> 15; v *= 0x846ca68bu;
    return v ^ (v >> 16);
}
static int ensure_history(IsoMotionState *s, int width, int height) {
    if (s->width == width && s->height == height && s->history) return 1;
    iso_motion_clear(s);
    size_t n = (size_t)width * height * 3 * 4;
    s->history = calloc(n * 2, sizeof(float));
    s->valid = calloc(n, 1);
    if (!s->history || !s->valid) { iso_motion_clear(s); return 0; }
    s->width = width; s->height = height;
    return 1;
}

static uint64_t edit_motion(IsoMotionState *s, AVFrame *frame,
                        const IsoMotionOptions *o) {
    json_t *feature = frame->ffedit_sd[FFEDIT_FEAT_MV];
    json_ctx_t *jctx = frame->jctx;
    if (!feature || !jctx) return 0;
    json_t *overflow = json_object_get(feature, "overflow");
    if (overflow) {
        /* Never permit FFglitch's assert/exit overflow behavior in a host. */
        overflow->str = json_allocator_strdup(jctx, "truncate");
        json_set_len(overflow, 8);
    }
    const char *directions[3] = {"forward", "backward", "direct"};
    uint64_t edited = 0;
    float history_weight = o->hold <= 0 ? 0 : o->hold >= 1 ? 1
        : powf(o->hold, (float)(o->delta_seconds * 30.0));
    for (int d = 0; d < 3; ++d) {
        json_t *field = json_object_get(feature, directions[d]);
        if (!field || JSON_TYPE(field->flags) != JSON_TYPE_MV_2DARRAY) continue;
        json_mv2darray_t *mv = field->mv2darray;
        if (s && !ensure_history(s, mv->width, mv->height)) return edited;
        size_t blocks = (size_t)mv->width * mv->height;
        for (int k = 0; k < mv->max_nb_blocks && k < 4; ++k) {
            int32_t *values = mv->mvs[k];
            if (!values) continue;
            for (size_t b = 0; b < blocks; ++b) {
                if (((s || mv->max_nb_blocks != 1) && k >= mv->nb_blocks_array[b]) || (uint32_t)values[b*2] == MV_NULL)
                    continue; // never invent syntax for uncoded macroblocks
                float x = values[b*2], y = values[b*2+1];
                if (s) {
                    size_t h = ((size_t)d * 4 + k) * blocks + b;
                    if (s->valid[h]) {
                        if (o->freeze) { x = s->history[h*2]; y = s->history[h*2+1]; }
                        else {
                            x = history_weight * s->history[h*2] + (1-history_weight) * x;
                            y = history_weight * s->history[h*2+1] + (1-history_weight) * y;
                        }
                    }
                    s->history[h*2] = x; s->history[h*2+1] = y; s->valid[h] = 1;
                }
                if (o->density <= 0 || (o->density < 1 &&
                    (double)block_hash((uint32_t)b ^ 0x149fe3u) / 4294967296.0 >= o->density))
                    continue;
                /* MPEG-4 Part 2 and MPEG-2 use half-pel vectors. A positive
                 * sampling vector moves visible content in the negative direction.
                 */
                double nx = x * o->amount - 2.0 * o->drift_x_pixels;
                double ny = y * o->amount - 2.0 * o->drift_y_pixels;
                if (o->scale_x_step != 0 || o->scale_y_step != 0 ||
                    o->rotation_cos_minus_one != 0 || o->rotation_sin != 0) {
                    /* The live codecs use 16x16 macroblocks; the bridge also
                     * supports four raster-ordered 8x8 MPEG-4 blocks. Clip the block footprint to the
                     * actual image so partial edge blocks use the right center.
                     * Scale is added after motion history/hold and density. */
                    const int split = mv->nb_blocks_array[b] == 4;
                    const int size = split ? 8 : 16;
                    const int left = (int)(b % mv->width) * 16 + (split ? (k & 1) * 8 : 0);
                    const int top = (int)(b / mv->width) * 16 + (split ? (k >> 1) * 8 : 0);
                    const double cx = (fmin(left, o->image_width) + fmin(left + size, o->image_width)) * 0.5 - o->anchor_x_pixels;
                    const double cy = (fmin(top, o->image_height) + fmin(top + size, o->image_height)) * 0.5 - o->anchor_y_pixels;
                    nx += 2.0 * cx * o->scale_x_step;
                    ny += 2.0 * cy * o->scale_y_step;
                    if (o->rotation_cos_minus_one != 0 || o->rotation_sin != 0) {
                        /* Backward S^-1 R^-1 sampling composes visible scale
                         * followed by rotation about the same drift anchor, in
                         * pixel coordinates (no aspect-ratio distortion).
                         * Keep the existing zero-rotation arithmetic unchanged. */
                        nx += 2.0 * (1.0 + o->scale_x_step) *
                            (cx * o->rotation_cos_minus_one - cy * o->rotation_sin);
                        ny += 2.0 * (1.0 + o->scale_y_step) *
                            (cx * o->rotation_sin + cy * o->rotation_cos_minus_one);
                    }
                }
                if (!isfinite(nx) || !isfinite(ny)) continue;
                nx = fmax(-4095.0, fmin(4095.0, nx));
                ny = fmax(-4095.0, fmin(4095.0, ny));
                int ix = (int)lrint(nx), iy = (int)lrint(ny);
                if (ix != values[b*2] || iy != values[b*2+1]) ++edited;
                values[b*2] = ix; values[b*2+1] = iy;
            }
        }
    }
    return edited;
}

uint64_t iso_motion_edit(IsoMotionState *s, AVFrame *frame, const IsoMotionOptions *options) {
    return s ? edit_motion(s, frame, options) : 0;
}

uint64_t iso_motion_drift(AVFrame *frame, const IsoMotionOptions *options) {
    IsoMotionOptions drift = *options;
    drift.amount = 1;
    drift.hold = 0;
    return edit_motion(NULL, frame, &drift);
}

void iso_motion_attach(AVPacket *packet, const AVFrame *frame) {
    memset(packet->ffedit_sd, 0, sizeof(packet->ffedit_sd));
    memcpy(packet->ffedit_sd, frame->ffedit_sd, sizeof(packet->ffedit_sd));
    packet->jctx = frame->jctx;
}
void iso_motion_release_frame(AVFrame *frame) {
    if (!frame || !frame->jctx) return;
    json_ctx_free(frame->jctx);
    av_freep(&frame->jctx);
    memset(frame->ffedit_sd, 0, sizeof(frame->ffedit_sd));
}

uint64_t iso_motion_count_intra(const AVFrame *frame) {
    json_t *info=frame->ffedit_sd[FFEDIT_FEAT_INFO];
    if(!info) return 0;
    json_t *rows=json_object_get(info,"mb_type");
    if(!rows || JSON_TYPE(rows->flags)!=JSON_TYPE_ARRAY) return 0;
    uint64_t count=0;
    for(size_t y=0;y<json_array_length(rows);++y) {
        json_t *row=json_array_get(rows,y);
        if(!row || JSON_TYPE(row->flags)!=JSON_TYPE_ARRAY) continue;
        for(size_t x=0;x<json_array_length(row);++x) {
            json_t *value=json_array_get(row,x);
            if(value && JSON_TYPE(value->flags)==JSON_TYPE_STRING && value->str[0]=='I') ++count;
        }
    }
    return count;
}

int iso_decoder_reference_info(const AVCodecContext *decoder,
    const AVFrame *frame, uint8_t *intra, size_t capacity,
    int *coded_width, int *coded_height) {
    if (!decoder || !frame || !intra || !coded_width || !coded_height ||
        !decoder->priv_data || decoder->thread_count != 1 ||
        (decoder->codec_id != AV_CODEC_ID_MPEG4 && decoder->codec_id != AV_CODEC_ID_MPEG2VIDEO) ||
        frame->format != AV_PIX_FMT_YUV420P) return 0;
    /* Both pinned private decoder types put MpegEncContext first. Keeping this
     * dependency in the C bridge avoids exposing FFmpeg internals to the worker
     * or mutating/detaching a presentation-only copy of its reference picture. */
    const MpegEncContext *s = (const MpegEncContext *)decoder->priv_data;
    /* MPEG-2 clears current_picture_ptr after returning each completed frame;
     * next_picture_ptr retains that same I/P picture for the next prediction.
     * MPEG-4 retains both pointers. Verify the returned storage in either case. */
    const Picture *picture = s->next_picture_ptr;
    if (!picture || !picture->f || !picture->mb_type || !picture->reference ||
        (s->current_picture_ptr && s->current_picture_ptr != picture) ||
        s->mb_width <= 0 || s->mb_height <= 0 ||
        (size_t)s->mb_width * s->mb_height > capacity) return 0;
    *coded_width = s->mb_width * 16;
    *coded_height = s->mb_height * 16;
    for (int p = 0; p < 3; ++p) {
        const int w = *coded_width >> (p != 0), h = *coded_height >> (p != 0);
        if (frame->data[p] != picture->f->data[p] || frame->linesize[p] < w) return 0;
        const AVBufferRef *allocation = av_frame_get_plane_buffer((AVFrame *)frame, p);
        if (!allocation || frame->data[p] < allocation->data ||
            (size_t)(frame->data[p] - allocation->data) +
                (size_t)(h - 1) * frame->linesize[p] + w > allocation->size) return 0;
    }
    for (int y = 0; y < s->mb_height; ++y)
        for (int x = 0; x < s->mb_width; ++x)
            intra[(size_t)y * s->mb_width + x] = !!IS_INTRA(picture->mb_type[y * s->mb_stride + x]);
    return 1;
}

void *iso_feature_arena_create(int large) {
    json_ctx_t *arena=av_mallocz(sizeof(*arena));
    if(arena) json_ctx_start(arena,large);
    return arena;
}
void iso_feature_arena_free(void *arena) {
    if(arena) { json_ctx_free(arena); av_free(arena); }
}
int iso_feature_arena_rewind(void *arena,size_t maximum_bytes) {
    return arena && json_ctx_allocated_bytes(arena)<=maximum_bytes && json_ctx_rewind(arena);
}
