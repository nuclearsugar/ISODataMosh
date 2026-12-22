// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include "mp4gpu.h"

// Private, statically linked FFGL integration. The standalone ABI, public
// control/frame layouts and codec-owned output contract are unchanged.
// The opaque/full specialization is for the FFGL wrapper's finite RGBA8
// capture input. Generic floating/NaN texture semantics remain on public create.
extern "C" {
// Compiled path bits for the benchmark, queried outside measured frames.
// Bit 0 = tiled reconstruction, bit 1 = guarded residual reuse.
unsigned mp4gpu_windows_kernels(const mp4gpu_context*);
// Only for the internal vector-only editor. Pair both function and instance.
void mp4gpu_trust_vector_editor(mp4gpu_context*,mp4gpu_motion_callback,void*);
mp4gpu_context* mp4gpu_create_production(const mp4gpu_config* config,
                                        char* error, size_t error_size);

// Borrow a level-zero RGBA8 destination for this call only. Zero uses the
// codec-owned output. The caller retains allocation and lifetime ownership,
// and must not reuse a borrowed destination until its consumers have finished.
// mp4gpu_present() continues to refer only to the standalone owned output.
// With presentOutput=false, only a production context is accepted: codec state
// still advances, final conversion is omitted, and the returned texture is zero.
int mp4gpu_process_to_texture(mp4gpu_context* context, const mp4gpu_input* input,
                             const mp4gpu_controls* controls, mp4gpu_frame* frame,
                             uint32_t destination, bool presentOutput = true);
}
