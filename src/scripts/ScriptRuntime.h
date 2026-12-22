#pragma once
#include <stddef.h>
#include <stdint.h>
#include "ScriptControls.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AVFrame AVFrame;
typedef struct IsoScriptRuntime IsoScriptRuntime;

typedef enum IsoScriptKind {
    ISO_SCRIPT_MOTION = 1
} IsoScriptKind;

typedef struct IsoScriptInfo {
    int id;                       /* Stable legacy IDs; native IDs are 100 + worksheet idea. */
    const char *path;              /* Exact upstream repository path. */
    const char *name;              /* Short host label, qualified by group. */
    const char *group;
    IsoScriptKind kind;
    const char *feature;           /* mv. */
    uint32_t controls;             /* ISO_CTL_* visibility mask. */
} IsoScriptInfo;

/* Catalog data and embedded original sources have no runtime file dependency. */
/* Saved numeric IDs are sparse. Use iso_script_info() to test availability. */
enum { ISO_SCRIPT_MAX_ID = 243 };
int iso_script_count(void);
const IsoScriptInfo *iso_script_info(int id);

enum { ISO_SCRIPT_OUT_OF_MEMORY = -2, ISO_SCRIPT_EXCEPTION = -3 };
/* Retain the cause across helpers that normalize failures to -1. */
int iso_script_failure(const IsoScriptRuntime *runtime);
IsoScriptRuntime *iso_script_create(void);
void iso_script_destroy(IsoScriptRuntime *runtime);
/* Reset reloads the selected source and clears all script-owned temporal state.
 */
int iso_script_reset(IsoScriptRuntime *runtime, int id, uint32_t seed,
                     char *error, size_t error_size);
int iso_script_update(IsoScriptRuntime *runtime, const IsoScriptControls *controls,
                      char *error, size_t error_size);
/* Select an independent automatic burst sequence at the next reset. */
void iso_script_set_burst_stream(IsoScriptRuntime *runtime, unsigned index);
void iso_script_set_options(IsoScriptRuntime *runtime, int detailed_diagnostics,
                             int reuse_feature_arenas);
/* Diagnostic/reference selection for Average only; applies on the next reset.
 * Enabled by default. Zero retains the unmodified embedded JavaScript runner.
 * There is no host parameter, preset or catalog change. */
void iso_script_set_native_average(IsoScriptRuntime *runtime, int enabled);

/* Calls return 0 on success and a negative value with a bounded error message
 * on failure. A faulted runtime requires reset before it can execute again.
 * The frame call updates owned FFedit JSON while preserving AVFrame pixels. */
/* Interpolate coded motion from a completed bay chain into its original input. */
int iso_script_mix_chain(AVFrame *dry, const AVFrame *wet, double fraction);
int iso_script_needs_frame(const IsoScriptRuntime *runtime);
int iso_script_edit_bay_frame(IsoScriptRuntime *runtime, AVFrame *frame, const char *codec,
                              int has_next, uint64_t *changed_values, char *error, size_t error_size);
int iso_script_edit_frame(IsoScriptRuntime *runtime, AVFrame *frame,
                          const char *codec, uint64_t *changed_values,
                          char *error, size_t error_size);

#ifdef __cplusplus
}
#endif
