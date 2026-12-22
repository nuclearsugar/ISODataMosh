#pragma once
#include "ScriptRuntime.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { ISO_NATIVE_CONTROL_LIMIT = 12, ISO_NATIVE_SCRIPT_COUNT = 91 };
typedef struct IsoNativeControl {
    const char *name, *registered_name, *unit;
    double minimum, maximum, initial;
    int integer, option_count;
    const char *const *options;
} IsoNativeControl;
typedef struct IsoNativeDefinition {
    IsoScriptInfo info;
    int idea, stateful, first_parameter, parameter_count;
    const IsoNativeControl *parameters;
    const char *notes;
} IsoNativeDefinition;
typedef struct IsoNativeScripts IsoNativeScripts;

const IsoNativeDefinition *iso_native_definition(int id);
const IsoNativeDefinition *iso_native_definition_at(int index);
const IsoNativeControl *iso_native_control(int index, const IsoNativeDefinition **owner);
IsoNativeScripts *iso_native_create(int id, uint32_t seed);
void iso_native_destroy(IsoNativeScripts *runtime);
int iso_native_edit(IsoNativeScripts *runtime, AVFrame *frame,
                    const IsoScriptControls *controls, int apply, int triggered,
                    uint64_t *changed, char *error, size_t error_size);

#ifdef __cplusplus
}
#endif
