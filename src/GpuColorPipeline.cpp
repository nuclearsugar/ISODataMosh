#include "GpuColorPipeline.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <new>
#include <utility>

namespace iso {
namespace {

constexpr const char* vertexSource = R"GLSL(#version 330 core
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";

// Compile separate alpha variants: assigning an integer sampler and a floating
// sampler to the same unit is invalid even when a uniform branch chooses one.
constexpr const char* outputSource = R"GLSL(
uniform usampler2D yPlane;
uniform usampler2D uPlane;
uniform usampler2D vPlane;
#if !RGB_ONLY
#if GPU_ALPHA
uniform sampler2D alphaPlane;
uniform int alphaIsRgba;
#else
uniform usampler2D alphaPlane;
#endif
#endif
layout(location = 0) out vec4 color;
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    int y = int(texelFetch(yPlane, p, 0).r);
    int u = int(texelFetch(uPlane, p / 2, 0).r) - 128;
    int v = int(texelFetch(vPlane, p / 2, 0).r) - 128;
    int luma = 19077 * (y - 16);
    ivec3 rgb8 = clamp(ivec3(
        luma + 29372 * v + 8192,
        luma - 3494 * u - 8731 * v + 8192,
        luma + 34610 * u + 8192) >> 14, ivec3(0), ivec3(255));
#if RGB_ONLY
    const int alpha8 = 255;
#elif GPU_ALPHA
    vec4 a = texelFetch(alphaPlane, p, 0);
    int alpha8 = int(floor(clamp(alphaIsRgba != 0 ? a.a : a.r, 0.0, 1.0) * 255.0 + 0.5));
#else
    int alpha8 = int(texelFetch(alphaPlane, p, 0).r);
#endif
    // Quantize before the separate presentation pass performs linear resizing
    // and alpha premultiplication. Do not filter/clamp YUV before this matrix.
    color = vec4(vec3(rgb8), float(alpha8)) / 255.0;
}
)GLSL";

constexpr const char* inputSource = R"GLSL(#version 330 core
uniform sampler2D captureRgba;
uniform ivec2 imageSize;
layout(location = 0) out uint packedByte;
ivec3 rgbByte(ivec2 p) {
    // Capture is already RGBA8, so this recovers its exact stored bytes.
    return ivec3(floor(clamp(texelFetch(captureRgba, p, 0).rgb, 0.0, 1.0) * 255.0 + 0.5));
}
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    int i = p.y * imageSize.x + p.x;
    int n = imageSize.x * imageSize.y;
    if (i < n) {
        ivec3 c = rgbByte(ivec2(i % imageSize.x, i / imageSize.x));
        packedByte = uint(clamp(16 + ((11966*c.r + 40254*c.g + 4064*c.b + 32768) >> 16), 0, 255));
    } else {
        // U can end halfway through an atlas row when height is 2 modulo 4.
        // Work from flattened byte offsets, never from assumed plane rows.
        bool isV = i >= n + n / 4;
        int chroma = i - n - (isV ? n / 4 : 0);
        int chromaWidth = imageSize.x / 2;
        ivec2 q = 2 * ivec2(chroma % chromaWidth, chroma / chromaWidth);
        ivec3 s = rgbByte(q) + rgbByte(q + ivec2(1, 0)) +
                  rgbByte(q + ivec2(0, 1)) + rgbByte(q + ivec2(1, 1));
        int numerator = isV ? 28784*s.r - 26145*s.g - 2639*s.b
                            : -6596*s.r - 22189*s.g + 28784*s.b;
        packedByte = uint(clamp(128 + ((numerator + 131072) >> 18), 0, 255));
    }
}
)GLSL";

constexpr const char* copySource = R"GLSL(#version 330 core
uniform sampler2D captureRgba;
uniform int alphaOnly;
layout(location = 0) out vec4 color;
void main() {
    vec4 p = texelFetch(captureRgba, ivec2(gl_FragCoord.xy), 0);
    color = alphaOnly != 0 ? vec4(p.a, 0.0, 0.0, 1.0) : p;
}
)GLSL";

