// SPDX-License-Identifier: LGPL-2.1-or-later
#include "gl_api.hpp"
#if defined(ISO_METAL_CODECS)
#include "gpu/metal/MetalDevice.hpp"
#endif
#include <cstdint>
#include <cstring>
#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace mp4gpu {
namespace {
void* system_resolve(const char* name, void*) {
#if defined(ISO_METAL_CODECS)
    return iso::metal::resolve(name);
#elif defined(_WIN32)
    // Function pointers are context-specific on Windows. Query wgl each load;
    // only the module handle is cached for process lifetime.
    static HMODULE module = LoadLibraryA("opengl32.dll");
    if (!module) return nullptr;
    using WglResolver = PROC (WINAPI*)(LPCSTR);
    WglResolver wgl=nullptr;
    auto address=GetProcAddress(module,"wglGetProcAddress");
    static_assert(sizeof(wgl)==sizeof(address),"Windows function pointer sizes must match");
    std::memcpy(&wgl,&address,sizeof(wgl));
    void* p = wgl ? reinterpret_cast<void*>(wgl(name)) : nullptr;
    const auto value = reinterpret_cast<std::uintptr_t>(p);
    if (value <= 3 || value == static_cast<std::uintptr_t>(-1))
        p = reinterpret_cast<void*>(GetProcAddress(module,name));
    return p;
#else
    static void* gl_module = dlopen("libGL.so.1",RTLD_LAZY|RTLD_LOCAL);
    static void* egl_module = dlopen("libEGL.so.1",RTLD_LAZY|RTLD_LOCAL);
    void* p = gl_module ? dlsym(gl_module,name) : nullptr;
    if (p) return p;
    using GetProc = void* (*)(const char*);
    auto egl = egl_module ? reinterpret_cast<GetProc>(dlsym(egl_module,"eglGetProcAddress")) : nullptr;
    if (egl && (p=egl(name))) return p;
    auto glx = gl_module ? reinterpret_cast<GetProc>(dlsym(gl_module,"glXGetProcAddressARB")) : nullptr;
    return glx ? glx(name) : nullptr;
#endif
}
}

