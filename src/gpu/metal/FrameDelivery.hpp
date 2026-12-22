// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include "../AsyncControlQueue.hpp"
#include "../GpuCodecEngine.hpp"
#include <cstring>
#include <optional>
#include <stdexcept>
#include <utility>

namespace iso::metal {
// These older diagnostic modes wait on command buffers. FFGL reports the
// conflict once and keeps the async queue intact. Never mutate the host environment.
inline bool synchronousDiagnosticsRequested(const char* trace,const char* counters) {
    return (trace && *trace && std::strcmp(trace,"off")) ||
           (counters && !std::strcmp(counters,"1"));
}

struct Ticket {
    AsyncControlSnapshot actions{};
    std::uint64_t epoch=0,serial=0,callback=0;
    double time=0;
    int initialActive=-1;
    CodecControlState initialControl{};
    TemporalToken temporal;
    bool matches(std::uint64_t generation,std::uint64_t displayed,
                 std::uint64_t trigger,std::uint64_t reset,const Parameters& now) const {
        const auto& p=actions.parameters;
        for(unsigned i=0;i<ModBayCount;++i){
            const auto& a=p.mod(i);const auto& b=now.mod(i);
            if(a.experiment!=b.experiment || a.script.resetSerial!=b.script.resetSerial ||
               a.script.seed!=b.script.seed)return false;
        }
        return epoch==generation && serial>displayed && actions.trigger==trigger &&
            actions.reset==reset && p.resetCrossfade==now.resetCrossfade &&
            p.codec==now.codec && p.motionQuality==now.motionQuality &&
            p.codecDetail==now.codecDetail && p.behavior==now.behavior &&
            p.freezeAllState==now.freezeAllState &&
            p.mosh.captureLoopState==now.mosh.captureLoopState &&
            p.mosh.playbackLoopState==now.mosh.playbackLoopState;
    }
};

// Metadata moves in lockstep with the two IOSurface pairs. Every call is on
// the owning FFGL thread. Never advance codec history on an unready GL input.
enum class Presentation { Discard, Late, Future, Due };
class FrameDelivery {
    std::optional<Ticket> staged_,running_;
    GpuCodecResult result_{};
    bool discarded_=false,late_=false,reserved_=false;
public:
    bool canStage() const noexcept {return !staged_;}
    bool busy() const noexcept {return running_.has_value();}
    void stage(const Ticket& t) {
        if(staged_)throw std::logic_error("Metal staging overflow");
        staged_=t;
    }
    void cancelStage() noexcept {staged_.reset();}
    void clear() noexcept {cancelStage();running_.reset();result_={};discarded_=late_=reserved_=false;}
    // Metal must finish its private commands, but they never read the GL
    // history image. A rejected ticket may relinquish this lease immediately.
    void discardRunning(bool late=false) noexcept {
        if(running_){running_->temporal.pin.reset();discarded_=true;late_=late;}
    }
    // A fault after commit can leave a command in flight before submit() has
    // moved the ticket. Preserve retirement ownership even in that window.
    void quarantine(bool inFlight) noexcept {
        if(!inFlight){clear();return;}
        if(!running_)running_.emplace();
        cancelStage();
        discardRunning();
    }
    template<class Ready,class Submit>
    bool submit(Ready ready,Submit submitFrame) {
        if(running_ || !staged_ || !ready())return false;
        GpuCodecResult out{};
        submitFrame(*staged_,out);
        result_=out;running_=std::move(*staged_);staged_.reset();discarded_=late_=reserved_=false;
        return true;
    }
    // Only a completed command can be reserved. Leave its private IOSurface
    // untouched until it is due. No "delivered" credit or GL copy at reserve.
    // Recheck the displayed floor and all control generations on every draw.
    template<class Classify,class Ready,class Poll,class Finished,class Waiting,class Accept>
    bool receiveWhenDue(Classify classify,Ready ready,Poll poll,Finished finished,Waiting waiting,Accept accept) {
        if(!running_)return true;
        const auto state=discarded_?Presentation::Discard:classify(*running_);
        if(!discarded_ && (state==Presentation::Discard || state==Presentation::Late))
            discardRunning(state==Presentation::Late);
        if(state==Presentation::Future){
            if(!reserved_ && ready()){
                reserved_=true;
                finished(*running_,false);
            }
            waiting(*running_,reserved_);
            return false;
        }
        const bool received=receive([](const Ticket&){return true;},
            [&](bool publish,std::uint32_t& output){
                if(!poll(publish,output))return false;
                if(!reserved_)finished(*running_,late_);
                return true;
            },accept);
        if(!received && !discarded_)waiting(*running_,false);
        return received;
    }
    template<class Eligible,class Poll,class Accept>
    bool receive(Eligible eligible,Poll poll,Accept accept) {
        if(!running_)return true;
        if(!discarded_ && !eligible(*running_))discardRunning();
        const bool publish=!discarded_;
        std::uint32_t texture=0;
        if(!poll(publish,texture))return false;
        const auto ticket=std::move(*running_);
        running_.reset();
        if(publish){
            if(!texture)throw std::runtime_error("Completed Metal frame has no texture");
            result_.texture=texture;
            accept(ticket,result_);
        }
        return true;
    }
};
} // namespace iso::metal
