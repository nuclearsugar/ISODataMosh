#pragma once
#include <cstring>

namespace iso {
// Both backends use the same request policy. Each retains its own resource
// validation and must fall back to the reference shader on setup failure.
enum class RefreshVariant { Parallel, Reference, Invalid };
inline RefreshVariant refreshVariantRequest(const char* value) noexcept {
    if (!value || !std::strcmp(value, "parallel")) return RefreshVariant::Parallel;
    if (!std::strcmp(value, "reference")) return RefreshVariant::Reference;
    return RefreshVariant::Invalid;
}
} // namespace iso
