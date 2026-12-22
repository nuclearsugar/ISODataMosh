/* SPDX-License-Identifier: LGPL-2.1-or-later
 * Optional read-only delivery diagnostics, separate from FFGL controls and the
 * scheduler ABI. Call on a live instance's context thread after processing.
 * Values describe the last delivered GPU frame, never a merely prepared Mod.
 * This query performs no GPU reads, waits, compilation or control mutations.
 */
#ifndef ISO_GPU_MOD_DIAGNOSTICS_H
#define ISO_GPU_MOD_DIAGNOSTICS_H
#include "ISOGpuDiagnostics.h"
#ifdef __cplusplus
extern "C" {
#endif

enum { ISO_GPU_MOD_DIAGNOSTICS_ABI_VERSION = 1 };
typedef struct ISOGpuModInfo {
    uint32_t struct_size;
    uint32_t abi_version;
    uint32_t pending_mask;
    uint32_t failed_mask;
    uint64_t frame_id;
    int32_t applied_ids[3];
    int32_t requested_ids[3];
    uint64_t applied_serials[3];
    uint64_t request_serials[3];
    uint64_t revisions[3];
    uint32_t seeds[3];
    uint32_t reserved;
} ISOGpuModInfo;
typedef int32_t (*ISODataMoshGetGpuModInfoFn)(void* instance,ISOGpuModInfo* output);

#ifdef __cplusplus
}
static_assert(sizeof(ISOGpuModInfo)==136,"GPU Mod diagnostics ABI layout");
#endif
#endif