class ExactStoreState final {
public:
    ExactStoreState() : dither_(glIsEnabled(GL_DITHER)), logic_(glIsEnabled(GL_COLOR_LOGIC_OP)) {
        glDisable(GL_DITHER);
        glDisable(GL_COLOR_LOGIC_OP);
    }
    ~ExactStoreState() {
        if (dither_) glEnable(GL_DITHER); else glDisable(GL_DITHER);
        if (logic_) glEnable(GL_COLOR_LOGIC_OP); else glDisable(GL_COLOR_LOGIC_OP);
    }
private:
    GLboolean dither_, logic_;
};

bool glSucceeded(const char* operation, std::string& error) {
    const GLenum code = glGetError();
    if (code == GL_NO_ERROR) return true;
    error = std::string(operation) + ": OpenGL error " + std::to_string(code);
    for (int i=1; i<16; ++i) {
        const GLenum next = glGetError();
        if (next == GL_NO_ERROR) break;
        error += ", " + std::to_string(next);
    }
    return false;
}

bool drawTarget(GLuint fbo, const char* operation, std::string& error) {
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    if (!glSucceeded(operation, error)) return false;
    const GLenum status = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
    if (!glSucceeded(operation, error)) return false;
    if (fbo && status == GL_FRAMEBUFFER_COMPLETE) return true;
    error = std::string(operation) + ": incomplete draw framebuffer, status " + std::to_string(status);
    return false;
}

GLuint compileShader(GLenum type, const char* source, std::string& error) {
    GLuint shader = glCreateShader(type);
    if (!shader) { error = "GPU color shader allocation failed"; return 0; }
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint success = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (!success) {
        std::array<char, 4096> message{};
        glGetShaderInfoLog(shader, static_cast<GLsizei>(message.size()), nullptr, message.data());
        error = std::string("GPU color shader compilation failed: ") + message.data();
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

GLuint createProgram(const char* fragmentSource, std::string& error) {
    const GLuint vertex = compileShader(GL_VERTEX_SHADER, vertexSource, error);
    if (!vertex) return 0;
    const GLuint fragment = compileShader(GL_FRAGMENT_SHADER, fragmentSource, error);
    if (!fragment) { glDeleteShader(vertex); return 0; }
    GLuint program = glCreateProgram();
    if (program) {
        glAttachShader(program, vertex);
        glAttachShader(program, fragment);
        glLinkProgram(program);
        GLint success = 0;
        glGetProgramiv(program, GL_LINK_STATUS, &success);
        if (!success) {
            std::array<char, 4096> message{};
            glGetProgramInfoLog(program, static_cast<GLsizei>(message.size()), nullptr, message.data());
            error = std::string("GPU color program link failed: ") + message.data();
            glDeleteProgram(program);
            program = 0;
        }
    } else error = "GPU color program allocation failed";
    glDeleteShader(vertex);
    glDeleteShader(fragment);
    return program;
}

void prepareUnpack() {
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
}

bool validStride(std::ptrdiff_t stride, int width, int height) {
    if (stride == std::numeric_limits<std::ptrdiff_t>::min()) return false;
    const std::ptrdiff_t step = stride < 0 ? -stride : stride;
    if (step < width) return false;
    return height <= 1 || step <= (std::numeric_limits<std::ptrdiff_t>::max() - width)/(height - 1);
}

bool textureStorage(GLuint texture, GLenum internalFormat, GLenum format,
                    int width, int height, bool linear, std::string& error) {
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, width, height, 0,
                 format, GL_UNSIGNED_BYTE, nullptr);
    GLint actualWidth = 0, actualHeight = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &actualWidth);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &actualHeight);
    if (actualWidth != width || actualHeight != height) {
        error = "GPU color texture storage allocation failed";
        return false;
    }
    return glSucceeded("GPU color texture allocation", error);
}

void attachTexture(GLuint framebuffer, GLuint texture) {
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
}