void GL::load(Resolver resolver, void* user) {
    if (!resolver) resolver = system_resolve;
#define MP4GPU_LOAD(type, name) \
    name = reinterpret_cast<type>(resolver("gl" #name,user)); \
    if (!name) throw std::runtime_error("missing required OpenGL function gl" #name);
    MP4GPU_GL_FUNCTIONS(MP4GPU_LOAD)
#undef MP4GPU_LOAD
    ClipControl=reinterpret_cast<PFNGLCLIPCONTROLPROC>(resolver("glClipControl",user));
#if (defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)) && !defined(ISO_METAL_CODECS)
    ObjectLabel=reinterpret_cast<PFNGLOBJECTLABELPROC>(resolver("glObjectLabel",user));
#endif
}

StateGuard::StateGuard(GL& api) : gl(api) {
    gl.GetIntegerv(GL_CURRENT_PROGRAM,&program);
    if (program) {
        GLint deleted=0; gl.GetProgramiv(static_cast<GLuint>(program),GL_DELETE_STATUS,&deleted);
        // Unbinding a delete-pending current program destroys it. OpenGL has
        // no retain operation, so restoration would be impossible afterward.
        if (deleted) throw std::runtime_error("host must unbind its delete-pending current GL program before calling mp4gpu");
    }
    gl.GetIntegerv(GL_ACTIVE_TEXTURE,&active_texture);
    gl.ActiveTexture(GL_TEXTURE0);
    gl.GetIntegerv(GL_TEXTURE_BINDING_2D,&texture0);
    gl.GetIntegeri_v(GL_SAMPLER_BINDING,0,&sampler0);
    gl.ActiveTexture(static_cast<GLenum>(active_texture));
    gl.GetIntegerv(GL_SHADER_STORAGE_BUFFER_BINDING,&generic_ssbo);
    for (GLuint i=0; i<ssbo.size(); ++i) {
        gl.GetIntegeri_v(GL_SHADER_STORAGE_BUFFER_BINDING,i,&ssbo[i].name);
        gl.GetInteger64i_v(GL_SHADER_STORAGE_BUFFER_START,i,&ssbo[i].offset);
        gl.GetInteger64i_v(GL_SHADER_STORAGE_BUFFER_SIZE,i,&ssbo[i].size);
    }
    gl.GetIntegeri_v(GL_IMAGE_BINDING_NAME,0,&image_name);
    gl.GetIntegeri_v(GL_IMAGE_BINDING_LEVEL,0,&image_level);
    gl.GetIntegeri_v(GL_IMAGE_BINDING_LAYERED,0,&image_layered);
    gl.GetIntegeri_v(GL_IMAGE_BINDING_LAYER,0,&image_layer);
    gl.GetIntegeri_v(GL_IMAGE_BINDING_ACCESS,0,&image_access);
    gl.GetIntegeri_v(GL_IMAGE_BINDING_FORMAT,0,&image_format);
    gl.GetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw_fbo);
    gl.GetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read_fbo);
    gl.GetIntegerv(GL_VERTEX_ARRAY_BINDING,&vao);
    gl.GetFloati_v(GL_VIEWPORT,0,viewport.data());
    gl.GetBooleani_v(GL_COLOR_WRITEMASK,0,color_mask.data());
    gl.GetIntegerv(GL_POLYGON_MODE,polygon_mode.data());
    if (gl.has_clip_control) {
        gl.GetIntegerv(GL_CLIP_ORIGIN,&clip_origin);
        gl.GetIntegerv(GL_CLIP_DEPTH_MODE,&clip_depth_mode);
    }
    blend = gl.IsEnabledi(GL_BLEND,0);
    scissor = gl.IsEnabledi(GL_SCISSOR_TEST,0);
    for (std::size_t i=0; i<enables.size(); ++i) enabled[i]=gl.IsEnabled(enables[i]);
    GLint max_clip=0; gl.GetIntegerv(GL_MAX_CLIP_DISTANCES,&max_clip);
    clip_distances.resize(static_cast<std::size_t>(max_clip));
    for (GLint i=0;i<max_clip;++i) clip_distances[i]=gl.IsEnabled(GL_CLIP_DISTANCE0+i);
    GLint tf_active=0, tf_paused=0;
    gl.GetIntegerv(GL_TRANSFORM_FEEDBACK_ACTIVE,&tf_active);
    gl.GetIntegerv(GL_TRANSFORM_FEEDBACK_PAUSED,&tf_paused);
    resume_transform_feedback = tf_active && !tf_paused;
    if (resume_transform_feedback) gl.PauseTransformFeedback();
}

StateGuard::~StateGuard() noexcept {
    gl.UseProgram(static_cast<GLuint>(program));
    gl.ActiveTexture(GL_TEXTURE0);
    gl.BindTexture(GL_TEXTURE_2D,static_cast<GLuint>(texture0));
    gl.BindSampler(0,static_cast<GLuint>(sampler0));
    gl.ActiveTexture(static_cast<GLenum>(active_texture));
    for (GLuint i=0; i<ssbo.size(); ++i) {
        const auto& b=ssbo[i];
        if (b.name && b.size>0)
            gl.BindBufferRange(GL_SHADER_STORAGE_BUFFER,i,static_cast<GLuint>(b.name),
                               static_cast<GLintptr>(b.offset),static_cast<GLsizeiptr>(b.size));
        else gl.BindBufferBase(GL_SHADER_STORAGE_BUFFER,i,static_cast<GLuint>(b.name));
    }
    gl.BindBuffer(GL_SHADER_STORAGE_BUFFER,static_cast<GLuint>(generic_ssbo));
    gl.BindImageTexture(0,static_cast<GLuint>(image_name),image_level,
                        static_cast<GLboolean>(image_layered),image_layer,
                        static_cast<GLenum>(image_access),static_cast<GLenum>(image_format));
    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER,static_cast<GLuint>(draw_fbo));
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER,static_cast<GLuint>(read_fbo));
    gl.BindVertexArray(static_cast<GLuint>(vao));
    gl.ViewportIndexedf(0,viewport[0],viewport[1],viewport[2],viewport[3]);
    gl.ColorMaski(0,color_mask[0],color_mask[1],color_mask[2],color_mask[3]);
    // A core context has one mode. Its query can leave the second slot untouched.
    if (gl.has_separate_polygon_modes && polygon_mode[0] != polygon_mode[1]) {
        gl.PolygonMode(GL_FRONT, polygon_mode[0]);
        gl.PolygonMode(GL_BACK, polygon_mode[1]);
    } else {
        gl.PolygonMode(GL_FRONT_AND_BACK, polygon_mode[0]);
    }
    if (gl.has_clip_control) gl.ClipControl(static_cast<GLenum>(clip_origin),static_cast<GLenum>(clip_depth_mode));
    (blend ? gl.Enablei : gl.Disablei)(GL_BLEND,0);
    (scissor ? gl.Enablei : gl.Disablei)(GL_SCISSOR_TEST,0);
    for (std::size_t i=0; i<enables.size(); ++i)
        (enabled[i] ? gl.Enable : gl.Disable)(enables[i]);
    for (std::size_t i=0; i<clip_distances.size(); ++i)
        (clip_distances[i] ? gl.Enable : gl.Disable)(GL_CLIP_DISTANCE0+static_cast<GLenum>(i));
    if (resume_transform_feedback) gl.ResumeTransformFeedback();
}
} // namespace mp4gpu
