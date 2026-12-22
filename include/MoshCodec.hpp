#pragma once

#include "DatamoshTypes.hpp"
#include <memory>

namespace iso {

// Synchronous codec engine. One worker thread owns one instance. No OpenGL or
// host calls are made here. Native tests exercise this same production engine.
class MoshCodec {
public:
    MoshCodec();
    ~MoshCodec();
    MoshCodec(const MoshCodec&) = delete;
    MoshCodec& operator=(const MoshCodec&) = delete;
    // Convenience API for callers that retain their source frame.
    FrameResult process(const FrameRequest& input);
    // Worker hot path. Reuses result storage. GPU output owns decoded YUV
    // images and the matching alpha lease/compact bytes. Idle output retains
    // a full capture lease, or transfers the captured CPU RGBA allocation.
    // CPU and exact planar input may alternate without resetting history.
    void process(FrameRequest& input, FrameResult& result);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace iso
