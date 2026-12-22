#include "WindowsGLDispatch.hpp"
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
#include "SharedComputeContext.hpp"
#include <chrono>
#include <cstdint>
#include <cstring>
#include <vector>
#include <algorithm>

namespace iso::windows {
namespace {
thread_local GLDispatch table;
thread_local TraceSink traceSink = nullptr;
thread_local void* traceUser = nullptr;
thread_local bool traceTimings = false;
thread_local bool lostContextCleanup = false;
thread_local std::uint64_t suppressedDeletes = 0;
void* rawResolve(const char* name) noexcept { return SharedComputeContext::resolveProcedure(name); }

void GLAPIENTRY safeDeleteBuffers(GLsizei count,const GLuint* names) {
    if(lostContextCleanup){suppressedDeletes+=std::uint64_t(count);return;}
    auto& gl=computeDispatch();if(gl.DeleteBuffersNative)gl.DeleteBuffersNative(count,names);
}
void GLAPIENTRY safeDeleteTextures(GLsizei count,const GLuint* names) {
    if(lostContextCleanup){suppressedDeletes+=std::uint64_t(count);return;}
    auto& gl=computeDispatch();if(gl.DeleteTexturesNative)gl.DeleteTexturesNative(count,names);
}
void GLAPIENTRY safeDeleteSamplers(GLsizei count,const GLuint* names) {
    if(lostContextCleanup){suppressedDeletes+=std::uint64_t(count);return;}
    auto& gl=computeDispatch();if(gl.DeleteSamplersNative)gl.DeleteSamplersNative(count,names);
}
void GLAPIENTRY safeDeleteVertexArrays(GLsizei count,const GLuint* names) {
    if(lostContextCleanup){suppressedDeletes+=std::uint64_t(count);return;}
    auto& gl=computeDispatch();if(gl.DeleteVertexArraysNative)gl.DeleteVertexArraysNative(count,names);
}
void GLAPIENTRY safeDeleteProgram(GLuint name) {
    if(lostContextCleanup){++suppressedDeletes;return;}
    auto& gl=computeDispatch();if(gl.DeleteProgramNative)gl.DeleteProgramNative(name);
}
void GLAPIENTRY safeDeleteShader(GLuint name) {
    if(lostContextCleanup){++suppressedDeletes;return;}
    auto& gl=computeDispatch();if(gl.DeleteShaderNative)gl.DeleteShaderNative(name);
}
void reportShader(GLDispatch& gl, bool program, GLuint object, std::chrono::steady_clock::time_point began) {
    if(!traceSink)return;
    GLint okay=0;
    if(program)gl.GetProgramiv(object,GL_LINK_STATUS,&okay);else gl.GetShaderiv(object,GL_COMPILE_STATUS,&okay);
    if(okay && !traceTimings)return;
    char label[256]{};
    if(gl.version43 && gl.GetObjectLabel)gl.GetObjectLabel(program?GL_PROGRAM:GL_SHADER,object,sizeof(label),nullptr,label);
    if(!label[0])std::strcpy(label,program?"unlabeled program":"unlabeled shader");
    std::vector<char> info;
    if(!okay){
        GLint size=0;
        if(program)gl.GetProgramiv(object,GL_INFO_LOG_LENGTH,&size);else gl.GetShaderiv(object,GL_INFO_LOG_LENGTH,&size);
        info.resize(std::size_t(std::max(1,size)),0);
        if(program)gl.GetProgramInfoLog(object,GLsizei(info.size()),nullptr,info.data());
        else gl.GetShaderInfoLog(object,GLsizei(info.size()),nullptr,info.data());
    }
    const auto seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-began).count();
    traceSink(traceUser,program?"link":"compile",object,seconds,label,info.empty()?"":info.data(),okay==0);
}
void GLAPIENTRY timedCompile(GLuint shader) {
    auto& gl=computeDispatch();const auto begin=std::chrono::steady_clock::now();
    gl.CompileShaderNative(shader);
    reportShader(gl,false,shader,begin);
}
void GLAPIENTRY timedLink(GLuint program) {
    auto& gl=computeDispatch();const auto begin=std::chrono::steady_clock::now();
    gl.LinkProgramNative(program);
    reportShader(gl,true,program,begin);
}
}
GLDispatch& computeDispatch() noexcept {
    if(lostContextCleanup)return table;
    const auto current = SharedComputeContext::currentContext();
    if (current == table.context) return table;
    table = GLDispatch{};
    table.context = current;
    if (!current) return table;
#define ISO_LOAD(member, name) table.member = reinterpret_cast<decltype(table.member)>(rawResolve(name))
    ISO_LOAD(ActiveTexture, "glActiveTexture");
    ISO_LOAD(AttachShader, "glAttachShader");
    ISO_LOAD(BindBuffer, "glBindBuffer");
    ISO_LOAD(BindBufferBase, "glBindBufferBase");
    ISO_LOAD(BindBufferRange, "glBindBufferRange");
    ISO_LOAD(BindTexture, "glBindTexture");
    ISO_LOAD(BufferData, "glBufferData");
    ISO_LOAD(BufferSubData, "glBufferSubData");
    ISO_LOAD(ClearBufferData, "glClearBufferData");
    ISO_LOAD(ClientWaitSync, "glClientWaitSync");
    ISO_LOAD(CompileShader, "glCompileShader");
    ISO_LOAD(CopyBufferSubData, "glCopyBufferSubData");
    ISO_LOAD(CopyImageSubData, "glCopyImageSubData");
    ISO_LOAD(CreateProgram, "glCreateProgram");
    ISO_LOAD(CreateShader, "glCreateShader");
    ISO_LOAD(DeleteBuffers, "glDeleteBuffers");
    ISO_LOAD(DeleteProgram, "glDeleteProgram");
    ISO_LOAD(DeleteShader, "glDeleteShader");
    ISO_LOAD(DeleteSync, "glDeleteSync");
    ISO_LOAD(DeleteTextures, "glDeleteTextures");
    ISO_LOAD(DeleteSamplers, "glDeleteSamplers");
    ISO_LOAD(DeleteVertexArrays, "glDeleteVertexArrays");
    ISO_LOAD(DispatchCompute, "glDispatchCompute");
    ISO_LOAD(FenceSync, "glFenceSync");
    ISO_LOAD(Finish, "glFinish");
    ISO_LOAD(Flush, "glFlush");
    ISO_LOAD(GenBuffers, "glGenBuffers");
    ISO_LOAD(GenTextures, "glGenTextures");
    ISO_LOAD(GetBufferParameteri64v, "glGetBufferParameteri64v");
    ISO_LOAD(GetBufferSubData, "glGetBufferSubData");
    ISO_LOAD(GetError, "glGetError");
    ISO_LOAD(GetInteger64i_v, "glGetInteger64i_v");
    ISO_LOAD(GetInteger64v, "glGetInteger64v");
    ISO_LOAD(GetIntegeri_v, "glGetIntegeri_v");
    ISO_LOAD(GetIntegerv, "glGetIntegerv");
    ISO_LOAD(ObjectLabel, "glObjectLabel");
    ISO_LOAD(GetObjectLabel, "glGetObjectLabel");
    ISO_LOAD(GetProgramInfoLog, "glGetProgramInfoLog");
    ISO_LOAD(GetProgramiv, "glGetProgramiv");
    ISO_LOAD(GetShaderInfoLog, "glGetShaderInfoLog");
    ISO_LOAD(GetShaderiv, "glGetShaderiv");
    ISO_LOAD(GetString, "glGetString");
    ISO_LOAD(GetStringi, "glGetStringi");
    ISO_LOAD(GetTexLevelParameteriv, "glGetTexLevelParameteriv");
    ISO_LOAD(GetUniformLocation, "glGetUniformLocation");
    ISO_LOAD(IsBuffer, "glIsBuffer");
    ISO_LOAD(IsTexture, "glIsTexture");
    ISO_LOAD(LinkProgram, "glLinkProgram");
    ISO_LOAD(MemoryBarrier, "glMemoryBarrier");
    ISO_LOAD(ShaderSource, "glShaderSource");
    ISO_LOAD(TexImage2D, "glTexImage2D");
    ISO_LOAD(TexParameteri, "glTexParameteri");
    ISO_LOAD(Uniform1d, "glUniform1d");
    ISO_LOAD(Uniform1dv, "glUniform1dv");
    ISO_LOAD(Uniform1f, "glUniform1f");
    ISO_LOAD(Uniform1i, "glUniform1i");
    ISO_LOAD(Uniform1ui, "glUniform1ui");
    ISO_LOAD(Uniform2d, "glUniform2d");
    ISO_LOAD(Uniform2fv, "glUniform2fv");
    ISO_LOAD(Uniform2i, "glUniform2i");
    ISO_LOAD(Uniform2ui, "glUniform2ui");
    ISO_LOAD(Uniform4d, "glUniform4d");
    ISO_LOAD(Uniform4dv, "glUniform4dv");
    ISO_LOAD(Uniform4iv, "glUniform4iv");
    ISO_LOAD(UseProgram, "glUseProgram");
    ISO_LOAD(WaitSync, "glWaitSync");
#undef ISO_LOAD
    GLint major = 0, minor = 0;
    if (table.GetIntegerv) {
        table.GetIntegerv(GL_MAJOR_VERSION, &major);
        table.GetIntegerv(GL_MINOR_VERSION, &minor);
    }
    table.version43 = major > 4 || (major == 4 && minor >= 3);
    table.DeleteBuffersNative=table.DeleteBuffers;
    if(table.DeleteBuffersNative)table.DeleteBuffers=&safeDeleteBuffers;
    table.DeleteTexturesNative=table.DeleteTextures;
    if(table.DeleteTexturesNative)table.DeleteTextures=&safeDeleteTextures;
    table.DeleteProgramNative=table.DeleteProgram;
    if(table.DeleteProgramNative)table.DeleteProgram=&safeDeleteProgram;
    table.DeleteShaderNative=table.DeleteShader;
    if(table.DeleteShaderNative)table.DeleteShader=&safeDeleteShader;
    table.DeleteSamplersNative=table.DeleteSamplers;
    if(table.DeleteSamplersNative)table.DeleteSamplers=&safeDeleteSamplers;
    table.DeleteVertexArraysNative=table.DeleteVertexArrays;
    if(table.DeleteVertexArraysNative)table.DeleteVertexArrays=&safeDeleteVertexArrays;
    table.CompileShaderNative = table.CompileShader;
    table.LinkProgramNative = table.LinkProgram;
    if (table.CompileShaderNative) table.CompileShader = &timedCompile;
    if (table.LinkProgramNative) table.LinkProgram = &timedLink;
    return table;
}
void* resolveComputeFunction(const char* name) noexcept {
    auto& gl = computeDispatch();
    if(std::strcmp(name,"glDeleteBuffers")==0)return reinterpret_cast<void*>(gl.DeleteBuffers);
    if(std::strcmp(name,"glDeleteTextures")==0)return reinterpret_cast<void*>(gl.DeleteTextures);
    if(std::strcmp(name,"glDeleteProgram")==0)return reinterpret_cast<void*>(gl.DeleteProgram);
    if(std::strcmp(name,"glDeleteShader")==0)return reinterpret_cast<void*>(gl.DeleteShader);
    if(std::strcmp(name,"glDeleteSamplers")==0)return reinterpret_cast<void*>(gl.DeleteSamplers);
    if(std::strcmp(name,"glDeleteVertexArrays")==0)return reinterpret_cast<void*>(gl.DeleteVertexArrays);
    if (std::strcmp(name, "glCompileShader") == 0) return reinterpret_cast<void*>(gl.CompileShader);
    if (std::strcmp(name, "glLinkProgram") == 0) return reinterpret_cast<void*>(gl.LinkProgram);
    return rawResolve(name);
}
void setTraceSink(TraceSink sink, void* user, bool timings) noexcept { traceSink = sink; traceUser = user; traceTimings=timings; }
void forgetComputeDispatch() noexcept { table = GLDispatch{}; traceSink = nullptr; traceUser = nullptr; traceTimings=false; }
LostContextCleanup::LostContextCleanup() noexcept : previous_(lostContextCleanup) { lostContextCleanup=true; }
LostContextCleanup::~LostContextCleanup(){lostContextCleanup=previous_;}
std::uint64_t suppressedDeletesForTest() noexcept { return suppressedDeletes; }
} // namespace iso::windows
#endif
