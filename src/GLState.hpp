#pragma once

#include "FFGLSDK.h"
#include <array>

// Preserve the host context's capture/composite state. A Windows compute worker
// uses its own context and shared texture leases; it never touches host FBOs,
// VAOs or the borrowed FFGL input texture.
class DatamoshGLState final {
public:
    DatamoshGLState() {
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFbo_);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFbo_);
        glGetIntegerv(GL_VIEWPORT, viewport_.data());
        glGetIntegerv(GL_CURRENT_PROGRAM, &program_);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao_);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &arrayBuffer_);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTexture_);
        for (GLuint i = 0; i != textures_.size(); ++i) {
            glActiveTexture(GL_TEXTURE0 + i);
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &textures_[i]);
            // OpenGL 3.3/4.1 exposes this binding on the active texture unit.
            // Indexed sampler queries require later direct-state-access support
            // and raise GL_INVALID_ENUM on macOS, poisoning frame readback.
            glGetIntegerv(GL_SAMPLER_BINDING, &samplers_[i]);
        }
        glActiveTexture(activeTexture_);
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &packBuffer_);
        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpackBuffer_);
        for (unsigned i = 0; i != pixelStores_.size(); ++i)
            glGetIntegerv(pixelStoreNames_[i], &pixelStores_[i]);
        glGetBooleanv(GL_COLOR_WRITEMASK, colorMask_.data());
        for (unsigned i = 0; i != enables_.size(); ++i)
            enables_[i] = glIsEnabled(enableNames_[i]);
        glGetIntegerv(GL_POLYGON_MODE, polygonMode_.data());
        dither_ = glIsEnabled(GL_DITHER);
        logicOp_ = glIsEnabled(GL_COLOR_LOGIC_OP);
    }

    ~DatamoshGLState() {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, drawFbo_);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, readFbo_);
        glViewport(viewport_[0], viewport_[1], viewport_[2], viewport_[3]);
        glUseProgram(program_);
        glBindVertexArray(vao_);
        glBindBuffer(GL_ARRAY_BUFFER, arrayBuffer_);
        for (GLuint i = 0; i != textures_.size(); ++i) {
            glActiveTexture(GL_TEXTURE0 + i);
            glBindTexture(GL_TEXTURE_2D, textures_[i]);
            glBindSampler(i, samplers_[i]);
        }
        glActiveTexture(activeTexture_);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, packBuffer_);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpackBuffer_);
        for (unsigned i = 0; i != pixelStores_.size(); ++i)
            glPixelStorei(pixelStoreNames_[i], pixelStores_[i]);
        glColorMask(colorMask_[0], colorMask_[1], colorMask_[2], colorMask_[3]);
        for (unsigned i = 0; i != enables_.size(); ++i) {
            if (enables_[i]) glEnable(enableNames_[i]);
            else glDisable(enableNames_[i]);
        }
        // Core contexts require FRONT_AND_BACK; their two reported modes agree.
        glPolygonMode(GL_FRONT_AND_BACK, polygonMode_[0]);
        if (dither_) glEnable(GL_DITHER); else glDisable(GL_DITHER);
        if (logicOp_) glEnable(GL_COLOR_LOGIC_OP); else glDisable(GL_COLOR_LOGIC_OP);
    }

    void prepare() const {
        for (GLenum name : enableNames_) glDisable(name);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glPixelStorei(GL_PACK_ROW_LENGTH, 0);
        glPixelStorei(GL_PACK_SKIP_ROWS, 0);
        glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    }

    const std::array<GLint, 4>& viewport() const { return viewport_; }
    DatamoshGLState(const DatamoshGLState&) = delete;
    DatamoshGLState& operator=(const DatamoshGLState&) = delete;

private:
    static constexpr std::array<GLenum, 8> pixelStoreNames_{
        GL_PACK_ALIGNMENT, GL_PACK_ROW_LENGTH, GL_PACK_SKIP_ROWS,
        GL_PACK_SKIP_PIXELS, GL_UNPACK_ALIGNMENT, GL_UNPACK_ROW_LENGTH,
        GL_UNPACK_SKIP_ROWS, GL_UNPACK_SKIP_PIXELS
    };
    static constexpr std::array<GLenum, 7> enableNames_{
        GL_BLEND, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_SCISSOR_TEST,
        GL_CULL_FACE, GL_RASTERIZER_DISCARD, GL_FRAMEBUFFER_SRGB
    };
    GLint drawFbo_ = 0, readFbo_ = 0, program_ = 0, vao_ = 0;
    GLint arrayBuffer_ = 0, activeTexture_ = GL_TEXTURE0;
    GLint packBuffer_ = 0, unpackBuffer_ = 0;
    std::array<GLint, 4> viewport_{};
    std::array<GLint, 4> textures_{}, samplers_{};
    std::array<GLint, 2> polygonMode_{};
    std::array<GLint, 8> pixelStores_{};
    std::array<GLboolean, 4> colorMask_{};
    std::array<GLboolean, 7> enables_{};
    GLboolean dither_ = GL_FALSE, logicOp_ = GL_FALSE;
};
