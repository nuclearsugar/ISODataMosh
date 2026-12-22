// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <GL/glcorearb.h>
#include <array>
#include <stdexcept>
#include <string>
#include <vector>

namespace mp4gpu {
using Resolver = void* (*)(const char*, void*);

// Private function table: never initializes or changes the host's GLEW globals.
#define MP4GPU_GL_FUNCTIONS(X) \
 X(PFNGLGETSTRINGPROC, GetString) \
 X(PFNGLGETSTRINGIPROC, GetStringi) \
 X(PFNGLGETINTEGERVPROC, GetIntegerv) \
 X(PFNGLGETINTEGERI_VPROC, GetIntegeri_v) \
 X(PFNGLGETINTEGER64VPROC, GetInteger64v) \
 X(PFNGLGETINTEGER64I_VPROC, GetInteger64i_v) \
 X(PFNGLGETFLOATI_VPROC, GetFloati_v) \
 X(PFNGLGETBOOLEANI_VPROC, GetBooleani_v) \
 X(PFNGLISENABLEDPROC, IsEnabled) \
 X(PFNGLISENABLEDIPROC, IsEnabledi) \
 X(PFNGLENABLEPROC, Enable) \
 X(PFNGLDISABLEPROC, Disable) \
 X(PFNGLENABLEIPROC, Enablei) \
 X(PFNGLDISABLEIPROC, Disablei) \
 X(PFNGLACTIVETEXTUREPROC, ActiveTexture) \
 X(PFNGLBINDTEXTUREPROC, BindTexture) \
 X(PFNGLGENTEXTURESPROC, GenTextures) \
 X(PFNGLDELETETEXTURESPROC, DeleteTextures) \
 X(PFNGLISTEXTUREPROC, IsTexture) \
 X(PFNGLTEXSTORAGE2DPROC, TexStorage2D) \
 X(PFNGLGETTEXLEVELPARAMETERIVPROC, GetTexLevelParameteriv) \
 X(PFNGLTEXPARAMETERIPROC, TexParameteri) \
 X(PFNGLGENSAMPLERSPROC, GenSamplers) \
 X(PFNGLDELETESAMPLERSPROC, DeleteSamplers) \
 X(PFNGLBINDSAMPLERPROC, BindSampler) \
 X(PFNGLSAMPLERPARAMETERIPROC, SamplerParameteri) \
 X(PFNGLBINDBUFFERPROC, BindBuffer) \
 X(PFNGLGENBUFFERSPROC, GenBuffers) \
 X(PFNGLDELETEBUFFERSPROC, DeleteBuffers) \
 X(PFNGLBUFFERDATAPROC, BufferData) \
 X(PFNGLGETBUFFERPARAMETERI64VPROC, GetBufferParameteri64v) \
 X(PFNGLCLEARBUFFERDATAPROC, ClearBufferData) \
 X(PFNGLBINDBUFFERBASEPROC, BindBufferBase) \
 X(PFNGLBINDBUFFERRANGEPROC, BindBufferRange) \
 X(PFNGLBINDIMAGETEXTUREPROC, BindImageTexture) \
 X(PFNGLCREATESHADERPROC, CreateShader) \
 X(PFNGLSHADERSOURCEPROC, ShaderSource) \
 X(PFNGLCOMPILESHADERPROC, CompileShader) \
 X(PFNGLGETSHADERIVPROC, GetShaderiv) \
 X(PFNGLGETSHADERINFOLOGPROC, GetShaderInfoLog) \
 X(PFNGLDELETESHADERPROC, DeleteShader) \
 X(PFNGLCREATEPROGRAMPROC, CreateProgram) \
 X(PFNGLATTACHSHADERPROC, AttachShader) \
 X(PFNGLLINKPROGRAMPROC, LinkProgram) \
 X(PFNGLGETPROGRAMIVPROC, GetProgramiv) \
 X(PFNGLGETPROGRAMINFOLOGPROC, GetProgramInfoLog) \
 X(PFNGLDELETEPROGRAMPROC, DeleteProgram) \
 X(PFNGLUSEPROGRAMPROC, UseProgram) \
 X(PFNGLGETUNIFORMLOCATIONPROC, GetUniformLocation) \
 X(PFNGLUNIFORM1IPROC, Uniform1i) \
 X(PFNGLUNIFORM2IPROC, Uniform2i) \
 X(PFNGLUNIFORM4IPROC, Uniform4i) \
 X(PFNGLUNIFORM1FPROC, Uniform1f) \
 X(PFNGLUNIFORM2FPROC, Uniform2f) \
 X(PFNGLDISPATCHCOMPUTEPROC, DispatchCompute) \
 X(PFNGLMEMORYBARRIERPROC, MemoryBarrier) \
 X(PFNGLGENVERTEXARRAYSPROC, GenVertexArrays) \
 X(PFNGLDELETEVERTEXARRAYSPROC, DeleteVertexArrays) \
 X(PFNGLBINDVERTEXARRAYPROC, BindVertexArray) \
 X(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer) \
 X(PFNGLISFRAMEBUFFERPROC, IsFramebuffer) \
 X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, CheckFramebufferStatus) \
 X(PFNGLGETFRAMEBUFFERATTACHMENTPARAMETERIVPROC, GetFramebufferAttachmentParameteriv) \
 X(PFNGLVIEWPORTINDEXEDFPROC, ViewportIndexedf) \
 X(PFNGLCOLORMASKIPROC, ColorMaski) \
 X(PFNGLPOLYGONMODEPROC, PolygonMode) \
 X(PFNGLDRAWARRAYSPROC, DrawArrays) \
 X(PFNGLPAUSETRANSFORMFEEDBACKPROC, PauseTransformFeedback) \
 X(PFNGLRESUMETRANSFORMFEEDBACKPROC, ResumeTransformFeedback)

