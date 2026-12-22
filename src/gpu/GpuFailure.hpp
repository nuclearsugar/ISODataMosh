// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <string>
#include <stdexcept>
#include <string_view>

namespace iso {
// Internal diagnostic only. The engine routing decision remains GpuSupport::Failed.
enum class GpuFailure : unsigned { Unknown, Memory, Shader, Initialization, Processing, Transfer };
inline const char* gpuFailureLabel(GpuFailure reason) noexcept {
    switch(reason) {
    case GpuFailure::Memory: return "Fallback to CPU: GPU memory error";
    case GpuFailure::Shader: return "Fallback to CPU: Shader error";
    case GpuFailure::Initialization: return "Fallback to CPU: GPU initialization failed";
    case GpuFailure::Processing: return "Fallback to CPU: GPU processing failed";
    case GpuFailure::Transfer: return "Fallback to CPU: Frame transfer failed";
    default: return "Fallback to CPU: GPU error (see log)";
    }
}
struct GpuFault final : std::runtime_error {
    GpuFailure reason;
    GpuFault(GpuFailure cause, const std::string& message) : std::runtime_error(message), reason(cause) {}
};

// Legacy codec and motion APIs flatten exceptions to strings. Recognize only
// explicit in-tree diagnostics, never arbitrary vendor keywords or host OOM.
inline GpuFailure codecFailure(std::string_view message, GpuFailure stage) noexcept {
    using G=GpuFailure;
    for(auto prefix:{"shader compilation failed: ", "program link failed: ",
                     "GPU motion shader: ", "GPU motion program: ", "GPU Looper shader: ",
                     "GPU Looper program: ", "Missing embedded shader ", "Missing active shader uniform ",
                     "unknown embedded shader ", "cannot allocate shader ", "cannot allocate program ",
                     "Cannot create common GPU motion shader", "Cannot create common GPU motion program",
                     "Cannot create GPU Looper shader", "Cannot create GPU Looper program"})
        if(message.find(prefix)==0)return G::Shader;
    if(message.find(" shader compile failed: ")!=message.npos ||
       message.find(" shader link failed: ")!=message.npos)return G::Shader;
    for(auto detail:{"GPU buffer allocation failed","GPU output texture allocation failed",
                     "GPU refresh allocation failed","GPU refresh storage allocation failed",
                     "GPU replay descriptor allocation failed","Metal buffer allocation failed",
                     "Metal texture allocation failed","Cannot allocate Metal upload staging",
                     "Cannot allocate Metal control readback","buffer allocation returned zero",
                     "texture allocation returned zero","Cannot allocate GPU Mod fields",
                     "Cannot allocate GPU Mod schedule state","Cannot allocate common GPU motion buffers",
                     "Cannot allocate common GPU motion storage","Incomplete common GPU motion storage",
                     "Cannot allocate GPU Looper buffer","Incomplete GPU Looper allocation",
                     "Cannot allocate GPU Looper state"})
        if(message==detail)return G::Memory;
    for(std::string_view suffix:{": OpenGL error 0x505",": OpenGL error 1285"})
        if(message.size()>=suffix.size() && message.substr(message.size()-suffix.size())==suffix)return G::Memory;
    return stage;
}
}
