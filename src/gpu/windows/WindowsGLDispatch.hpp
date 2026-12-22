#pragma once
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
#include "FFGLSDK.h"
#include <type_traits>
#include <cstdint>

namespace iso::windows {
// Function addresses and capability flags belong to the current context/thread.
// Neither this loader nor the compute worker initializes GLEW's process globals.
struct GLDispatch {
    void* context = nullptr;
    bool version43 = false;
    std::decay_t<decltype(::glActiveTexture)> ActiveTexture = nullptr;
    std::decay_t<decltype(::glAttachShader)> AttachShader = nullptr;
    std::decay_t<decltype(::glBindBuffer)> BindBuffer = nullptr;
    std::decay_t<decltype(::glBindBufferBase)> BindBufferBase = nullptr;
    std::decay_t<decltype(::glBindBufferRange)> BindBufferRange = nullptr;
    std::decay_t<decltype(::glBindTexture)> BindTexture = nullptr;
    std::decay_t<decltype(::glBufferData)> BufferData = nullptr;
    std::decay_t<decltype(::glBufferSubData)> BufferSubData = nullptr;
    std::decay_t<decltype(::glClearBufferData)> ClearBufferData = nullptr;
    std::decay_t<decltype(::glClientWaitSync)> ClientWaitSync = nullptr;
    std::decay_t<decltype(::glCompileShader)> CompileShader = nullptr;
    std::decay_t<decltype(::glCopyBufferSubData)> CopyBufferSubData = nullptr;
    std::decay_t<decltype(::glCopyImageSubData)> CopyImageSubData = nullptr;
    std::decay_t<decltype(::glCreateProgram)> CreateProgram = nullptr;
    std::decay_t<decltype(::glCreateShader)> CreateShader = nullptr;
    std::decay_t<decltype(::glDeleteBuffers)> DeleteBuffers = nullptr;
    std::decay_t<decltype(::glDeleteProgram)> DeleteProgram = nullptr;
    std::decay_t<decltype(::glDeleteShader)> DeleteShader = nullptr;
    std::decay_t<decltype(::glDeleteSync)> DeleteSync = nullptr;
    std::decay_t<decltype(::glDeleteSamplers)> DeleteSamplers = nullptr;
    std::decay_t<decltype(::glDeleteVertexArrays)> DeleteVertexArrays = nullptr;
    std::decay_t<decltype(::glDeleteTextures)> DeleteTextures = nullptr;
    std::decay_t<decltype(::glDispatchCompute)> DispatchCompute = nullptr;
    std::decay_t<decltype(::glFenceSync)> FenceSync = nullptr;
    std::decay_t<decltype(::glFinish)> Finish = nullptr;
    std::decay_t<decltype(::glFlush)> Flush = nullptr;
    std::decay_t<decltype(::glGenBuffers)> GenBuffers = nullptr;
    std::decay_t<decltype(::glGenTextures)> GenTextures = nullptr;
    std::decay_t<decltype(::glGetBufferParameteri64v)> GetBufferParameteri64v = nullptr;
    std::decay_t<decltype(::glGetBufferSubData)> GetBufferSubData = nullptr;
    std::decay_t<decltype(::glGetError)> GetError = nullptr;
    std::decay_t<decltype(::glGetInteger64i_v)> GetInteger64i_v = nullptr;
    std::decay_t<decltype(::glGetInteger64v)> GetInteger64v = nullptr;
    std::decay_t<decltype(::glGetIntegeri_v)> GetIntegeri_v = nullptr;
    std::decay_t<decltype(::glGetIntegerv)> GetIntegerv = nullptr;
    std::decay_t<decltype(::glObjectLabel)> ObjectLabel = nullptr;
    std::decay_t<decltype(::glGetObjectLabel)> GetObjectLabel = nullptr;
    std::decay_t<decltype(::glGetProgramInfoLog)> GetProgramInfoLog = nullptr;
    std::decay_t<decltype(::glGetProgramiv)> GetProgramiv = nullptr;
    std::decay_t<decltype(::glGetShaderInfoLog)> GetShaderInfoLog = nullptr;
    std::decay_t<decltype(::glGetShaderiv)> GetShaderiv = nullptr;
    std::decay_t<decltype(::glGetString)> GetString = nullptr;
    std::decay_t<decltype(::glGetStringi)> GetStringi = nullptr;
    std::decay_t<decltype(::glGetTexLevelParameteriv)> GetTexLevelParameteriv = nullptr;
    std::decay_t<decltype(::glGetUniformLocation)> GetUniformLocation = nullptr;
    std::decay_t<decltype(::glIsBuffer)> IsBuffer = nullptr;
    std::decay_t<decltype(::glIsTexture)> IsTexture = nullptr;
    std::decay_t<decltype(::glLinkProgram)> LinkProgram = nullptr;
    std::decay_t<decltype(::glMemoryBarrier)> MemoryBarrier = nullptr;
    std::decay_t<decltype(::glShaderSource)> ShaderSource = nullptr;
    std::decay_t<decltype(::glTexImage2D)> TexImage2D = nullptr;
    std::decay_t<decltype(::glTexParameteri)> TexParameteri = nullptr;
    std::decay_t<decltype(::glUniform1d)> Uniform1d = nullptr;
    std::decay_t<decltype(::glUniform1dv)> Uniform1dv = nullptr;
    std::decay_t<decltype(::glUniform1f)> Uniform1f = nullptr;
    std::decay_t<decltype(::glUniform1i)> Uniform1i = nullptr;
    std::decay_t<decltype(::glUniform1ui)> Uniform1ui = nullptr;
    std::decay_t<decltype(::glUniform2d)> Uniform2d = nullptr;
    std::decay_t<decltype(::glUniform2fv)> Uniform2fv = nullptr;
    std::decay_t<decltype(::glUniform2i)> Uniform2i = nullptr;
    std::decay_t<decltype(::glUniform2ui)> Uniform2ui = nullptr;
    std::decay_t<decltype(::glUniform4d)> Uniform4d = nullptr;
    std::decay_t<decltype(::glUniform4dv)> Uniform4dv = nullptr;
    std::decay_t<decltype(::glUniform4iv)> Uniform4iv = nullptr;
    std::decay_t<decltype(::glUseProgram)> UseProgram = nullptr;
    std::decay_t<decltype(::glWaitSync)> WaitSync = nullptr;
    std::decay_t<decltype(::glDeleteBuffers)> DeleteBuffersNative = nullptr;
    std::decay_t<decltype(::glDeleteTextures)> DeleteTexturesNative = nullptr;
    std::decay_t<decltype(::glDeleteProgram)> DeleteProgramNative = nullptr;
    std::decay_t<decltype(::glDeleteShader)> DeleteShaderNative = nullptr;
    std::decay_t<decltype(::glDeleteSamplers)> DeleteSamplersNative = nullptr;
    std::decay_t<decltype(::glDeleteVertexArrays)> DeleteVertexArraysNative = nullptr;
    std::decay_t<decltype(::glCompileShader)> CompileShaderNative = nullptr;
    std::decay_t<decltype(::glLinkProgram)> LinkProgramNative = nullptr;
};
GLDispatch& computeDispatch() noexcept;
void* resolveComputeFunction(const char* name) noexcept;
using TraceSink = void (*)(void* user, const char* operation, unsigned object, double seconds,
                           const char* label, const char* infoLog, bool failed);
void setTraceSink(TraceSink sink, void* user, bool includeTimings=false) noexcept;
void forgetComputeDispatch() noexcept;
// Only for an owned context that cannot be rebound after device/context loss.
// CPU containers are destroyed normally; GL deletes are suppressed on this
// thread. Shared driver objects may remain until the share group is destroyed.
class LostContextCleanup final {
public:
    LostContextCleanup() noexcept;
    ~LostContextCleanup();
    LostContextCleanup(const LostContextCleanup&) = delete;
    LostContextCleanup& operator=(const LostContextCleanup&) = delete;
private:
    bool previous_ = false;
};
std::uint64_t suppressedDeletesForTest() noexcept;
} // namespace iso::windows
#endif