void copyPlaneRows(uint8_t* destination, const uint8_t* source,
                   std::ptrdiff_t stride, int width, int height) {
    for (int y = 0; y < height; ++y)
        std::memcpy(destination + static_cast<size_t>(y)*width,
                    source + static_cast<std::ptrdiff_t>(y)*stride, static_cast<size_t>(width));
}

} // namespace

bool GpuColorPipeline::ready() const noexcept {
    return outputCpuProgram_ && outputGpuProgram_ && inputProgram_ && copyProgram_ &&
           vao_ && nearestSampler_ && transferFbo_;
}

bool GpuColorPipeline::initialize(std::string& error) {
    error.clear();
    if (ready()) return true;
    release();
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize_);
    const std::string cpuOutput = std::string("#version 330 core\n#define GPU_ALPHA 0\n#define RGB_ONLY 0\n") + outputSource;
    const std::string gpuOutput = std::string("#version 330 core\n#define GPU_ALPHA 1\n#define RGB_ONLY 0\n") + outputSource;
    const std::string rgbOutput = std::string("#version 330 core\n#define GPU_ALPHA 0\n#define RGB_ONLY 1\n") + outputSource;
    outputCpuProgram_ = createProgram(cpuOutput.c_str(), error);
    if (outputCpuProgram_) outputGpuProgram_ = createProgram(gpuOutput.c_str(), error);
    if (outputGpuProgram_) inputProgram_ = createProgram(inputSource, error);
    if (inputProgram_) copyProgram_ = createProgram(copySource, error);
    if (!outputCpuProgram_ || !outputGpuProgram_ || !inputProgram_ || !copyProgram_) {
        release();
        return false;
    }
    // The RGB-only optimization is optional. Its failure retains the existing
    // captured-alpha GPU pipeline rather than disabling GPU conversion.
    std::string rgbError;
    outputRgbProgram_ = createProgram(rgbOutput.c_str(), rgbError);
    for (GLuint program : {outputCpuProgram_, outputGpuProgram_, outputRgbProgram_}) {
        if (!program) continue;
        glUseProgram(program);
        glUniform1i(glGetUniformLocation(program, "yPlane"), 0);
        glUniform1i(glGetUniformLocation(program, "uPlane"), 1);
        glUniform1i(glGetUniformLocation(program, "vPlane"), 2);
        if (program != outputRgbProgram_)
            glUniform1i(glGetUniformLocation(program, "alphaPlane"), 3);
    }
    outputGpuAlphaChannel_ = glGetUniformLocation(outputGpuProgram_, "alphaIsRgba");
    glUseProgram(inputProgram_);
    glUniform1i(glGetUniformLocation(inputProgram_, "captureRgba"), 0);
    inputDimensions_ = glGetUniformLocation(inputProgram_, "imageSize");
    glUseProgram(copyProgram_);
    glUniform1i(glGetUniformLocation(copyProgram_, "captureRgba"), 0);
    copyAlphaOnly_ = glGetUniformLocation(copyProgram_, "alphaOnly");
    glGenVertexArrays(1, &vao_);
    glGenSamplers(1, &nearestSampler_);
    glGenFramebuffers(1, &transferFbo_);
    if (nearestSampler_) {
        glSamplerParameteri(nearestSampler_, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glSamplerParameteri(nearestSampler_, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glSamplerParameteri(nearestSampler_, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glSamplerParameteri(nearestSampler_, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    if (!ready() || maxTextureSize_ < 2 || outputGpuAlphaChannel_ < 0 ||
        inputDimensions_ < 0 || copyAlphaOnly_ < 0 || !glSucceeded("GPU color initialization", error)) {
        if (error.empty()) error = "GPU color resources or shader interface unavailable";
        release();
        return false;
    }
    return true;
}

void GpuColorPipeline::release() noexcept {
    releaseInput();
    for (GLuint program : {outputCpuProgram_, outputGpuProgram_, outputRgbProgram_, inputProgram_, copyProgram_})
        if (program) glDeleteProgram(program);
    if (vao_) glDeleteVertexArrays(1, &vao_);
    if (nearestSampler_) glDeleteSamplers(1, &nearestSampler_);
    if (transferFbo_) glDeleteFramebuffers(1, &transferFbo_);
    outputCpuProgram_ = outputGpuProgram_ = outputRgbProgram_ = inputProgram_ = copyProgram_ = 0;
    vao_ = nearestSampler_ = transferFbo_ = 0;
    outputGpuAlphaChannel_ = inputDimensions_ = copyAlphaOnly_ = -1;
    maxTextureSize_ = 0;
    std::vector<uint8_t>().swap(negativeStrideStaging_);
}

bool GpuColorPipeline::validDimensions(int width, int height, bool atlas, std::string& error) const {
    if (!ready()) { error = "GPU color pipeline is not initialized"; return false; }
    if (width < 2 || height < 2 || (width & 1) || (height & 1) ||
        width > 8192 || height > 8192 || uint64_t(width)*height > 16777216ULL ||
        width > maxTextureSize_ || height > maxTextureSize_ ||
        (atlas && height + height/2 > maxTextureSize_)) {
        error = "GPU color dimensions exceed the even-size, texture, or memory limit";
        return false;
    }
    return true;
}

bool GpuColorPipeline::allocateSlot(OutputSlot& slot, int width, int height, std::string& error) {
    error.clear();
    if (!validDimensions(width, height, false, error)) return false;
    if (slot.width == width && slot.height == height && slot.rgba && slot.fbo &&
        std::all_of(slot.planes.begin(), slot.planes.begin()+3, [](GLuint t) { return t != 0; })) return true;
    OutputSlot candidate;
    candidate.uploadPbo = slot.uploadPbo;
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    prepareUnpack();
    glActiveTexture(GL_TEXTURE0);
    glGenTextures(3, candidate.planes.data());
    glGenTextures(1, &candidate.rgba);
    bool good = candidate.rgba != 0;
    for (unsigned p = 0; p < 3 && good; ++p) {
        const bool chroma = p == 1 || p == 2;
        good = candidate.planes[p] && textureStorage(candidate.planes[p], GL_R8UI, GL_RED_INTEGER,
                                                    chroma ? width/2 : width, chroma ? height/2 : height,
                                                    false, error);
    }
    if (good) good = textureStorage(candidate.rgba, GL_RGBA8, GL_RGBA, width, height, true, error);
    if (good) {
        glGenFramebuffers(1, &candidate.fbo);
        if (candidate.fbo) {
            attachTexture(candidate.fbo, candidate.rgba);
            good = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        } else good = false;
    }
    if (!good || !glSucceeded("GPU output slot allocation", error)) {
        if (error.empty()) error = "GPU output framebuffer or texture allocation failed";
        releaseSlot(candidate);
        return false;
    }
    candidate.width = width;
    candidate.height = height;
    releaseSlot(slot);
    slot = candidate;
    return true;
}

void GpuColorPipeline::releaseSlot(OutputSlot& slot) noexcept {
    if (slot.fbo) glDeleteFramebuffers(1, &slot.fbo);
    glDeleteTextures(static_cast<GLsizei>(slot.planes.size()), slot.planes.data());
    if (slot.rgba) glDeleteTextures(1, &slot.rgba);
    if (slot.unpackPbo) glDeleteBuffers(1, &slot.unpackPbo);
    slot = OutputSlot{};
}

bool GpuColorPipeline::allocateInput(int width, int height, std::string& error) {
    error.clear();
    if (!validDimensions(width, height, true, error)) return false;
    if (inputWidth_ == width && inputHeight_ == height && inputTexture_ && inputFbo_) return true;
    GLuint texture = 0, fbo = 0;
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    prepareUnpack();
    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1, &texture);
    bool good = texture && textureStorage(texture, GL_R8UI, GL_RED_INTEGER, width,
                                          height + height/2, false, error);
    if (good) {
        glGenFramebuffers(1, &fbo);
        if (fbo) {
            attachTexture(fbo, texture);
            good = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        } else good = false;
    }
    if (!good || !glSucceeded("GPU input atlas allocation", error)) {
        if (error.empty()) error = "GPU input atlas framebuffer or texture allocation failed";
        if (fbo) glDeleteFramebuffers(1, &fbo);
        if (texture) glDeleteTextures(1, &texture);
        return false;
    }
    releaseInput();
    inputTexture_ = texture;
    inputFbo_ = fbo;
    inputWidth_ = width;
    inputHeight_ = height;
    return true;
}

void GpuColorPipeline::releaseInput() noexcept {
    if (inputFbo_) glDeleteFramebuffers(1, &inputFbo_);
    if (inputTexture_) glDeleteTextures(1, &inputTexture_);
    inputFbo_ = inputTexture_ = 0;
    inputWidth_ = inputHeight_ = 0;
}

bool GpuColorPipeline::uploadPlane(GLuint texture, const uint8_t* source,
                                  std::ptrdiff_t stride, int width, int height,
                                  std::string& error) {
    if (stride < 0) {
        try { negativeStrideStaging_.resize(static_cast<size_t>(width)*height); }
        catch (const std::bad_alloc&) { error = "GPU negative-stride staging allocation failed"; return false; }
        copyPlaneRows(negativeStrideStaging_.data(), source, stride, width, height);
        source = negativeStrideStaging_.data();
        stride = width;
    }
    if (stride > std::numeric_limits<GLint>::max()) {
        error = "GPU upload row length is not representable";
        return false;
    }
    glPixelStorei(GL_UNPACK_ROW_LENGTH, static_cast<GLint>(stride));
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height,
                    GL_RED_INTEGER, GL_UNSIGNED_BYTE, source);
    return true;
}

bool GpuColorPipeline::uploadPlanesPbo(const uint8_t* const planes[3], const int strides[3],
                                      const uint8_t* alpha, std::ptrdiff_t alphaStride,
                                      bool omitCpuAlpha, OutputSlot& slot, std::string& error) {
    const size_t n = static_cast<size_t>(slot.width)*slot.height;
    const size_t bytes = n + n/2 + (omitCpuAlpha ? 0 : n);
    if (!slot.unpackPbo) glGenBuffers(1, &slot.unpackPbo);
    if (!slot.unpackPbo) { error = "GPU upload PBO allocation failed"; return false; }
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, slot.unpackPbo);
    if (slot.unpackPboCapacity < static_cast<GLsizeiptr>(bytes)) {
        glBufferData(GL_PIXEL_UNPACK_BUFFER, static_cast<GLsizeiptr>(bytes), nullptr, GL_STREAM_DRAW);
        GLint actual = 0;
        glGetBufferParameteriv(GL_PIXEL_UNPACK_BUFFER, GL_BUFFER_SIZE, &actual);
        if (actual != static_cast<GLint>(bytes)) {
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
            error = "GPU upload PBO storage allocation failed";
            return false;
        }
        slot.unpackPboCapacity = static_cast<GLsizeiptr>(bytes);
    }
    auto* mapped = static_cast<uint8_t*>(glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0,
        static_cast<GLsizeiptr>(bytes), GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT));
    if (!mapped) {
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        error = "GPU upload PBO mapping failed";
        return false;
    }
    const std::array<size_t, 4> offsets{0, n, n + n/4, n + n/2};
    for (unsigned p = 0; p < 3; ++p)
        copyPlaneRows(mapped + offsets[p], planes[p], strides[p],
                       p ? slot.width/2 : slot.width, p ? slot.height/2 : slot.height);
    if (!omitCpuAlpha) copyPlaneRows(mapped + offsets[3], alpha, alphaStride, slot.width, slot.height);
    if (glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER) != GL_TRUE) {
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        error = "GPU upload PBO contents were invalidated";
        return false;
    }
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    for (unsigned p = 0; p < (omitCpuAlpha ? 3u : 4u); ++p) {
        const bool chroma = p == 1 || p == 2;
        glBindTexture(GL_TEXTURE_2D, slot.planes[p]);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0,
                        chroma ? slot.width/2 : slot.width, chroma ? slot.height/2 : slot.height,
                        GL_RED_INTEGER, GL_UNSIGNED_BYTE,
                        reinterpret_cast<const void*>(static_cast<uintptr_t>(offsets[p])));
    }
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    slot.bytesUploaded = bytes;
    return true;
}

