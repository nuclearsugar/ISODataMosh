/* SPDX-License-Identifier: LGPL-2.1-or-later
 * Standalone texture-to-texture OpenGL 4.3 host. This is not an FFGL plugin.
 * No OpenGL headers, FFGL SDK, or C++ runtime types cross this C ABI.
 */
#ifndef MP4GPU_H
#define MP4GPU_H
#include <stdint.h>
#include <stddef.h>

#if defined(MP4GPU_STATIC)
# define MP4GPU_API
#elif defined(_WIN32)
# if defined(MP4GPU_BUILD)
#  define MP4GPU_API __declspec(dllexport)
# else
#  define MP4GPU_API __declspec(dllimport)
# endif
#else
# define MP4GPU_API __attribute__((visibility("default")))
#endif
#ifdef __cplusplus
extern "C" {
#endif

typedef struct mp4gpu_context mp4gpu_context;
typedef void* (*mp4gpu_proc_resolver)(const char* name, void* user);
/* Private ISO integration ABI. ABI 7 adds selectable EPZS lane width and a
 * read-only scheduler diagnostic query. Recompile users; this is not a
 * binary-compatible replacement for earlier private or standalone lab ABIs.
 */
enum { MP4GPU_ABI_VERSION = 7 };
enum mp4gpu_replay_mode {
    MP4GPU_REPLAY_LIVE=0, MP4GPU_REPLAY_CAPTURE=1,
    MP4GPU_REPLAY_REPLAY=2, MP4GPU_REPLAY_CLEAR=3
};
enum mp4gpu_status {
    MP4GPU_OK = 0,
    MP4GPU_INVALID_ARGUMENT = 1,
    MP4GPU_UNSUPPORTED = 2,
    MP4GPU_FAILURE = 3
};

typedef struct mp4gpu_config {
    uint32_t struct_size;
    uint32_t abi_version;
    int32_t width;
    int32_t height;
    const char* shader_directory; /* retained field; shaders are embedded, ignored */
    mp4gpu_proc_resolver get_proc_address; /* NULL: platform GL loader */
    void* resolver_user;
    int32_t native_fdct;          /* 0 scalar lab, 1 exact native x86 SSE2 profile */
    int32_t native_idct;          /* 0 scalar lab, 1 native SSE2/AVX saturating IDCT */
    int32_t native_sad;           /* 0 scalar lab, 1 native non-bitexact diagonal SAD */
    int32_t native_quantizer;     /* 0 scalar reciprocal, 1 native 16-bit reciprocal */
    int32_t native_mc;            /* 0 scalar lab, 1 native no-rounding x2/y2 prediction */
    int32_t epzs_lanes;           /* 0/default or 32: production width; 64: benchmark alternative */
} mp4gpu_config;

typedef struct mp4gpu_input {
    uint32_t struct_size;
    uint32_t texture;             /* existing GL_TEXTURE_2D, normalized RGB(A) */
    int32_t width;                /* logical, valid source pixel dimensions */
    int32_t height;
    int32_t hardware_width;       /* 0: query texture level zero */
    int32_t hardware_height;
    float max_u;                 /* 0: width / hardware_width */
    float max_v;                 /* 0: height / hardware_height */
    int32_t premultiplied;
    int32_t flip_y;
} mp4gpu_input;

/* Borrowed GPU resources at the edited-motion boundary. The clean encoder
 * reference has already been reconstructed. records_buffer is read-only for
 * this callback: 416 int32/MB, 32 metadata + six 64-value coefficient blocks.
 * vectors_buffer is editable: 8 int32/MB (four x/y pairs; P16x16 uses pair 0).
 * See RECORD_LAYOUT.md. Resources are valid only during the callback.
 */
typedef struct mp4gpu_motion_frame {
    uint32_t struct_size;
    uint32_t records_buffer;
    uint32_t vectors_buffer;
    int32_t width;
    int32_t height;
    int32_t coded_width;
    int32_t coded_height;
    int32_t mb_width;
    int32_t macroblocks;
    int32_t intra;
    int32_t f_code;
    int32_t no_rounding;
    uint64_t frame_id;
} mp4gpu_motion_frame;

/* GPU command submission only: no readback, maps, CPU codec or waits. The
 * callback must not throw, delete resources, mutate records, or retain IDs.
 * State outside this backend's documented touched-state set must be restored
 * by the callback. The backend barriers and rebinds its resources afterward.
 */
typedef void (*mp4gpu_motion_callback)(void* user,
                                      const mp4gpu_motion_frame* frame);
// Source YUV is read-only, padded planar int32 4:2:0. Submit GPU analysis before
// native motion search; no CPU frame-data transfer is allowed in this callback.
typedef void (*mp4gpu_source_callback)(void* user,uint32_t source_yuv,
                                      int32_t coded_width,int32_t coded_height);

/* Optional GPU-only decoder-feedback edit. Runs once after all edited
 * reconstruction passes and before presentation. source_yuv and records_buffer
 * are read-only; decoded_yuv is writable and becomes the next mosh reference.
 * The existing controls struct/ABI remains unchanged by this additive hook.
 */
typedef void (*mp4gpu_feedback_callback)(void* user,uint32_t source_yuv,
    uint32_t decoded_yuv,uint32_t records_buffer,int32_t coded_width,int32_t coded_height);

typedef struct mp4gpu_controls {
    uint32_t struct_size;
    int32_t qscale;               /* 1..31 */
    int32_t f_code;               /* 1..7, half-pixel MV range */
    int32_t search_mode;          /* 0 zero, 1 exhaustive, 2 fixed, 3 hierarchy, 4 EPZS */
    int32_t search_radius;        /* 0..16 full pixels */
    int32_t half_pixel;
    int32_t fixed_mv[2];          /* half-luma-pixel units */
    int32_t refresh;              /* forces intra; first frame always intra */
    int32_t no_rounding;          /* -1 automatic, 0 or 1 override */
    int32_t affine[4];            /* integer matrix (a,b,c,d) */
    int32_t offset[2];            /* integer half-pixel MV offsets */
    float residual_amount;       /* 0..3 */
    float luma_residual;          /* 0..3 */
    float color_residual;         /* 0..3 */
    float ac_gain;               /* 0..4; intra and inter AC */
    int32_t passes;               /* 1..4 mosh feedback reconstructions */
    float mosh_amount;            /* 0..1 display mix */
    int32_t source_alpha;         /* preserve current source alpha */
    int32_t me_range;             /* EPZS half-pixel range 0..4096; 0 is native default */
    int32_t epzs_schedule;        /* 0 guarded ISO / bounded stock parallel, 1 exact raster */
    int32_t epzs_predictors;      /* 0 stock FFglitch, 1 ISO all-inter callback */
    mp4gpu_motion_callback motion_callback; /* NULL: unchanged lab behavior */
    void* motion_user;
    mp4gpu_source_callback source_callback;
    void* source_user;
    // ISO source-analysis header (64 bytes) plus one int32 per macroblock.
    // See GpuRefreshAnalysis.hpp. Zero retains the supplied lab behavior.
    uint32_t iso_control_buffer;
    // Snapshot raw quantized records + POST-callback imported vectors on P.
    // Replay uses current coefficient controls and passes, while clean source
    // encoding/motion callbacks continue. No seed: capture the first P picture.
    // I pictures and explicit CLEAR invalidate the snapshot; LIVE preserves it.
    int32_t replay_mode;
} mp4gpu_controls;

typedef struct mp4gpu_frame {
    uint32_t struct_size;
    uint32_t texture;             /* owned RGBA8 texture; borrow until destroy */
    int32_t width;
    int32_t height;
    uint64_t frame_id;
    int32_t intra;
    int32_t no_rounding;
    int32_t passes;
    int32_t replayed;
    int32_t replay_valid;
} mp4gpu_frame;

/* Submitted EPZS schedule. Actual mode4 repair is resolved entirely on GPU.
 * The query itself performs no GL operation/readback and adds no waits.
 * guard_buffer is borrowed until the next process/reset/destroy; explicit
 * diagnostic tools may read its four-byte word after normal render completion.
 * Mode4 guard bits:1 unsafe persistent-cache provenance,2 current coordinate
 * outside the no-alias envelope. Zero means accepted independent search;
 * nonzero means exact raster repair executed before final publication.
 * dispatches counts EPZS setup/search/resolve/finalize calls, not other kernels.
 * search_workgroups is the number actually dispatched for the search phase(s),
 * including inactive grid groups in stock wavefronts, excluding setup/finalize.
 */
enum mp4gpu_scheduler_mode {
    MP4GPU_SCHEDULER_NONE=0, MP4GPU_SCHEDULER_INTRA=1,
    MP4GPU_SCHEDULER_RASTER=2, MP4GPU_SCHEDULER_WAVEFRONT=3,
    MP4GPU_SCHEDULER_INDEPENDENT_GUARDED=4, MP4GPU_SCHEDULER_INDEPENDENT=5
};
typedef struct mp4gpu_scheduler_info {
    uint32_t struct_size;
    int32_t mode;
    int32_t lanes;
    int32_t search_workgroups;
    int32_t dispatches;
    int32_t intra;
    uint64_t frame_id;
    uint32_t guard_buffer;
    uint64_t guard_byte_offset;
} mp4gpu_scheduler_info;

MP4GPU_API uint32_t mp4gpu_abi_version(void);
MP4GPU_API void mp4gpu_default_config(mp4gpu_config* config);
MP4GPU_API void mp4gpu_default_input(mp4gpu_input* input);
MP4GPU_API void mp4gpu_default_controls(mp4gpu_controls* controls);

/* All GL operations require the same current context, on its owning thread.
 * Creation compiles the shipped GLSL files and allocates GPU resources. It does
 * not create a window/context. Failure returns NULL and a bounded error string.
 * Errors never escape as C++ exceptions across this ABI.
 */
MP4GPU_API mp4gpu_context* mp4gpu_create(const mp4gpu_config* config,
                                         char* error, size_t error_size);
MP4GPU_API int mp4gpu_process(mp4gpu_context* context, const mp4gpu_input* input,
                              const mp4gpu_controls* controls, mp4gpu_frame* frame);
MP4GPU_API int mp4gpu_set_feedback_callback(mp4gpu_context* context,
    mp4gpu_feedback_callback callback,void* user);

/* Draw the latest output into an existing complete, single-color-output FBO.
 * Draw buffer zero must be active; higher draw buffers must be GL_NONE. FBO zero is legal
 * when the context has a default framebuffer. No framebuffer attachments or
 * draw-buffer selection are changed. Host viewport is restored afterward.
 * Alpha is already premultiplied; this draw replaces target pixels.
 */
MP4GPU_API int mp4gpu_present(mp4gpu_context* context, uint32_t framebuffer,
                              int32_t x, int32_t y, int32_t width, int32_t height,
                              int32_t flip_y);
MP4GPU_API int mp4gpu_reset(mp4gpu_context* context);
MP4GPU_API void mp4gpu_destroy(mp4gpu_context* context);
MP4GPU_API const char* mp4gpu_last_error(const mp4gpu_context* context);
MP4GPU_API const char* mp4gpu_renderer(const mp4gpu_context* context);
MP4GPU_API uint64_t mp4gpu_allocated_bytes(const mp4gpu_context* context);
MP4GPU_API int mp4gpu_get_scheduler_info(mp4gpu_context* context,
                                        mp4gpu_scheduler_info* info);

/* process/present/reset preserve the GL bindings and render state they touch.
 * EPZS is the default search mode. Entering EPZS or changing its me_range,
 * half_pixel, or epzs_predictors starts an intra frame and a new motion epoch.
 * In ISO predictor mode a quantizer change also starts a new codec epoch,
 * matching the plugin's codec-detail change. Stock quantizer, f_code, and
 * scheduling changes preserve motion history. A refresh
 * frame clears temporal vectors while retaining the native penalty f_code.
 * No texture/buffer readback, map, CPU codec, glFinish, or CPU wait occurs in
 * these calls. Validation tests may read results outside this API.
 * Do not use a returned texture after destroy, delete it, or feed it back as
 * input. Separate instances own separate clean and mosh histories.
 */
#ifdef __cplusplus
}
#endif
#endif
