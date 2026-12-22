#include "MoshWorker.hpp"
#include "MoshCodec.hpp"
#include <exception>
#include <utility>

namespace iso {

MoshWorker::MoshWorker() : thread_(&MoshWorker::run, this) {}

MoshWorker::~MoshWorker() {
    std::unique_ptr<FrameRequest> discarded;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
        discarded = std::move(pending_);
    }
    wake_.notify_one();
    if (thread_.joinable()) thread_.join();
}

void MoshWorker::submit(FrameRequest input) {
    auto next = std::make_unique<FrameRequest>(std::move(input));
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_ || retiring_) return;
        pending_.swap(next);
        // A superseded pending frame also provides reusable readback storage.
        // Destroy the discarded request outside the mailbox lock.
        if (next && next->rgba.capacity() >= recycledInput_.capacity())
            next->rgba.swap(recycledInput_);
    }
    wake_.notify_one();
}

std::unique_ptr<FrameResult> MoshWorker::takeLatest() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (allocationFailure_) {
        auto result = std::make_unique<FrameResult>(std::move(*allocationFailure_));
        allocationFailure_.reset();
        return result;
    }
    return std::move(completed_);
}

void MoshWorker::invalidatePresentation() noexcept {
    discardPresentation(false);
}

void MoshWorker::requestRetirement() noexcept {
    discardPresentation(true);
}

bool MoshWorker::readyToRestart() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return retiring_ && !processing_ && !stopping_;
}

bool MoshWorker::requestRestart() noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!retiring_ || processing_ || stopping_) return false;
    retiring_ = false;
    return true;
}

void MoshWorker::discardPresentation(bool retire) noexcept {
    std::unique_ptr<FrameRequest> discarded;
    std::unique_ptr<FrameResult> stale;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        ++presentationEpoch_;
        retiring_ = retire;
        // A new route may supersede retirement. It still must not reuse
        // the failed codec after a previously stuck call finally returns.
        if (retire) resetCodec_ = true;
        runningPin_.reset();
        discarded = std::move(pending_);
        stale = std::move(completed_);
        allocationFailure_.reset();
        if (discarded && discarded->rgba.capacity() >= recycledInput_.capacity())
            discarded->rgba.swap(recycledInput_);
    }
    // No GL work and no waiting for a running encode. In particular, a
    // completed CPU result cannot occupy a dry slot throughout GPU playback.
    recycleOutput(std::move(stale));
}

std::vector<uint8_t> MoshWorker::acquireInputBuffer() {
    std::lock_guard<std::mutex> lock(mutex_);
    return std::move(recycledInput_);
}

void MoshWorker::recycleInputBuffer(std::vector<uint8_t> buffer) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!stopping_ && buffer.capacity() >= recycledInput_.capacity())
            buffer.swap(recycledInput_);
    }
}

void MoshWorker::recycleOutput(std::unique_ptr<FrameResult> result) {
    if (!result) return;
    // Decoder buffers and GPU capture leases must not stay pinned in the spare
    // cache. Destructors/unrefs execute outside the mailbox mutex and never GL.
    result->releasePayload();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!stopping_ && (!recycledOutput_ ||
            result->wetRgba.capacity() >= recycledOutput_->wetRgba.capacity()))
            result.swap(recycledOutput_);
    }
}

void MoshWorker::run() {
    std::unique_ptr<MoshCodec> codec;
    for (;;) {
        std::unique_ptr<FrameRequest> request;
        std::unique_ptr<FrameResult> result;
        uint64_t epoch;
        bool resetCodec;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            wake_.wait(lock, [&] { return stopping_ || pending_ != nullptr; });
            if (stopping_) return;
            epoch = presentationEpoch_;
            processing_ = true;
            resetCodec = std::exchange(resetCodec_, false);
            request = std::move(pending_);
            runningPin_ = std::move(request->temporal.pin);
            result = std::move(recycledOutput_);
        }
        // Codec destruction and creation remain on this single worker.
        // Neither can delay rendering or overlap the previous process call.
        if (resetCodec) codec.reset();
        try {
            if (!result) result = std::make_unique<FrameResult>();
            result->resetFor(*request);
            // Constructor failures must be reported through the mailbox just
            // like processing failures; an uncaught thread exception would
            // terminate the entire host process. Retry on the next input.
            if (!codec) codec = std::make_unique<MoshCodec>();
            codec->process(*request, *result);
        } catch (const std::bad_alloc&) {
            if (result) { result->resetFor(*request); result->fail(CpuError::Memory, "Memory allocation failed"); }
        } catch (const std::exception& e) {
            if (result) {
                result->resetFor(*request);
                result->fail(codec ? CpuError::Internal : CpuError::Initialization, e.what());
            }
        } catch (...) {
            if (result) { result->resetFor(*request); result->fail(CpuError::Internal, "Unexpected codec exception"); }
        }
        if (result) {
            result->temporal = std::move(request->temporal);
            result->serial = request->serial;
            result->formatEpoch = request->formatEpoch;
            result->triggerSerial = request->triggerSerial;
            result->resetSerial = request->resetSerial;
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            processing_ = false;
            if (stopping_) return;
            if (request->rgba.capacity() >= recycledInput_.capacity())
                request->rgba.swap(recycledInput_);
            if (epoch == presentationEpoch_) {
                if (!result) {
                    allocationFailure_.emplace().resetFor(*request);
                    allocationFailure_->temporal.pin = std::move(runningPin_);
                    allocationFailure_->fail(CpuError::Memory);
                } else {
                    if (result->valid) completedJobs_.fetch_add(1, std::memory_order_relaxed);
                    result->temporal.pin = std::move(runningPin_);
                    allocationFailure_.reset();
                }
                completed_.swap(result);
            }
        }
        // Release the superseded result's decoder/lease references before
        // caching its storage, outside the mailbox lock.
        recycleOutput(std::move(result));
    }
}

} // namespace iso
