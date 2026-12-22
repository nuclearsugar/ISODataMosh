// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace ffglitch_shader {

// Resolve an OpenGL function in the caller's current OpenGL 4.3+ context.
// On Windows a host loader should fall back to opengl32.dll for GL 1.1 symbols.
using ProcAddress = void* (*)(const char* name, void* user);

enum class MotionEstimation : int { EPZS=0, SAD=1 };

struct Config {
    int qscale = 4;           // Linear MPEG-2 code, 1..31; effective scale = 2*code.
    int searchRadius = 4;     // Full-pixel exhaustive SAD radius, 0..32.
    bool halfpel = true;     // Native EPZS subpixel refinement, or SAD neighbors.
    MotionEstimation motionEstimation = MotionEstimation::EPZS;
    int motionRange = 0;     // Native EPZS me_range in half-pixels, 0..4096.
};

struct Parameters {
    int mv_num=1, mv_den=1, mv_x=0, mv_y=0;
    int ac_num=1, ac_den=1, dc_offset=0, qscale_offset=0;
};

struct FrameOptions {
    bool forceIntra=false;
    bool flipY=false;              // Flip input and output; preserve host orientation.
    std::uint32_t refreshMask=0;   // Borrowed SSBO, one int32 per macroblock; 0=none.
};

struct Diagnostics {
    std::uint64_t frameCount=0;
    std::uint64_t allocatedBytes=0;
    int width=0, height=0, codedWidth=0, codedHeight=0;
    int qscaleCode=0, searchRadius=0;
    int dispatches=0, pixelDispatchX=0, pixelDispatchY=0;
    bool intra=false, halfpel=false, externalRefreshMask=false;
    // CPU command submission timing only. No GPU completion is waited for.
    double submissionSeconds=0;
};

struct BufferView {
    std::uint32_t name=0;
    std::uint64_t bytes=0;
};

class LiveMpeg2Pipeline {
public:
    LiveMpeg2Pipeline(ProcAddress loader, void* loaderUser,
                     const std::string& shaderDirectory,
                     int width, int height, const Config& config=Config{});
    ~LiveMpeg2Pipeline();
    LiveMpeg2Pipeline(const LiveMpeg2Pipeline&)=delete;
    LiveMpeg2Pipeline& operator=(const LiveMpeg2Pipeline&)=delete;
    LiveMpeg2Pipeline(LiveMpeg2Pipeline&&) noexcept;
    LiveMpeg2Pipeline& operator=(LiveMpeg2Pipeline&&) noexcept;

    // Input/output are caller-owned GL_TEXTURE_2D / GL_RGBA8 textures. Source
    // RGB is straight (not premultiplied); color preprocessing/resampling is a
    // host stage. Textures may be larger than the visible extent, and may alias.
    // All pixels, motion, coefficients and reference history stay GPU resident.
    Diagnostics processTexture(std::uint32_t input, std::uint32_t output,
                               const Parameters& parameters=Parameters{},
                               const FrameOptions& options=FrameOptions{});
    // Scalar changes retain history. Changing the motion algorithm resets it.
    void configure(const Config& config);
    void resize(int width,int height);    // Changes resources and resets both histories.
    void reset();                        // Next frame is intra; no allocation/readback.

    int width() const;
    int height() const;
    int codedWidth() const;
    int codedHeight() const;
    std::uint64_t frameCount() const;
    std::uint64_t allocatedBytes() const;
    const std::string& renderer() const;

    // Explicit diagnostic access, not used by processTexture. Caller may bind
    // for GPU consumers or test-only readback, but must not delete/modify it.
    // Names include qcoeff, block_meta, mb_meta, vectors, encoder_yuv, decoder_yuv.
    // A view expires at resize/destruction; latest-history views change by frame.
    BufferView diagnosticBuffer(const std::string& name) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace ffglitch_shader
