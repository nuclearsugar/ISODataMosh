#pragma once
#include "GpuModCompiler.hpp"
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <memory>
#include <mutex>
#include <thread>

namespace iso {
// A graphics owner invalidates/destroys its Device or context-bound adapter
// state before handing its compiler here. An unavoidable driver build can then
// finish on a bounded retirement service without joining on the render path.
// This service belongs to one effect instance and outlives all its engines.
class GpuModCompilerRetirement final {
public:
    static constexpr std::size_t Capacity=2;
    GpuModCompilerRetirement()=default;
    GpuModCompilerRetirement(const GpuModCompilerRetirement&)=delete;
    GpuModCompilerRetirement& operator=(const GpuModCompilerRetirement&)=delete;
    ~GpuModCompilerRetirement() {
        // Final effect teardown is the sole waiting operation. Every accepted
        // item is destroyed before this thread or the containing module exits.
        {
            std::lock_guard<std::mutex> lock(mutex_);
            closing_=true;
        }
        wake_.notify_one();
        if(worker_.joinable())worker_.join();
    }
    bool canAdmit() const noexcept {return outstanding_.load(std::memory_order_acquire)<Capacity;}
    std::size_t outstanding() const noexcept {return outstanding_.load(std::memory_order_acquire);}
    // On false, compiler remains owned by the caller. Keep it and retry on a
    // later callback; do not replace/reset the last reference on that callback.
    bool retire(std::shared_ptr<GpuModCompiler>& compiler) noexcept {
        if(!compiler)return true;
        compiler->suspend();
        if(!canAdmit())return false;
        std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
        if(!lock.owns_lock()||closing_||!canAdmit())return false;
        if(!worker_.joinable()) {
            try {worker_=std::thread([this]{run();});}
            catch(...) {return false;}
        }
        queue_[tail_]=std::move(compiler);
        tail_=(tail_+1)%Capacity;++queued_;
        outstanding_.fetch_add(1,std::memory_order_release);
        lock.unlock();wake_.notify_one();return true;
    }
private:
    std::array<std::shared_ptr<GpuModCompiler>,Capacity> queue_{};
    std::size_t head_=0,tail_=0,queued_=0;
    std::atomic<std::size_t> outstanding_{0};
    std::mutex mutex_;
    std::condition_variable wake_;
    std::thread worker_;
    bool closing_=false;
    void run() noexcept {
        for(;;) {
            std::shared_ptr<GpuModCompiler> retired;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                wake_.wait(lock,[this]{return closing_||queued_!=0;});
                if(!queued_){if(closing_)return;continue;}
                retired=std::move(queue_[head_]);head_=(head_+1)%Capacity;--queued_;
            }
            retired.reset(); // May join its compiler; never holds queue mutex.
            outstanding_.fetch_sub(1,std::memory_order_release);
        }
    }
};
} // namespace iso
