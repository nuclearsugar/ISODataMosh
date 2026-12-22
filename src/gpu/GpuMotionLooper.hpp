#pragma once

#include "MoshControls.h"
#include <cstdint>
#include <memory>
#include <string>

namespace iso {

// GPU port of the recording/playback portion of src/codec/MoshMotion.c.
// The routed field is ivec4[macroblocks*4], grouped by macroblock:
// xy=half-pixel vectors, z=source-layout validity, w=partition count. A Mod may
// synthesize MV_NULL in x despite z!=0; both kinds of missing slots survive.
// Only forward vectors are recorded, in packed int16 pairs, with the native
// 120-frame / 128-MiB capture limit and an independent pinned playback snapshot.
class GpuMotionLooper final {
public:
    GpuMotionLooper();
    ~GpuMotionLooper();
    GpuMotionLooper(const GpuMotionLooper&)=delete;
    GpuMotionLooper& operator=(const GpuMotionLooper&)=delete;

    bool initialize(std::string& error);
    // Once per source frame, including clean and idle pictures. active controls
    // Capture + Play eligibility; changeMotion controls playback, matching the
    // two distinct inputs to the native capture/apply functions.
    bool prepare(const IsoMoshControls&,int width,int height,bool active,
                 bool changeMotion,std::string& error);
    // Once at the routed Looper stage, BEFORE final grid/step/dead-zone geometry.
    // Capture always precedes donor mixing. finishAtLooper=true postpones its
    // final clamp until the caller's immediately following geometry stage;
    // false preserves the native intermediate [-4095,4095] stage boundary.
    // A missing field still consumes events and advances eligible playback.
    bool process(std::uint32_t fieldBuffer,bool hasForwardFeature,
                 bool finishAtLooper,std::string& error);

    // Schedule native-equivalent resets; applied before the next preparation.
    // clear drops recordings but preserves consumed/blocked event generations.
    void clear() noexcept;
    void reset(std::uint64_t capture,std::uint64_t playback,bool preserveCapture,
               std::uint64_t captureOnly) noexcept;
    void releaseGL() noexcept;

    // RARE CONTROL EVENT ONLY: On Trigger Play must know whether a recording
    // exists. This performs one blocking 4-byte scalar read, never image/vector
    // data. The owner calls it only on an explicit idle Play activation edge.
    // Normal frame processing performs no CPU readback. -1 indicates an error.
    int recordedCountForControlEvent(std::string& error);
    std::uint64_t controlReadbackBytes() const noexcept;
    // GPU-authoritative state: first ivec4 is {capacity, capturedCount,
    // recordingRemaining, recordingBackground}; capturedCount is byte offset 4.
    std::uint32_t stateBuffer() const noexcept;
    std::uint64_t allocatedBytes() const noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace iso
