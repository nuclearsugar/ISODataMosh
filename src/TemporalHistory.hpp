// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include "ISOGpuDiagnostics.h"
#include "TemporalSync.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace iso {
inline double temporalTime() noexcept {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Optional trace for actual Resolume sessions. Store only data, never leases
// or live host handles. Files are written at teardown, outside ProcessOpenGL.
struct PresentationTrace {
    struct Health {
        unsigned phase,cause,transition,completions,late,attempts;
        SourceId previous,delay,anchor,reserved;
        double active,idle,waiting,workLimit,handoffLimit,repeatEnd;
    };
    std::unique_ptr<Health[]> health;
    std::string path,healthPath;
    static constexpr unsigned limit=72000;
    std::unique_ptr<ISOPresentationInfo[]> rows;
    unsigned size=0,dropped=0;
    void start() noexcept {
        auto* dir=std::getenv("ISO_TEMPORAL_LIVE_DIR");
        if(!dir || !*dir)return;
        try {
            path=std::string(dir)+"/ISO-Temporal-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+
                "-"+std::to_string(reinterpret_cast<std::uintptr_t>(this))+".csv";
            healthPath=path+".recovery-v1.csv";
            rows.reset(new ISOPresentationInfo[limit]);
            health.reset(new Health[limit]);
            size=dropped=0;
        } catch(...) { rows.reset(); std::fputs("ISO Temporal trace allocation failed\n",stderr); }
    }
    void add(ISOPresentationInfo& r,const TemporalRecovery& a,const PresentationClock& clock) noexcept {
        if(!rows)return;
        if(size==limit){r.dropped=++dropped;return;}
        health[size]={unsigned(a.phase),unsigned(a.cause),unsigned(a.transition),a.completions,a.dropped,a.attempts,
            clock.visible,clock.delay,a.anchor,a.reserved,a.active,a.active-a.lastWork,a.transition?a.active-a.request:0.,
            a.workLimit(),a.handoffLimit(),a.repeatEnd};
        rows[size++]=r;
    }
    void finish() noexcept {
        if(!rows)return;
        if(auto* f=std::fopen(path.c_str(),"wb")){
            std::fputs("stream,source,revision,serial,reset,trigger,visible,kind,processed,sampled_source,sampled_alpha,requested_dry,selected_dry,submitted_source,evicted,capacity,pin_count,available,slot,generation,format,history_bytes,route,mode,alpha,blend,fade,copy_attempt,write_denied,capture_opportunity,capture_denied,miss,rejection,degraded,t_input,t_submit,t_completion,t_accept,copy_ms,dropped,pins\n",f);
            for(unsigned i=0;i<size;++i){
                const auto& r=rows[i];
                for(auto v:{r.stream,r.source,r.revision,r.serial,r.reset,r.trigger,r.visible,
                            uint64_t(r.kind),r.processed,r.sampled_source,r.sampled_alpha,r.requested_dry,
                            r.selected_dry,r.submitted_source,r.evicted,uint64_t(r.capacity),uint64_t(r.pin_count),
                            uint64_t(r.available),uint64_t(r.slot),r.generation,uint64_t(r.format),r.history_bytes})
                    std::fprintf(f,"%llu,",static_cast<unsigned long long>(v));
                std::fprintf(f,"%u,%u,%u,%u,%.8g,%u,%u,%u,%u,%u,%u,%u,%.9f,%.9f,%.9f,%.9f,%.7g,%u,",
                    r.route,r.mode,r.alpha,r.blend,r.fade,r.copy_attempt,r.write_denied,r.capture_opportunity,
                    r.capture_denied,r.miss,r.rejection,r.degraded,r.input_time,r.submit_time,r.completion_time,
                    r.acceptance_time,r.copy_ms,dropped);
                for(unsigned j=0;j<r.pin_count;++j)std::fprintf(f,"%s%llu",j?"|":"",static_cast<unsigned long long>(r.pins[j]));
                std::fputc('\n',f);
            }
            if(std::fclose(f))std::perror("ISO temporal trace close");
        }else std::perror("ISO temporal trace create");
        // Keep the v1 FFGL query and its CSV compatible with existing hosts.
        if(auto* f=std::fopen(healthPath.c_str(),"wb")){
            std::fputs("stream,source,revision,phase,cause,preparing,finished,late,attempts,previous,delay,anchor,reserved,active,idle,waiting,work_limit,handoff_limit,repeat_end,dropped\n",f);
            for(unsigned i=0;i<size;++i){
                const auto& r=rows[i]; const auto& a=health[i];
                std::fprintf(f,"%llu,%llu,%llu,%u,%u,%u,%u,%u,%u,%llu,%llu,%llu,%llu,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%u\n",
                    (unsigned long long)r.stream,(unsigned long long)r.source,(unsigned long long)r.revision,
                    a.phase,a.cause,a.transition,a.completions,a.late,a.attempts,(unsigned long long)a.previous,
                    (unsigned long long)a.delay,(unsigned long long)a.anchor,(unsigned long long)a.reserved,
                    a.active,a.idle,a.waiting,a.workLimit,a.handoffLimit,a.repeatEnd,dropped);
            }
            std::fclose(f);
        }
        rows.reset();health.reset();
    }
};

struct TemporalHistory {
    using Profile=std::array<std::uint64_t,9>;
    Profile profile{};
    std::array<SourceSlot,ISO_MAX_HISTORY> slots{};
    PresentationClock clock;
    TemporalRecovery recovery;
    double callbackDelta=0;
    bool defer=false, copyFault=false;
    bool preparing() const noexcept {return recovery.transition;}
    bool suspended() const noexcept {return recovery.suspended();}
    SourceId due() const noexcept {
        if(!preparing() || !clock.learned || !clock.visible)return current;
        return std::max(clock.visible,current-std::min(current,clock.delay));
    }
    void jobFinished(bool late) noexcept {
        recovery.finished(late);
        if(!row.completion_time)row.completion_time=temporalTime();
        if(late)row.rejection=ISO_REJECT_REVERSE;
    }
    void pendingJob(SourceId source) noexcept {recovery.pending(source,clock.visible);}
    void reservedJob(SourceId source) noexcept {recovery.reserved=source;}
    void selectTransition() noexcept {
        auto& a=recovery;
        if(a.anchor){
            bool protectedJob=false;
            for(unsigned i=0;i<capacity;++i){
                const auto& key=slots[i].key;
                if(key.stream==stream && key.source==a.anchor && key.revision==revision &&
                    key.pin.use_count()>1+(key.pin==display.pin)+(key.pin==extra.pin))protectedJob=true;
            }
            if(!protectedJob)a.cancelAnchor();
        }
        const auto target=dryTarget(current,clock.visible,clock.delay,clock.learned,a.anchor,false);
        row.requested_dry=target.requested;
        if(target.selected==current){display={};return;}
        const SourceId upper=a.anchor?std::min(a.anchor,target.requested):target.requested;
        const TemporalToken* next=nullptr;
        for(unsigned i=0;i<capacity;++i){
            const auto& k=slots[i].key;
            if(!k || !k.pin || k.stream!=stream || k.source<target.selected || k.source>upper)continue;
            if(!next || k.source<next->source)next=&k;
        }
        // Hold V through pressure. If V+1 was never stored it cannot come
        // back, so choose the earliest remaining delayed sample and log a gap.
        if(!next || next->source!=target.selected)row.miss=1;
        if(next)display=*next;
    }
    TemporalToken display, extra;
    unsigned capacity=4, format=0, width=0, height=0, read=0, draw=0;
    SourceId stream=0, current=0, revision=0, bytes=0;
    double progress=0, previousTime=0, interval=1./60, previousCap=-1;
    bool benchmark=false, ready=false, stall=false, fail=false, forceCpu=false, reuse=false;
    bool degraded=false, bypassing=false, observed=false, blocked=false;
    // Readout state only. These flags never gate admission or presentation.
    bool timeoutLogged=false, preparingCodec=false;
    ISOPresentationInfo row{}, published{};
    PresentationTrace trace;

    bool valid(const TemporalToken& t) const noexcept {
        return t && t.stream==stream && t.revision==revision && t.source<=current &&
            (!capacity || (t.slot<capacity && slots[t.slot].matches(t)));
    }
    // Only a completed job proves the worker is responsive. During live
    // bypass, its source may already be behind us. In that case seed a
    // recovery boundary and retain it while the next eligible job runs.
    void responsive() noexcept {
        if(!bypassing)return;
        bypassing=false;
        progress=row.input_time;
        clock.transition();
    }
    bool eligible(const TemporalToken& t,bool complete=true) noexcept {
        if(complete)row.candidate=t.source;
        if(!capacity)return true;
        if(!valid(t)){row.rejection=ISO_REJECT_TOKEN;return false;}
        if(complete)responsive();
        if(t.source<clock.visible){
            if(complete){row.rejection=ISO_REJECT_REVERSE;if(!preparing())clock.wait=true;}
            return false;
        }
        if(preparing() && t.source>due())return false;
        return true;
    }
    void accept(const TemporalToken& token) noexcept {
        responsive();
        row.candidate=token.source;
        row.acceptance_time=temporalTime();
        if(!row.completion_time)row.completion_time=row.acceptance_time;
        row.fresh=1;
        clock.wait=false;
    }
    // Exclude local display and copy references. A final CPU poll can run
    // after copying the current original even if no capture was admitted.
    SourceId oldestPending(const TemporalToken& copy={}) const noexcept {
        SourceId pending=0;
        for(unsigned i=0;i<capacity;++i){
            const auto& s=slots[i];
            if(s.key.revision!=revision || s.key.source<clock.visible)continue;
            // Reaching S on a dry draw does not retire a job still using S.
            const long local=1+(display.pin==s.key.pin)+(extra.pin==s.key.pin)+(copy.pin==s.key.pin);
            if(s.key.pin.use_count()<=local)continue;
            if(!pending || s.key.source<pending)pending=s.key.source;
        }
        return pending;
    }
    void select(const TemporalToken& wet) noexcept {
        if(!capacity)return;
        if(valid(wet) && wet.source>=clock.visible){display=wet;return;}
        // If CPU takeover failed, keep the last original actually shown.
        // Never rewind to an older processed image or release the display pin.
        if(row.route==ISO_ROUTE_CPU && recovery.phase==RecoveryPhase::Blocked &&
           display && display.source==clock.visible && display.slot<capacity &&
           slots[display.slot].matches(display)){
            row.requested_dry=clock.visible;
            return;
        }
        if(preparing()){selectTransition();return;}
        const auto target=clock.choose(current,oldestPending());
        row.requested_dry=target.requested;
        if(target.selected==current){display={};return;}
        for(unsigned i=0;i<capacity;++i)
            if(slots[i].key.source==target.selected){display=slots[i].key;return;}
        // A missing ID cannot be replaced by a nearby live frame.
        row.miss=1;
    }
};
}