bool GpuColorPipeline::convertOutput(const uint8_t* const planes[3], const int strides[3],
                                    const uint8_t* compactAlpha, std::ptrdiff_t alphaStride,
                                    GLuint gpuAlpha, bool gpuAlphaIsRgba,
                                    OutputSlot& slot, std::string& error) {
    return convertOutputImpl(planes, strides, compactAlpha, alphaStride,
                             gpuAlpha, gpuAlphaIsRgba, false, slot, error);
}

bool GpuColorPipeline::convertOutputRgb(const uint8_t* const planes[3], const int strides[3],
                                       OutputSlot& slot, std::string& error) {
    return convertOutputImpl(planes, strides, nullptr, 0, 0, false, true, slot, error);
}

bool GpuColorPipeline::convertOutputImpl(const uint8_t* const planes[3], const int strides[3],
                                        const uint8_t* compactAlpha, std::ptrdiff_t alphaStride,
                                        GLuint gpuAlpha, bool gpuAlphaIsRgba, bool rgbOnly,
                                        OutputSlot& slot, std::string& error) {
    error.clear();
    slot.bytesUploaded = 0;
    if (!validDimensions(slot.width, slot.height, false, error) || !slot.rgba || !slot.fbo) {
        if (error.empty()) error = "GPU output slot is not allocated";
        return false;
    }
    if (!planes || !strides) { error = "GPU output plane array is missing"; return false; }
    for (unsigned p = 0; p < 3; ++p) {
        if (!planes[p] || !slot.planes[p] || !validStride(strides[p],
            p ? slot.width/2 : slot.width, p ? slot.height/2 : slot.height)) {
            error = "GPU output plane pointer or row stride is invalid";
            return false;
        }
    }
    if (rgbOnly && !outputRgbProgram_) { error = "RGB-only GPU output shader is unavailable"; return false; }
    if (!rgbOnly && !gpuAlpha && (!compactAlpha ||
                      !validStride(alphaStride, slot.width, slot.height))) {
        error = "GPU output requires its matching source-alpha plane";
        return false;
    }
    if (gpuAlpha == slot.rgba) { error = "GPU output alpha would sample its render destination"; return false; }
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    prepareUnpack();
    glActiveTexture(GL_TEXTURE0);
    const bool omitCpuAlpha = rgbOnly || gpuAlpha != 0;
    if (!omitCpuAlpha && !slot.planes[3]) {
        GLuint alpha = 0;
        glGenTextures(1, &alpha);
        if (!alpha || !textureStorage(alpha, GL_R8UI, GL_RED_INTEGER, slot.width,
                                      slot.height, false, error)) {
            if (alpha) glDeleteTextures(1, &alpha);
            if (error.empty()) error = "Compact source-alpha texture allocation failed";
            return false;
        }
        slot.planes[3] = alpha;
    }
    if (slot.uploadPbo) {
        if (!uploadPlanesPbo(planes, strides, compactAlpha, alphaStride, omitCpuAlpha, slot, error)) return false;
    } else {
        for (unsigned p = 0; p < 3; ++p)
            if (!uploadPlane(slot.planes[p], planes[p], strides[p],
                             p ? slot.width/2 : slot.width, p ? slot.height/2 : slot.height, error)) return false;
        if (!omitCpuAlpha && !uploadPlane(slot.planes[3], compactAlpha, alphaStride, slot.width, slot.height, error)) return false;
        const size_t n = static_cast<size_t>(slot.width)*slot.height;
        slot.bytesUploaded = n + n/2 + (omitCpuAlpha ? 0 : n);
    }
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    if (!glSucceeded("GPU YUV plane upload", error)) return false;
    if (!drawTarget(slot.fbo, "GPU YUV output target", error)) return false;
    glViewport(0, 0, slot.width, slot.height);
    glUseProgram(rgbOnly ? outputRgbProgram_ : gpuAlpha ? outputGpuProgram_ : outputCpuProgram_);
    if (gpuAlpha) glUniform1i(outputGpuAlphaChannel_, gpuAlphaIsRgba ? 1 : 0);
    glBindVertexArray(vao_);
    for (unsigned p = 0; p < (rgbOnly ? 3u : 4u); ++p) {
        glActiveTexture(GL_TEXTURE0 + p);
        glBindTexture(GL_TEXTURE_2D, p == 3 && gpuAlpha ? gpuAlpha : slot.planes[p]);
        glBindSampler(p, nearestSampler_);
    }
    {
        ExactStoreState state;
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    return glSucceeded("GPU YUV output conversion", error);
}

bool GpuColorPipeline::convertInput(GLuint straightCaptureRgba, std::string& error) {
    error.clear();
    if (!ready() || !inputFbo_ || !inputTexture_ || !straightCaptureRgba ||
        straightCaptureRgba == inputTexture_) {
        error = "GPU input conversion resources are unavailable or aliased";
        return false;
    }
    if (!drawTarget(inputFbo_, "GPU input atlas target", error)) return false;
    glViewport(0, 0, inputWidth_, inputAtlasHeight());
    glUseProgram(inputProgram_);
    glUniform2i(inputDimensions_, inputWidth_, inputHeight_);
    glBindVertexArray(vao_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, straightCaptureRgba);
    glBindSampler(0, nearestSampler_);
    {
        ExactStoreState state;
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    return glSucceeded("GPU RGBA input conversion", error);
}

bool GpuColorPipeline::drawCopy(GLuint source, GLuint framebuffer, int width, int height,
                               bool alphaOnly, std::string& error) {
    if (!drawTarget(framebuffer, "GPU capture copy target", error)) return false;
    glViewport(0, 0, width, height);
    glUseProgram(copyProgram_);
    glUniform1i(copyAlphaOnly_, alphaOnly ? 1 : 0);
    glBindVertexArray(vao_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, source);
    glBindSampler(0, nearestSampler_);
    {
        ExactStoreState state;
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    return glSucceeded("GPU exact capture copy", error);
}

bool GpuColorPipeline::copyToTexture(GLuint source, GLuint destination, int width, int height,
                                    bool alphaOnly, std::string& error) {
    error.clear();
    if (!validDimensions(width, height, false, error)) return false;
    if (!source || !destination || source == destination) {
        error = "GPU capture source/destination is missing or aliased";
        return false;
    }
    attachTexture(transferFbo_, destination);
    bool good = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (good) good = drawCopy(source, transferFbo_, width, height, alphaOnly, error);
    else error = "GPU capture destination framebuffer is incomplete";
    // A lease can now be deleted/retyped without an attachment retaining it.
    glBindFramebuffer(GL_FRAMEBUFFER, transferFbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    return good;
}

bool GpuColorPipeline::captureAlpha(GLuint straightCaptureRgba, GLuint destinationR8,
                                  int width, int height, std::string& error) {
    return copyToTexture(straightCaptureRgba, destinationR8, width, height, true, error);
}

bool GpuColorPipeline::copyCapture(GLuint straightCaptureRgba, GLuint destinationRgba,
                                 int width, int height, std::string& error) {
    return copyToTexture(straightCaptureRgba, destinationRgba, width, height, false, error);
}

bool GpuColorPipeline::copyCapture(GLuint straightCaptureRgba, OutputSlot& slot,
                                 std::string& error) {
    error.clear();
    if (!validDimensions(slot.width, slot.height, false, error)) return false;
    if (!slot.rgba || !slot.fbo || !straightCaptureRgba || straightCaptureRgba == slot.rgba) {
        error = "GPU idle-copy resources are unavailable or aliased";
        return false;
    }
    slot.bytesUploaded = 0;
    return drawCopy(straightCaptureRgba, slot.fbo, slot.width, slot.height, false, error);
}

} // namespace iso
