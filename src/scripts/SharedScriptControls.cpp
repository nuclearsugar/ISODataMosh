#include "SharedScriptControls.h"

namespace iso {
namespace {
#include "SharedScriptCatalog.inc"
static_assert(sizeof(kSharedControls)/sizeof(kSharedControls[0]) == ISO_SHARED_PARAMETER_COUNT);
static_assert(sizeof(kSharedBindings)/sizeof(kSharedBindings[0]) == ISO_SHARED_BINDING_COUNT);
}

const SharedControlSpec* sharedControl(unsigned slot) {
    return slot < ISO_SHARED_PARAMETER_COUNT ? &kSharedControls[slot] : nullptr;
}

unsigned sharedControlCount(int script) {
    return script > 0 && script <= ISO_SHARED_MAX_SCRIPT_ID ? kSharedCounts[script] : 0;
}

const SharedControlBinding* sharedBinding(int script, unsigned ordinal) {
    return ordinal < sharedControlCount(script)
        ? &kSharedBindings[kSharedStarts[script] + ordinal] : nullptr;
}

const SharedControlBinding* sharedBindingForSlot(int script, unsigned slot) {
    for (unsigned ordinal = 0; ordinal < sharedControlCount(script); ++ordinal) {
        const auto* binding = sharedBinding(script, ordinal);
        if (binding->slot == slot) return binding;
    }
    return nullptr;
}

unsigned sharedLegacySlot(int script, SharedField field) {
    for (unsigned ordinal = 0; ordinal < sharedControlCount(script); ++ordinal) {
        const auto* binding = sharedBinding(script, ordinal);
        if (binding->field == field && field != SharedField::Native) return binding->slot;
    }
    return ISO_SHARED_PARAMETER_COUNT;
}
}
