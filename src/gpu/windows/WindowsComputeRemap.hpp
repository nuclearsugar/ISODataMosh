// Maintained private map; check_dispatch.py verifies production GL call coverage.
// Only included in compute translation units.
#pragma once
#include "WindowsGLDispatch.hpp"
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
#undef glActiveTexture
#define glActiveTexture (::iso::windows::computeDispatch().ActiveTexture)
#undef glAttachShader
#define glAttachShader (::iso::windows::computeDispatch().AttachShader)
#undef glBindBuffer
#define glBindBuffer (::iso::windows::computeDispatch().BindBuffer)
#undef glBindBufferBase
#define glBindBufferBase (::iso::windows::computeDispatch().BindBufferBase)
#undef glBindBufferRange
#define glBindBufferRange (::iso::windows::computeDispatch().BindBufferRange)
#undef glBindTexture
#define glBindTexture (::iso::windows::computeDispatch().BindTexture)
#undef glBufferData
#define glBufferData (::iso::windows::computeDispatch().BufferData)
#undef glBufferSubData
#define glBufferSubData (::iso::windows::computeDispatch().BufferSubData)
#undef glClearBufferData
#define glClearBufferData (::iso::windows::computeDispatch().ClearBufferData)
#undef glClientWaitSync
#define glClientWaitSync (::iso::windows::computeDispatch().ClientWaitSync)
#undef glCompileShader
#define glCompileShader (::iso::windows::computeDispatch().CompileShader)
#undef glCopyBufferSubData
#define glCopyBufferSubData (::iso::windows::computeDispatch().CopyBufferSubData)
#undef glCopyImageSubData
#define glCopyImageSubData (::iso::windows::computeDispatch().CopyImageSubData)
#undef glCreateProgram
#define glCreateProgram (::iso::windows::computeDispatch().CreateProgram)
#undef glCreateShader
#define glCreateShader (::iso::windows::computeDispatch().CreateShader)
#undef glDeleteBuffers
#define glDeleteBuffers (::iso::windows::computeDispatch().DeleteBuffers)
#undef glDeleteProgram
#define glDeleteProgram (::iso::windows::computeDispatch().DeleteProgram)
#undef glDeleteShader
#define glDeleteShader (::iso::windows::computeDispatch().DeleteShader)
#undef glDeleteSync
#define glDeleteSync (::iso::windows::computeDispatch().DeleteSync)
#undef glDeleteTextures
#define glDeleteTextures (::iso::windows::computeDispatch().DeleteTextures)
#undef glDispatchCompute
#define glDispatchCompute (::iso::windows::computeDispatch().DispatchCompute)
#undef glFenceSync
#define glFenceSync (::iso::windows::computeDispatch().FenceSync)
#undef glFinish
#define glFinish (::iso::windows::computeDispatch().Finish)
#undef glFlush
#define glFlush (::iso::windows::computeDispatch().Flush)
#undef glGenBuffers
#define glGenBuffers (::iso::windows::computeDispatch().GenBuffers)
#undef glGenTextures
#define glGenTextures (::iso::windows::computeDispatch().GenTextures)
#undef glGetBufferParameteri64v
#define glGetBufferParameteri64v (::iso::windows::computeDispatch().GetBufferParameteri64v)
#undef glGetBufferSubData
#define glGetBufferSubData (::iso::windows::computeDispatch().GetBufferSubData)
#undef glGetError
#define glGetError (::iso::windows::computeDispatch().GetError)
#undef glGetInteger64i_v
#define glGetInteger64i_v (::iso::windows::computeDispatch().GetInteger64i_v)
#undef glGetInteger64v
#define glGetInteger64v (::iso::windows::computeDispatch().GetInteger64v)
#undef glGetIntegeri_v
#define glGetIntegeri_v (::iso::windows::computeDispatch().GetIntegeri_v)
#undef glGetIntegerv
#define glGetIntegerv (::iso::windows::computeDispatch().GetIntegerv)
#undef glGetProgramInfoLog
#define glGetProgramInfoLog (::iso::windows::computeDispatch().GetProgramInfoLog)
#undef glGetProgramiv
#define glGetProgramiv (::iso::windows::computeDispatch().GetProgramiv)
#undef glGetShaderInfoLog
#define glGetShaderInfoLog (::iso::windows::computeDispatch().GetShaderInfoLog)
#undef glGetShaderiv
#define glGetShaderiv (::iso::windows::computeDispatch().GetShaderiv)
#undef glGetString
#define glGetString (::iso::windows::computeDispatch().GetString)
#undef glGetStringi
#define glGetStringi (::iso::windows::computeDispatch().GetStringi)
#undef glGetTexLevelParameteriv
#define glGetTexLevelParameteriv (::iso::windows::computeDispatch().GetTexLevelParameteriv)
#undef glGetUniformLocation
#define glGetUniformLocation (::iso::windows::computeDispatch().GetUniformLocation)
#undef glIsBuffer
#define glIsBuffer (::iso::windows::computeDispatch().IsBuffer)
#undef glIsTexture
#define glIsTexture (::iso::windows::computeDispatch().IsTexture)
#undef glLinkProgram
#define glLinkProgram (::iso::windows::computeDispatch().LinkProgram)
#undef glMemoryBarrier
#define glMemoryBarrier (::iso::windows::computeDispatch().MemoryBarrier)
#undef glShaderSource
#define glShaderSource (::iso::windows::computeDispatch().ShaderSource)
#undef glTexImage2D
#define glTexImage2D (::iso::windows::computeDispatch().TexImage2D)
#undef glTexParameteri
#define glTexParameteri (::iso::windows::computeDispatch().TexParameteri)
#undef glUniform1d
#define glUniform1d (::iso::windows::computeDispatch().Uniform1d)
#undef glUniform1dv
#define glUniform1dv (::iso::windows::computeDispatch().Uniform1dv)
#undef glUniform1f
#define glUniform1f (::iso::windows::computeDispatch().Uniform1f)
#undef glUniform1i
#define glUniform1i (::iso::windows::computeDispatch().Uniform1i)
#undef glUniform1ui
#define glUniform1ui (::iso::windows::computeDispatch().Uniform1ui)
#undef glUniform2d
#define glUniform2d (::iso::windows::computeDispatch().Uniform2d)
#undef glUniform2fv
#define glUniform2fv (::iso::windows::computeDispatch().Uniform2fv)
#undef glUniform2i
#define glUniform2i (::iso::windows::computeDispatch().Uniform2i)
#undef glUniform2ui
#define glUniform2ui (::iso::windows::computeDispatch().Uniform2ui)
#undef glUniform4d
#define glUniform4d (::iso::windows::computeDispatch().Uniform4d)
#undef glUniform4dv
#define glUniform4dv (::iso::windows::computeDispatch().Uniform4dv)
#undef glUniform4iv
#define glUniform4iv (::iso::windows::computeDispatch().Uniform4iv)
#undef glUseProgram
#define glUseProgram (::iso::windows::computeDispatch().UseProgram)
#undef glWaitSync
#define glWaitSync (::iso::windows::computeDispatch().WaitSync)
#undef glObjectLabel
#define glObjectLabel (::iso::windows::computeDispatch().ObjectLabel)
#undef glGetObjectLabel
#define glGetObjectLabel (::iso::windows::computeDispatch().GetObjectLabel)
#undef GLEW_VERSION_4_3
#define GLEW_VERSION_4_3 (::iso::windows::computeDispatch().version43)
#endif
