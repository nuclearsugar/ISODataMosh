#pragma once

#include "FFGLSDK.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace iso {

// Context-bound OpenGL 3.3 color transfers. The host thread owns every object
// and call. The caller supplies its ordinary GL-state guard and disables blend,
// depth/stencil/scissor/cull/sRGB, enables all color writes, and uses fill mode.
// Each helper draw separately scopes dithering and color logic operations.
// Methods change framebuffer/viewport/program/VAO/texture/pixel-store bindings;
// the caller restores them. No helper waits for the GPU or owns a frame queue.
class GpuColorPipeline final {
public:
    struct OutputSlot {
        // Y, U, V and optional compact CPU alpha: R8UI. Alpha storage is created
        // only for the compatibility path that uploads it. rgba is a straight,
        // non-sRGB RGBA8 cache. All fields belong to this slot.
        std::array<GLuint, 4> planes{};
        GLuint rgba = 0;
        GLuint fbo = 0;
        int width = 0;
        int height = 0;

        // Opt-in upload staging for controlled driver comparisons. The caller
        // may set uploadPbo after allocation. Its slot fence must cover every
        // transfer and draw before the slot (including this PBO) is reused.
        bool uploadPbo = false;
        GLuint unpackPbo = 0;
        GLsizeiptr unpackPboCapacity = 0;
        size_t bytesUploaded = 0;
    };

    GpuColorPipeline() = default;
    ~GpuColorPipeline() = default; // release explicitly while GL is current.
    GpuColorPipeline(const GpuColorPipeline&) = delete;
    GpuColorPipeline& operator=(const GpuColorPipeline&) = delete;

    bool initialize(std::string& error);
    void release() noexcept;
    bool ready() const noexcept;
    bool rgbOnlyReady() const noexcept { return outputRgbProgram_ != 0; }

    bool allocateSlot(OutputSlot& slot, int width, int height, std::string& error);
    void releaseSlot(OutputSlot& slot) noexcept;

    // The atlas is W by (H + H/2), R8UI. Flattened bytes are Y[N], U[N/4],
    // V[N/4], even when H is not a multiple of four. It is reusable immediately
    // in the same GL command stream, after the caller has enqueued readback.
    bool allocateInput(int width, int height, std::string& error);
    void releaseInput() noexcept;
    GLuint inputFramebuffer() const noexcept { return inputFbo_; }
    GLuint inputTexture() const noexcept { return inputTexture_; }
    int inputWidth() const noexcept { return inputWidth_; }
    int inputHeight() const noexcept { return inputHeight_; }
    int inputAtlasHeight() const noexcept { return inputHeight_ + inputHeight_/2; }

    // Plane pointers address logical row zero; signed strides are supported.
    // The caller validates that the buffers cover all advertised rows. Negative
    // direct-upload strides use bounded reusable staging. gpuAlpha, when nonzero,
    // wins over compactAlpha and is a matching normalized R8 or RGBA8 snapshot.
    // Without gpuAlpha, compactAlpha is required; alphaStride is bytes per row.
    bool convertOutput(const uint8_t* const planes[3], const int strides[3],
                       const uint8_t* compactAlpha, std::ptrdiff_t alphaStride,
                       GLuint gpuAlpha, bool gpuAlphaIsRgba,
                       OutputSlot& slot, std::string& error);

    // Exact decoded RGB with opaque cached alpha. The final presentation shader
    // supplies live input alpha, so no capture lease or alpha texture is read.
    bool convertOutputRgb(const uint8_t* const planes[3], const int strides[3],
                          OutputSlot& slot, std::string& error);

    // Input is already quantized straight RGBA8 at the same processing size.
    // On success leaves inputFramebuffer bound for GL_RED_INTEGER/UNSIGNED_BYTE
    // glReadPixels. Idle RGBA snapshots, when needed, remain caller-owned.
    bool convertInput(GLuint straightCaptureRgba, std::string& error);

    // Caller allocates destination storage and owns its lease/fences. These
    // methods leave a helper transfer FBO bound: rebind before any readback.
    bool captureAlpha(GLuint straightCaptureRgba, GLuint destinationR8,
                      int width, int height, std::string& error);
    bool copyCapture(GLuint straightCaptureRgba, GLuint destinationRgba,
                     int width, int height, std::string& error);
    bool copyCapture(GLuint straightCaptureRgba, OutputSlot& slot,
                     std::string& error);

private:
    bool convertOutputImpl(const uint8_t* const planes[3], const int strides[3],
                           const uint8_t* compactAlpha, std::ptrdiff_t alphaStride,
                           GLuint gpuAlpha, bool gpuAlphaIsRgba, bool rgbOnly,
                           OutputSlot& slot, std::string& error);
    bool validDimensions(int width, int height, bool atlas, std::string& error) const;
    bool uploadPlane(GLuint texture, const uint8_t* source,
                     std::ptrdiff_t stride, int width, int height, std::string& error);
    bool uploadPlanesPbo(const uint8_t* const planes[3], const int strides[3],
                         const uint8_t* alpha, std::ptrdiff_t alphaStride,
                         bool omitCpuAlpha, OutputSlot& slot, std::string& error);
    bool copyToTexture(GLuint source, GLuint destination, int width, int height,
                       bool alphaOnly, std::string& error);
    bool drawCopy(GLuint source, GLuint framebuffer, int width, int height,
                  bool alphaOnly, std::string& error);

    GLuint outputCpuProgram_ = 0;
    GLuint outputGpuProgram_ = 0;
    GLuint outputRgbProgram_ = 0;
    GLuint inputProgram_ = 0;
    GLuint copyProgram_ = 0;
    GLuint vao_ = 0;
    GLuint nearestSampler_ = 0;
    GLuint transferFbo_ = 0;
    GLint outputGpuAlphaChannel_ = -1;
    GLint inputDimensions_ = -1;
    GLint copyAlphaOnly_ = -1;
    GLint maxTextureSize_ = 0;
    GLuint inputFbo_ = 0;
    GLuint inputTexture_ = 0;
    int inputWidth_ = 0;
    int inputHeight_ = 0;
    std::vector<uint8_t> negativeStrideStaging_;
};

} // namespace iso
