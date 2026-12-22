#pragma once
#include "SharedScriptCounts.h"

namespace iso {
enum class SharedField : unsigned {
    Length, Amount, Threshold, Percent, Feedback, Direction, Native
};

struct SharedControlSpec {
    const char* registeredName;
    float minimum, maximum, initial;
    bool integer;
    unsigned optionCount;
    const char* const* options;
    bool reused; // Multiple Mods address this registered slot.
};

struct SharedControlBinding {
    int script;
    unsigned slot;
    SharedField field;
    int nativeIndex; // Zero-based native control index, or -1 for legacy controls.
    const char* name;
    const char* unit;
    const char* const* options;
    float initial; // This Mod's own factory value in host units.
};

const SharedControlSpec* sharedControl(unsigned slot);
const SharedControlBinding* sharedBinding(int script, unsigned ordinal);
unsigned sharedControlCount(int script);
const SharedControlBinding* sharedBindingForSlot(int script, unsigned slot);
unsigned sharedLegacySlot(int script, SharedField field);
}
