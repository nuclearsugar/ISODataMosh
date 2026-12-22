// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>

namespace iso {
// The only part that crosses threads is metadata. The render thread owns
// all GL objects. A slot holds one permanent reference, other owners pin it.
struct TemporalToken {
    std::uint64_t stream=0, source=0, revision=0, generation=0;
    unsigned slot=0;
    std::shared_ptr<int> pin;
    explicit operator bool() const noexcept { return source!=0; }
};
}

namespace iso {
using SourceId = std::uint64_t;
struct DryTarget { SourceId requested, selected; };
// No wall clock, GL, or engine state. P=0 denotes a new stream.
inline DryTarget dryTarget(SourceId current,SourceId previous,SourceId delay,
                           bool learned,SourceId pending,bool wait) noexcept {
    if(!previous)return {current,current};
    const auto target=learned ? std::max(previous,current-std::min(current,delay)) : previous;
    auto next=previous+SourceId(!wait && target>previous);
    if(pending)next=std::max(previous,std::min(next,pending));
    return {target,next};
}

struct PresentationClock {
    std::array<SourceId,32> ages{};
    unsigned count=0, cursor=0;
    SourceId visible=0, delay=0;
    bool learned=false, wait=false;
    void transition() noexcept {
        // Keep the outgoing median latched until a new delivery, including
        // consecutive profile edits with no intervening completion.
        count=cursor=0;
        wait=false;
    }
    void accepted(SourceId current,SourceId original) noexcept {
        if(!original || original>current || original<visible)return;
        ages[cursor]=current-original;
        cursor=(cursor+1)%ages.size();
        if(count<ages.size())++count;
        auto sorted=ages;
        std::sort(sorted.begin(),sorted.begin()+count);
        const auto lo=sorted[(count-1)/2], hi=sorted[count/2];
        delay=lo+(hi-lo)/2+(hi-lo)%2;
        learned=true; wait=false;
    }
    DryTarget choose(SourceId current,SourceId pending) const noexcept {
        return dryTarget(current,visible,delay,learned,pending,wait);
    }
};
inline bool stalled(double elapsed,double rate,bool intentional) noexcept {
    return !intentional && elapsed>0.250+2.0/(rate>0 ? rate : 60.);
}

// Active time advances only on connected, non-frozen host callbacks. A
// completion can advance worker health without being usable for display.
enum class RecoveryPhase : unsigned { Running, Draining, Retry, Blocked };
enum class RecoveryCause : unsigned { None, NoProgress, NoHandoff, LostSource };
struct TemporalRecovery {
    RecoveryPhase phase=RecoveryPhase::Running;
    RecoveryCause cause=RecoveryCause::None;
    double active=0, lastWork=0, request=0, phaseStart=0, period=1./60;
    double repeatEnd=0, hostPeriod=1./60;
    SourceId anchor=0, reserved=0, lastAttempt=0;
    unsigned late=0, attempts=0, completions=0, dropped=0;
    bool transition=false, paused=false, softLogged=false;
    bool suspended() const noexcept {
        return phase==RecoveryPhase::Draining || phase==RecoveryPhase::Blocked;
    }
    double workLimit() const noexcept {return std::max(2.,6.*period);}
    double handoffLimit() const noexcept {return std::max(5.,10.*period);}
    void cancelAnchor() noexcept {anchor=0;repeatEnd=0;}
    void edit(bool manualRetry) noexcept {
        // A profile change supersedes the requested image. It cannot make a
        // stalled worker healthy. Only a deliberate reset/route retry can
        // release a latched incident.
        transition=true; request=active; softLogged=false;
        cancelAnchor(); reserved=lastAttempt=0; late=attempts=0;
        if(manualRetry && phase==RecoveryPhase::Blocked){
            phase=RecoveryPhase::Draining;phaseStart=active;
        }
    }
    void advance(double dt,double host,double rate,bool pause) noexcept {
        completions=dropped=0;reserved=0;
        period=rate>0?1./rate:host;
        hostPeriod=host;
        if(!pause && !paused && dt>0)active+=dt;
        paused=pause;
        if(repeatEnd && active>=repeatEnd)cancelAnchor();
    }
    // CPU completion is measured at the worker. Classify its delivery once
    // even if an early picture must be inspected again on later callbacks.
    void finished(bool behind) noexcept {
        ++completions;lastWork=active;
        classify(behind);
    }
    void classify(bool behind) noexcept {
        if(behind){++dropped; if(transition && !anchor && late<2)++late;}
        else late=0;
    }
    void pending(SourceId s,SourceId visible) noexcept {
        if(!s || !transition || suspended() || anchor || s<visible || late<2 ||
           attempts>=2 || (attempts && visible<=lastAttempt))return;
        ++attempts;late=0;anchor=lastAttempt=s;
        if(s==visible)startRepeat();
    }
    void startRepeat() noexcept {
        if(!repeatEnd)repeatEnd=active+std::clamp(4*hostPeriod,.050,.150);
    }
    void presented(SourceId s,bool fresh) noexcept {
        if(!fresh){
            if(anchor && s==anchor)startRepeat();
            if(anchor && s>anchor)cancelAnchor();
            return;
        }
        transition=softLogged=false; lastWork=active;
        phase=RecoveryPhase::Running;cause=RecoveryCause::None;
        cancelAnchor();late=attempts=0;reserved=lastAttempt=0;
    }
    RecoveryCause overdue() const noexcept {
        if(paused || suspended())return RecoveryCause::None;
        if(active-lastWork>=workLimit())return RecoveryCause::NoProgress;
        if((transition && active-request>=handoffLimit()) ||
           (phase==RecoveryPhase::Retry && active-phaseStart>=handoffLimit()))
            return RecoveryCause::NoHandoff;
        return RecoveryCause::None;
    }
    void fail(RecoveryCause why) noexcept {
        if(suspended())return;
        cancelAnchor();late=0;reserved=0;
        if(phase==RecoveryPhase::Retry){phase=RecoveryPhase::Blocked;return;}
        cause=why;phase=RecoveryPhase::Draining;phaseStart=active;
    }
    void retry() noexcept {
        phase=RecoveryPhase::Retry;
        request=phaseStart=lastWork=active;
    }
};

// A slot's token contains no GL names. Multiple references count as one
// occupied image. Reuse never changes a token held by another thread.
struct SourceSlot {
    TemporalToken key;
    double arrival=0;
    unsigned texture=0;
    bool pinned() const noexcept { return key.pin.use_count()>1; }
    bool matches(const TemporalToken& t) const noexcept {
        return t && key.source==t.source && key.stream==t.stream && key.slot==t.slot &&
            key.generation==t.generation && t.pin && t.pin==key.pin;
    }
};
inline int reserveSource(const SourceSlot* slots,unsigned capacity) noexcept {
    int oldest=-1;
    for(unsigned i=0;i<capacity;++i){
        if(slots[i].pinned())continue;
        if(!slots[i].key)return int(i);
        if(oldest<0 || slots[i].key.source<slots[oldest].key.source)oldest=int(i);
    }
    return oldest;
}
}
