#pragma once
#include "DatamoshTypes.hpp"
#include <cstdint>
#include <memory>
#include <string>

namespace iso {
// Shared GPU source-analysis contract, consumed by both codecs and motion stage:
// std430: ivec4 flags at byte0; 16 padding bytes; dvec4 numbers at byte32;
// int selection[macroblocks] at byte64.
// flags = cutDetected, suppressCutMotion, baselineValid, residualHandoffValid.
// numbers = previousDifference, residualStartTime, motionThresholdSquared,
//           residualGain (the production float value represented as double).
// Selection bit0 = scheduled intra, bit1 = mask permits motion refresh.
// This buffer contains source-derived state and is never read by production CPU.
class GpuRefreshAnalysis final {
public:
    GpuRefreshAnalysis();
    ~GpuRefreshAnalysis();
    GpuRefreshAnalysis(const GpuRefreshAnalysis&)=delete;
    GpuRefreshAnalysis& operator=(const GpuRefreshAnalysis&)=delete;
    bool initialize(int width,int height,std::string& error);
    // Scalar scheduling is shared with the original RefreshScheduler. Only
    // procedural band IDs/random intervals are uploaded, never pixel/vector data.
    bool prepare(const Parameters&,double now,double previousTime,double deltaSeconds,
                 bool active,bool intra,bool replay,bool reset,bool newSlicePress,
                 std::string& error);
    // Called immediately after codec source conversion and before motion search.
    // sourceYuv is int32 planar 420 with independently replicated coded edges.
    bool analyze(uint32_t sourceYuv,int codedWidth,int codedHeight,std::string& error);
    // Called after the final edited reconstruction and before presentation.
    // Only decodedYuv is writable. Metadata identifies intra-refresh blocks;
    // all pixels, per-block clocks and prior displayed history stay on GPU.
    bool refreshStale(uint32_t sourceYuv,uint32_t decodedYuv,uint32_t metadata,
                      int metadataStride,int metadataIntraOffset,
                      int codedWidth,int codedHeight,std::string& error);
    uint32_t controlBuffer() const noexcept;
    uint64_t allocatedBytes() const noexcept;
    // Private diagnostic selection sampled at initialize. This does not add a
    // user-facing control or authorize a candidate on an unqualified device.
    const char* selectedVariant() const noexcept;
    const std::string& variantStatus() const noexcept;
    // Borrowed names for an untimed harness. Production never reads these
    // buffers back; Metal's four-byte production readback limit is unchanged.
    struct DiagnosticBuffers {
        uint32_t current=0,previous=0,control=0;
        int thumbnailCells=0,selectionWords=0;
    };
    DiagnosticBuffers diagnosticBuffers() const noexcept;
    void releaseGL() noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace iso