struct GL {
#define MP4GPU_DECLARE(type, name) type name = nullptr;
    MP4GPU_GL_FUNCTIONS(MP4GPU_DECLARE)
#undef MP4GPU_DECLARE
    PFNGLCLIPCONTROLPROC ClipControl = nullptr; // optional GL 4.5 / ARB_clip_control
    PFNGLOBJECTLABELPROC ObjectLabel = nullptr; // optional diagnostic label, no state changes
    bool has_clip_control = false;
    bool has_separate_polygon_modes = false;
    void load(Resolver resolver, void* user);
};

// Own no GL resources. Saves exactly every GL state entry changed by the host.
// Indexed viewport, blend, scissor, and color-mask commands leave other draw
// buffers/viewports alone. Indexed SSBO ranges are restored, not just names.
struct StateGuard {
    GL& gl;
    GLint program = 0, active_texture = 0, texture0 = 0, sampler0 = 0;
    GLint generic_ssbo = 0, draw_fbo = 0, read_fbo = 0, vao = 0;
    struct BufferBinding { GLint name; GLint64 offset, size; };
    std::array<BufferBinding,8> ssbo{};
    GLint image_name = 0, image_level = 0, image_layered = 0, image_layer = 0;
    GLint image_access = 0, image_format = 0;
    std::array<GLfloat,4> viewport{};
    std::array<GLboolean,4> color_mask{};
    std::array<GLint,2> polygon_mode{};
    GLint clip_origin=GL_LOWER_LEFT,clip_depth_mode=GL_NEGATIVE_ONE_TO_ONE;
    GLboolean blend = GL_FALSE, scissor = GL_FALSE;
    static constexpr std::array<GLenum,13> enables = {{
        GL_DEPTH_TEST, GL_STENCIL_TEST, GL_CULL_FACE, GL_RASTERIZER_DISCARD,
        GL_FRAMEBUFFER_SRGB, GL_DITHER, GL_COLOR_LOGIC_OP, GL_MULTISAMPLE,
        GL_SAMPLE_ALPHA_TO_COVERAGE, GL_SAMPLE_ALPHA_TO_ONE, GL_SAMPLE_COVERAGE,
        GL_SAMPLE_MASK, GL_SAMPLE_SHADING}};
    std::array<GLboolean,13> enabled{};
    std::vector<GLboolean> clip_distances;
    bool resume_transform_feedback = false;
    explicit StateGuard(GL& api);
    ~StateGuard() noexcept;
    StateGuard(const StateGuard&) = delete;
    StateGuard& operator=(const StateGuard&) = delete;
};
} // namespace mp4gpu
