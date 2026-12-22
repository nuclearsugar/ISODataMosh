/* SPDX-License-Identifier: LGPL-2.1-or-later
 * Optional read-only diagnostics ABI, separate from the FFGL control contract.
 * Call on the live instance's OpenGL/context thread, after processing returns.
 * A CPU-only query never waits or reads GPU data. READ_GUARD explicitly permits
 * a four-byte scalar readback; do not include this query in render timing.
 */
#ifndef ISO_GPU_DIAGNOSTICS_H
#define ISO_GPU_DIAGNOSTICS_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { ISO_GPU_DIAGNOSTICS_ABI_VERSION = 1 };
enum { ISO_GPU_DIAGNOSTICS_READ_GUARD = 1u };
enum ISOGpuDiagnosticsStatus {
    ISO_GPU_DIAGNOSTICS_OK = 0,
    ISO_GPU_DIAGNOSTICS_INVALID_ARGUMENT = 1,
    ISO_GPU_DIAGNOSTICS_NO_FRAME = 2,
    ISO_GPU_DIAGNOSTICS_READBACK_FAILED = 3
};
enum ISOGpuSchedule {
    ISO_GPU_SCHEDULE_NONE = 0,
    ISO_GPU_SCHEDULE_INTRA = 1,
    ISO_GPU_SCHEDULE_RASTER = 2,
    ISO_GPU_SCHEDULE_WAVEFRONT = 3,
    ISO_GPU_SCHEDULE_INDEPENDENT_GUARDED = 4,
    ISO_GPU_SCHEDULE_INDEPENDENT = 5
};
enum ISOGpuGuardFlag {
    ISO_GPU_GUARD_PRIOR_CACHE = 1u,
    ISO_GPU_GUARD_CURRENT_COORDINATE = 2u
};

typedef struct ISOGpuSchedulerInfo {
    uint32_t struct_size;
    uint32_t abi_version;
    int32_t codec;                /* 0 MPEG-4 Part 2, 1 MPEG-2 */
    int32_t submitted_schedule;   /* ISOGpuSchedule, before optional GPU repair */
    uint32_t lanes;               /* Cooperative threads per search workgroup */
    uint32_t search_workgroups;   /* Actual submitted groups, including padding */
    uint32_t dispatches;          /* EPZS state/search/resolve/finalize calls */
    uint32_t intra;
    uint64_t frame_id;            /* Completed engine frame, beginning at 1 */
    uint32_t guard_known;         /* 0: actual repair has not been queried */
    uint32_t guard_flags;         /* ISOGpuGuardFlag bits, only if guard_known */
    uint32_t repaired;            /* 1: exact raster repair actually executed */
    uint32_t reserved;            /* Must be zero */
} ISOGpuSchedulerInfo;

/* Opt-in Mac test host query. Existing v1 calls and the four exports stay
 * unchanged. Set scheduler.struct_size to sizeof(ISOMetalDelivery) and
 * pass &record.scheduler. Command offsets use the Metal frame-start clock.
 * All data are instance-local. No GPU readbacks or waits in this query. */
enum { ISO_GPU_DELIVERY = 2u, ISO_METAL_MAX_COMMANDS = 8 };
typedef struct ISOMetalCommand {
    uint64_t serial;
    double commit, committed, scheduled, completed, gpu_start, gpu_end;
} ISOMetalCommand;
typedef struct ISOMetalDelivery {
    ISOGpuSchedulerInfo scheduler;
    uint64_t epoch, serial, device_id, tracked_bytes, device_bytes;
    uint32_t width,height,retiring,wet,buffers,textures,dispatches,command_count;
    double input_blit,gl_wait,encode,output_copy,rebind,output_blit,draw;
    ISOMetalCommand commands[ISO_METAL_MAX_COMMANDS];
} ISOMetalDelivery;

/* Optional Mac delivery timing. Callback indices reference the submitted
 * image, even on a repeat. No waits. The original delivery ABI is unchanged. */
enum { ISO_GPU_FRAME_TIMING = 4u };
typedef struct ISOMetalFrameTiming {
    ISOMetalDelivery delivery;
    uint64_t callback, source_callback, captures;
    uint32_t asynchronous, in_flight, staged, reserved;
} ISOMetalFrameTiming;
/* A separate read-only, host-context-only query. Set scheduler.struct_size to
   sizeof(ISOPresentationInfo), scheduler.abi_version and presentation_version
   to 1. wet_texture is borrowed until the next call, for untimed validation. */
enum { ISO_GPU_PRESENTATION = 8u, ISO_PRESENTATION_VERSION = 1u, ISO_MAX_HISTORY = 16 };
enum { ISO_DRAW_NONE, ISO_DRAW_FRESH, ISO_DRAW_HELD, ISO_DRAW_DRY, ISO_DRAW_BYPASS };
enum { ISO_ROUTE_CPU, ISO_ROUTE_METAL, ISO_ROUTE_WINDOWS, ISO_ROUTE_GL };
enum { ISO_REJECT_NONE, ISO_REJECT_TOKEN, ISO_REJECT_REVERSE, ISO_REJECT_OBSOLETE,
       ISO_REJECT_UPLOAD, ISO_REJECT_NO_SLOT };
typedef struct ISOPresentationInfo {
    ISOGpuSchedulerInfo scheduler;
    uint32_t presentation_version, route, capacity, kind;
    uint64_t stream, source, serial, revision, reset, trigger, visible, processed,
             sampled_source, sampled_alpha, requested_dry, selected_dry, generation,
             evicted, submitted_source, candidate, processed_reset, history_bytes, scratch_bytes;
    uint64_t pins[ISO_MAX_HISTORY]; /* distinct IDs protected at reservation, zero padded */
    uint32_t pin_count, available, slot, format, width, height, wet_texture, wet_width, wet_height,
             copy_attempt, write_denied, capture_opportunity, capture_denied, miss, rejection,
             fresh, fallback, retiring, fences, dropped, mode, alpha, blend, degraded, injected;
    double fade, input_time, submit_time, completion_time, acceptance_time, copy_ms;
} ISOPresentationInfo;

typedef int32_t (*ISODataMoshGetGpuSchedulerInfoFn)(
    void* instance, ISOGpuSchedulerInfo* output, uint32_t flags);

#ifdef __cplusplus
}
static_assert(sizeof(ISOGpuSchedulerInfo) == 56, "GPU diagnostics ABI layout");
#endif
#endif
