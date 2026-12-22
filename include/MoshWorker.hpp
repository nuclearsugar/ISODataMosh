#pragma once

#include "DatamoshTypes.hpp"
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

namespace iso {

// Bounded latest-frame mailboxes: at most one pending input and one completed
// output, in addition to the frame currently being processed. submit() never
// waits for encoding or decoding. Destruction joins the worker before unload.
class MoshWorker {
public:
    MoshWorker();
    ~MoshWorker();
    MoshWorker(const MoshWorker&) = delete;
    MoshWorker& operator=(const MoshWorker&) = delete;
    void submit(FrameRequest input);
    std::unique_ptr<FrameResult> takeLatest();
    // Drop presentation ownership across a revision change. Keep codec
    // lifetime and the codec's own profile/Looper rules independent.
    void invalidatePresentation() noexcept;
    // Recovery never waits for the codec. Retire its outstanding deliveries,
    // poll until the current call returns, then reopen admission for a retry.
    void requestRetirement() noexcept;
    bool readyToRestart() const noexcept;
    bool requestRestart() noexcept;
    // Includes valid completions replaced in the mailbox before display.
    uint64_t completedJobs() const noexcept { return completedJobs_.load(std::memory_order_relaxed); }
    std::vector<uint8_t> acquireInputBuffer();
    void recycleInputBuffer(std::vector<uint8_t> buffer);
    void recycleOutput(std::unique_ptr<FrameResult> result);
private:
    void run();
    void discardPresentation(bool retire) noexcept;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::unique_ptr<FrameRequest> pending_;
    std::unique_ptr<FrameResult> completed_;
    // Inline fallback if even the result envelope cannot be allocated. Retain
    // the same generation tags so obsolete failures can still be rejected.
    std::optional<FrameResult> allocationFailure_;
    uint64_t presentationEpoch_ = 0;
    std::atomic<uint64_t> completedJobs_{0};
    bool processing_ = false, retiring_ = false, resetCodec_ = false;
    // Separate the running job's pin from its immutable source identity so
    // the render thread can cancel a delivery during a long encode.
    std::shared_ptr<int> runningPin_;
    // Bounded storage caches; no codec work or large allocation under mutex_.
    std::vector<uint8_t> recycledInput_;
    std::unique_ptr<FrameResult> recycledOutput_;
    bool stopping_ = false;
    std::thread thread_;
};

} // namespace iso
