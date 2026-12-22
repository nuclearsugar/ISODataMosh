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
    // ISO's all-inter macroblock callback publishes temporal vectors but does
    // not update MPEG-2's spatial motion_val table. Keep the lab stock profile
    // as the default; the plugin adapter explicitly selects this profile.
    bool isoCallbackPredictors = false;
    // Independent ISO callback searches with an exact GPU raster repair for
    // cache-coordinate hazards. Disable only for reference/diagnostic runs.
    bool parallelEpzs = true;
    // Controlled diagnostic variant. Production retains 32; both variants
    // preserve the candidate order and exact integer reductions.
    int epzsLanes = 32;
    // Exact x64 ff_fdct_sse2 kernel. The scalar reference remains the default.
    // Selecting this alone does not change scalar quantizer/IDCT arithmetic.
    bool nativeFdct = false;
    // Native x64 SIMD qmat16/bias16 quantization, independently selectable so
    // stage-specific verification can retain the reference transform path.
    bool nativeQuantizer = false;
    // Exact SSE2/AVX 8-bit IDCT, including saturated rows and wrapped column
    // bias. Both clean reconstruction and edited decoder history use it.
    bool nativeIdct = false;
    // AUTO x64's approximate diagonal half-pixel SAD. This affects motion
    // scoring only; reconstruction retains the codec's exact interpolation.
    bool nativeSad = false;
};

struct Parameters {
    int mv_num=1, mv_den=1, mv_x=0, mv_y=0;
    int ac_num=1, ac_den=1, dc_offset=0, qscale_offset=0;
    // ISO's pre-IDCT modifier: separate float products and ties-away rounding
    // follow MoshDecoder.cpp. Intra blocks ignore residual gains, not AC gain.
    float residualAmount=1.0f, lumaResidual=1.0f, colorResidual=1.0f, acGain=1.0f;
    // Repeat the edited predictive picture against the preceding edited output.
    // Encoding and motion selection still run once per source frame.
    int passes=1;
};

using MotionEditCallback = void (*)(void* user, std::uint32_t sourceVectors,
    std::uint32_t macroblockMetadata, std::uint32_t blockMetadata,
    std::uint32_t editedVectors, int codedWidth, int codedHeight, bool intra);
using SourceAnalysisCallback = void (*)(void* user,std::uint32_t sourceYuv,
                                       int codedWidth,int codedHeight);
// Submit GPU edits to the final decoded YUV picture, before presentation and
// before it becomes the next decoder reference. Source/metadata are read-only.
using FeedbackEditCallback = void (*)(void* user,std::uint32_t sourceYuv,
    std::uint32_t decodedYuv,std::uint32_t macroblockMetadata,int codedWidth,int codedHeight);
enum class ReplayMode : int { Live=0, Capture=1, Replay=2, Clear=3 };

struct FrameOptions {
    bool forceIntra=false;
    bool flipY=false;              // Flip input and output; preserve host orientation.
    std::uint32_t refreshMask=0;   // Borrowed SSBO, one int32 per macroblock; 0=none.
    // Runs once, after the default vector edit and before edited reconstruction.
    // Only editedVectors is writable. The caller submits GPU commands in the
    // current context; clean vectors/coefficients/reference history stay intact.
    MotionEditCallback editMotion=nullptr;
    void* editMotionUser=nullptr;
    // The FFGL adapter composites current live alpha separately. The lab API
    // keeps its source-alpha preservation contract unless explicitly selected.
    bool opaqueOutput=false;
    SourceAnalysisCallback analyzeSource=nullptr;
    void* analyzeSourceUser=nullptr;
    // ISO source-derived control header + local refresh choices. Never read
    // back by the codec. Zero preserves the standalone external-mask behavior.
    std::uint32_t isoControlBuffer=0;
    // Capture raw quantized descriptors + post-callback vectors on a P picture.
    // Replay applies CURRENT coefficient controls/passes against edited history.
    // Clean encoding and the live motion callback continue during replay.
    // Replay with no seed captures the first P picture; an I picture clears it.
    ReplayMode replayMode=ReplayMode::Live;
    FeedbackEditCallback editFeedback=nullptr;
    void* editFeedbackUser=nullptr;
};

struct Diagnostics {
    std::uint64_t frameCount=0;
    std::uint64_t allocatedBytes=0;
    int width=0, height=0, codedWidth=0, codedHeight=0;
    int qscaleCode=0, searchRadius=0;
    int dispatches=0, pixelDispatchX=0, pixelDispatchY=0;
    bool intra=false, halfpel=false, externalRefreshMask=false;
    bool replayed=false, replayValid=false;
    // The GPU may select exact raster repair without a CPU readback.
    bool parallelEpzsScheduled=false;
    int epzsSearchWorkgroups=0; // Actual grid count, including inactive padding.
    int epzsLanes=32;
    int epzsDispatches=0;
    // Exact table and shared OpenGL/Metal fused kernel: requested and active are separate so timing
    // collectors reject a silent reference fallback. Scalar profiles keep the reference path.
    bool quantizerTableRequested=false,quantizerTableActive=false;
    bool fusedQuantizerActive=false;
    bool parallelEncoder=false,parallelDecoder=false,inverseFused=false;
    bool combinedSkip=false,tiled=false,compact=false;
    // CPU command submission timing only. No GPU completion is waited for.
    double submissionSeconds=0;
};

struct BufferView {
    std::uint32_t name=0;
    std::uint64_t bytes=0;
};

// Internal FFGL integration profile. The default constructor retains all lab
// diagnostic stores. OpaquePlugin keeps the same rendering/state arithmetic,
// but omits alpha stores on opaque frames and unused coefficient/trace mirrors.
// Allocations remain owned by the pipeline; no public control layout changes.
enum class ProductionProfile { PreserveDiagnostics, OpaquePlugin };

class LiveMpeg2Pipeline {
public:
    LiveMpeg2Pipeline(ProcAddress loader, void* loaderUser,
                     const std::string& shaderDirectory,
                     int width, int height, const Config& config=Config{});
    LiveMpeg2Pipeline(ProcAddress loader, void* loaderUser,
                     const std::string& shaderDirectory,
                     int width, int height, const Config& config,
                     ProductionProfile profile);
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
    // Private plugin profile only: inactive FFGL output uses the captured input
    // while all source analysis, codec and temporal history still advance.
    Diagnostics processTexture(std::uint32_t input, std::uint32_t output,
                               const Parameters& parameters,const FrameOptions& options,
                               bool presentOutput);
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
    std::string quantizerVariantStatus() const;
    std::string windowsKernelStatus() const;
    bool quantizerTableActive() const noexcept;

    // Explicit diagnostic access, not used by processTexture. Caller may bind
    // for GPU consumers or test-only readback, but must not delete/modify it.
    // Names include qcoeff, block_meta, mb_meta, vectors, encoder_yuv, decoder_yuv.
    // A view expires at resize/destruction; latest-history views change by frame.
    // OpaquePlugin deliberately rejects alpha, edited_coeff and epzs_trace;
    // fused production also omits fdct. Use PreserveDiagnostics
    // when these mirrors are required.
    BufferView diagnosticBuffer(const std::string& name) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace ffglitch_shader
