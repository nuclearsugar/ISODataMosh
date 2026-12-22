// SPDX-License-Identifier: LGPL-2.1-or-later
// Included once by ISODatamosh.cpp. All operations here are on the FFGL GL
// thread. No history texture is visible to a codec or a background worker.
void ISODatamosh::releaseHistory() {
    auto& h=history_;
    h.display={}; h.extra={}; temporalWet_={}; temporalCurrent_={};
    for(auto& slot:h.slots){
        if(slot.texture)glDeleteTextures(1,&slot.texture);
        slot={};
    }
    if(h.read)glDeleteFramebuffers(1,&h.read);
    if(h.draw)glDeleteFramebuffers(1,&h.draw);
    h.read=h.draw=0; h.bytes=0; h.ready=false;
}

void ISODatamosh::newPresentationRevision() {
    auto& h=history_;
    ++h.revision;
    h.timeoutLogged=false;
    h.clock.transition();
    h.progress=h.row.input_time;
    temporalWet_={};
    outputReady_=false;
    moshCapturePending_=true;
    for(auto& r:readbacks_)r.request={};
    cpuReserved_.reset();
    if(worker_){
        if(h.row.route==ISO_ROUTE_CPU && h.suspended())worker_->requestRetirement();
        else worker_->invalidatePresentation();
        cpuCompletions_=worker_->completedJobs();
    }
    cpuLastDisplay_=h.recovery.active;
#if defined(__APPLE__) && defined(ISO_METAL_CODECS)
    cancelMetalStage();
    metalFrames_.discardRunning();
#endif
}

void ISODatamosh::degradeHistory(const char* reason) {
    auto& h=history_;
    if(!h.degraded){
        char line[192];
        std::snprintf(line,sizeof(line),"ISO DataMosh temporal sync: clean bypass (%s), stream=%llu source=%llu",
            reason,(unsigned long long)h.stream,(unsigned long long)h.current);
        FFGLLog::LogToHost(line);
    }
    h.degraded=h.bypassing=true;
    h.recovery={};
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
    // Retire the displayed worker lease and orphan the old pending pins
    // once. Continue polling and admitting new work throughout bypass.
    if(computeFormat_ && windowsGpu_)invalidateWindowsGpu(false);
#endif
    newPresentationRevision();
    h.clock={};
    h.display={}; h.extra={};
    h.row.degraded=1;
    h.row.fresh=0;
}

// Reallocate only at a stream boundary or after a failed allocation. Color
// channels, alpha, precision, and sRGB encoding are preserved by the raw blit.
bool ISODatamosh::allocateHistory() {
    auto& h=history_;
    if(h.ready || !h.capacity)return true;
    glGenFramebuffers(1,&h.read);
    glGenFramebuffers(1,&h.draw);
    if(!h.read || !h.draw)return false;
    glActiveTexture(GL_TEXTURE0);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,h.draw);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    for(unsigned i=0;i<h.capacity;++i){
        auto& s=h.slots[i];
        s.key.pin=std::make_shared<int>(0);
        glGenTextures(1,&s.texture);
        if(!s.texture)return false;
        glBindTexture(GL_TEXTURE_2D,s.texture);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D,0,h.format,h.width,h.height,0,GL_RGBA,GL_FLOAT,nullptr);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,s.texture,0);
        if(!glChecks_.complete(GL_DRAW_FRAMEBUFFER,"history-storage"))return false;
        if(i==0){
            unsigned bits=0;
            for(GLenum channel:{GL_TEXTURE_RED_SIZE,GL_TEXTURE_GREEN_SIZE,GL_TEXTURE_BLUE_SIZE,GL_TEXTURE_ALPHA_SIZE}){
                GLint n=0;glGetTexLevelParameteriv(GL_TEXTURE_2D,0,channel,&n);bits+=unsigned(n);
            }
            h.bytes=std::uint64_t(h.width)*h.height*((bits+7)/8)*h.capacity;
            if(!bits || glChecks_.check("history-format"))return false;
        }
    }
    h.ready=true;
    return true;
}

bool ISODatamosh::beginHistory(const FFGLTextureStruct& t,const iso::TemporalHistory::Profile& profile,
                               uint64_t trigger,uint64_t reset,double time) {
    auto& h=history_;
    auto& r=h.row;
    r={};r.input_time=time;r.reset=reset;r.trigger=trigger;
    r.capacity=h.capacity;r.route=unsigned(profile[0]);
    r.fallback=r.route==ISO_ROUTE_CPU && computePreference_;
    r.width=t.Width;r.height=t.Height;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D,t.Handle);
    GLint format=0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_INTERNAL_FORMAT,&format);
    if(glChecks_.check("history-input") || !format)return false;
    r.format=unsigned(format);
    const bool boundary=historyDisconnected_.exchange(false) || !h.observed ||
        h.width!=t.Width || h.height!=t.Height || h.format!=unsigned(format);
    if(boundary){
        releaseHistory();
        h.width=t.Width;h.height=t.Height;h.format=unsigned(format);h.current=0;
        ++h.stream;h.clock={};h.previousTime=0;h.interval=1./60;h.observed=true;
        h.degraded=h.bypassing=false;
    }
    h.callbackDelta=0;
    h.copyFault=false;
    if(h.previousTime>0 && time>h.previousTime){
        const double elapsed=time-h.previousTime;
        if(elapsed>std::max(.25,4*h.interval))h.progress=time;
        else h.callbackDelta=elapsed;
        h.interval=.9*h.interval+.1*std::clamp(elapsed,1./240,.1);
    }
    h.previousTime=time;
    h.blocked=!processingGeometry_.valid();
    r.source=++h.current;r.stream=h.stream;
    h.extra=h.reuse?temporalCurrent_:iso::TemporalToken{};
    temporalCurrent_={};
    if(boundary || profile!=h.profile){
        // Profile fields 1..3 are Codec, Motion Quality and Codec Quality.
        // A startup, reset or route change alone is not a codec change.
        h.preparingCodec=!boundary && (profile[1]!=h.profile[1] ||
            profile[2]!=h.profile[2] || profile[3]!=h.profile[3] ||
            (h.preparingCodec && profile[0]==h.profile[0]));
        const bool requested=profile[8]!=h.profile[8] || profile[7]!=h.profile[7] ||
            !std::equal(profile.begin()+1,profile.begin()+7,h.profile.begin()+1);
        // A confirmed GPU failure switches the actual route even when the
        // Engine Type preference stays GPU. Give the new worker its own
        // deadlines, keeping the stream's visible floor and learned delay.
        const bool routeChanged=profile[0]!=h.profile[0];
        if(boundary || routeChanged || !h.capacity)h.recovery={};
        if(!boundary && h.capacity && (requested || routeChanged))
            h.recovery.edit(profile[7]!=h.profile[7] || profile[6]!=h.profile[6]);
        if(!boundary && routeChanged && r.fallback)
            FFGLLog::LogToHost("ISO DataMosh temporal sync: GPU fallback, preparing CPU on source timeline");
        h.profile=profile;
        newPresentationRevision();
    }
    r.revision=h.revision;
    r.injected=h.fail || h.forceCpu || h.stall || h.reuse || h.defer;
    return true;
}

void ISODatamosh::storeHistory(const FFGLTextureStruct& t,double rate,bool intentional) {
    auto& h=history_;auto& r=h.row;
    if(!h.capacity){
        temporalCurrent_={h.stream,h.current,h.revision,0,0,{}};
        return;
    }
    // Deliberate holds are not service outages. A long gap between actual
    // host calls is not evidence of a stalled worker either.
    if(intentional || r.fresh || rate!=h.previousCap)h.progress=r.input_time;
    h.previousCap=rate;
    if(h.fail){
        if(!h.degraded || h.ready)degradeHistory("injected allocation failure");
        releaseHistory();r.write_denied=1;r.degraded=1;
        return;
    }
    // Check host metadata before narrowing it to GLsizei. Rejected codec
    // sizes must retain the existing geometry warning, even on tiny test FBOs.
    if(h.blocked){
        GLint w=0,height=0;
        glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,t.Handle);
        glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&w);
        glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&height);
        if(t.Width>unsigned(w) || t.Height>unsigned(height)){
            r.degraded=1;return;
        }
    }
    try {
        if(!allocateHistory())throw std::bad_alloc();
    }catch(...){
        releaseHistory();
        if(!h.degraded)degradeHistory("history allocation failed");
        r.write_denied=1;r.degraded=1;
        glChecks_.check("history-allocation");return;
    }
    r.history_bytes=h.bytes;
    if(!outputReady_)temporalWet_={};
    if(h.bypassing)h.display={};
    else if(h.degraded && !h.display && !temporalWet_)r.requested_dry=h.current;
    else h.select(temporalWet_);
    // The selection now holds the relevant pin, before any eviction. Only
    // this GL context ever uses the history; same-context command ordering
    // protects a texture after its final draw without CPU fences or waits.
    for(unsigned i=0;i<h.capacity;++i)
        if(h.slots[i].pinned())r.pins[r.pin_count++]=h.slots[i].key.source;
    r.available=h.capacity-r.pin_count;
    const int index=iso::reserveSource(h.slots.data(),h.capacity);
    if(index<0){
        r.write_denied=1;r.rejection=ISO_REJECT_NO_SLOT;
        if(!h.display && h.clock.visible){
            for(const auto& s:h.slots)if(s.key.source==h.clock.visible)h.display=s.key;
        }
        return;
    }
    auto& slot=h.slots[index];
    r.copy_attempt=1;
    r.evicted=slot.key.source;
    const auto begin=iso::temporalTime();
    glDisable(GL_DITHER);
    glDisable(GL_COLOR_LOGIC_OP);
    glBindFramebuffer(GL_READ_FRAMEBUFFER,h.read);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,t.Handle,0);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,h.draw);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,slot.texture,0);
    const bool complete=glChecks_.complete(GL_READ_FRAMEBUFFER,"history-read") &&
        glChecks_.complete(GL_DRAW_FRAMEBUFFER,"history-write");
    if(complete)glBlitFramebuffer(0,0,t.Width,t.Height,0,0,t.Width,t.Height,GL_COLOR_BUFFER_BIT,GL_NEAREST);
    // Never retain a borrowed GL handle, even on a failed copy.
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,0,0);
    const auto error=glChecks_.check("history-copy");
    r.copy_ms=(iso::temporalTime()-begin)*1000.;
    if(!complete || error){
        slot.key.source=0;r.write_denied=1;
        if(h.display && h.display.slot<h.capacity &&
           h.slots[h.display.slot].matches(h.display)){
            h.copyFault=true;
        }else degradeHistory("history copy failed");
        return;
    }
    auto& key=slot.key;
    ++key.generation;key.stream=h.stream;key.source=h.current;
    key.slot=unsigned(index);key.revision=h.revision;
    slot.arrival=r.input_time;
    temporalCurrent_=key;
    if(!h.display)h.display=key;
    // The first stored original after live bypass is safe to hold even if
    // the CPU has not completed a job. Start the handoff deadline here.
    if(h.bypassing && r.route==ISO_ROUTE_CPU){
        h.responsive();
        r.requested_dry=h.current;
        h.degraded=false;
        h.recovery={};
        h.recovery.edit(false);
        cpuLastDisplay_=0;
        FFGLLog::LogToHost("ISO DataMosh temporal sync: source history restored, waiting for CPU");
        publishEngineStatus();
    }
}

// The short watchdog is a display notification. Long watchdogs operate on
// backend health and the first usable handoff independently of dry motion.
void ISODatamosh::checkTemporalHealth(double rate,bool intentional){
    auto& h=history_; auto& a=h.recovery; auto& r=h.row;
    const bool cpu=r.route==ISO_ROUTE_CPU;
    if(!h.capacity || h.blocked || h.bypassing || (!cpu && (computeFailed_ || computeFallbackLatched_)) ||
       r.fresh || intentional || a.suspended())return;
    const bool held=outputReady_ && wetTexture_ && displayedTrigger_==r.trigger &&
        displayedReset_==r.reset && h.valid(temporalWet_) && temporalWet_.source>=h.clock.visible;
    if(iso::stalled(r.input_time-h.progress,rate>0?rate:1./h.interval,false)){
        if(held && !h.timeoutLogged){
            h.timeoutLogged=true;
            FFGLLog::LogToHost(cpu ? "ISO DataMosh temporal sync: CPU timeout, holding last matched frame" :
                "ISO DataMosh temporal sync: GPU timeout, holding last matched frame");
            publishEngineStatus();
        }else if(!held && !a.softLogged){
            a.softLogged=true;
            FFGLLog::LogToHost(cpu ? "ISO DataMosh temporal sync: still preparing CPU, preserving source timeline" :
                "ISO DataMosh temporal sync: still preparing GPU, preserving source timeline");
            publishEngineStatus();
        }
    }
    auto cause=h.copyFault?iso::RecoveryCause::LostSource:a.overdue();
    // A busy CPU mailbox can still complete frames while an upload has
    // stopped advancing. Do not let that mask a permanent delivery failure.
    if(cpu && cause==iso::RecoveryCause::None && !a.transition &&
       a.phase==iso::RecoveryPhase::Running && a.active-cpuLastDisplay_>=a.handoffLimit())
        cause=iso::RecoveryCause::NoHandoff;
    if(cause==iso::RecoveryCause::None)return;
    a.fail(cause);
    if(cpu)retireCpuJobs();
    const char* reason=cause==iso::RecoveryCause::LostSource?"history copy":
        cause==iso::RecoveryCause::NoHandoff?"no usable handoff":
        computeRetiring_?"format retirement":(!cpu && !computeFormat_)?"format setup":
        r.capture_denied?"capture denied":lastSubmittedSerial_>displayedSerial_?"completion":"admission";
    char message[256];
    std::snprintf(message,sizeof(message),
        "ISO DataMosh temporal sync: %s stage=%s stream=%llu revision=%llu idle=%.3f visible=%llu output=%s engine=%s",
        a.suspended() && a.phase==iso::RecoveryPhase::Blocked?"recovery blocked":"recovering",reason,
        (unsigned long long)h.stream,(unsigned long long)h.revision,a.active-a.lastWork,
        (unsigned long long)h.clock.visible,held?"held pair":"delayed source",cpu?"CPU":"GPU");
    FFGLLog::LogToHost(message);
    publishEngineStatus();
}

// No driver waits, context destruction or thread joins from the watchdog.
// Draining only non-displayed jobs lets an indefinite stall keep a valid
// pair. A blocked instance stays latched until an explicit retry.
void ISODatamosh::serviceTemporalRecovery(){
    auto& h=history_; auto& a=h.recovery;
    if(!a.suspended() || a.paused)return;
    const bool cpu=h.row.route==ISO_ROUTE_CPU;
    bool drained=false;
    if(cpu){
        if(a.phase==iso::RecoveryPhase::Blocked)return;
        // No worker join, codec teardown, positive fence wait, or texture
        // invalidation on the render thread. Late output is quarantined.
        drained=!worker_ || worker_->readyToRestart();
    }else{
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
    drained=windowsGpu_ && windowsGpu_->drainPending();
#elif defined(__APPLE__) && defined(ISO_METAL_CODECS)
    drained=drainMetalRecovery();
#else
    drained=true;
#endif
    }
    if(a.phase==iso::RecoveryPhase::Blocked)return;
    if(a.active-a.phaseStart>=a.workLimit()){
        a.phase=iso::RecoveryPhase::Blocked;
        FFGLLog::LogToHost(cpu ? "ISO DataMosh temporal sync: CPU recovery blocked during retirement, holding last safe frame" :
            "ISO DataMosh temporal sync: recovery blocked during retirement, reset or reselect engine when safe");
        publishEngineStatus();
        return;
    }
    if(!drained || h.defer || h.stall)return;
    if(cpu){
        if(worker_ && !worker_->requestRestart())return;
        compatibilityInitialActive_=int(logicalActive_);
        cpuLastDisplay_=a.active;
    }else{
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
    if(!windowsGpu_->restartCodec(windowsGeneration_+1))return;
    ++windowsGeneration_;
    windowsDeliveredModRevisions_={};
    compatibilityInitialActive_=int(logicalActive_);
#elif defined(__APPLE__) && defined(ISO_METAL_CODECS)
    if(!restartMetalRecovery())return;
#endif
    }
    a.retry();
    h.progress=h.row.input_time;
    moshCapturePending_=true;
    nextCapture_.reset();
    FFGLLog::LogToHost(cpu ? "ISO DataMosh temporal sync: CPU safely retired, one recovery attempt" :
        "ISO DataMosh temporal sync: safe retirement complete, one recovery attempt");
    publishEngineStatus();
}

FFGLTextureStruct ISODatamosh::presentationSource(const FFGLTextureStruct& live,bool& wet) {
    auto& h=history_;auto& r=h.row;
    if(h.capacity && wet && (!h.valid(temporalWet_) || temporalWet_.source<h.clock.visible)){
        wet=false;outputReady_=false;r.rejection=ISO_REJECT_TOKEN;
    }
    if(wet && h.capacity)h.display=temporalWet_;
    if(!wet && h.bypassing){
        h.display=temporalCurrent_;
        r.degraded=1;
    }
    const bool paired=h.capacity && h.display && h.display.slot<h.capacity &&
        h.slots[h.display.slot].matches(h.display) && h.display.source>=h.clock.visible;
    if(h.capacity && !paired){
        wet=false;
        if(!h.degraded && !h.blocked)degradeHistory("missing original");
        r.degraded=1;
    }
    r.sampled_source=r.sampled_alpha=paired?h.display.source:h.current;
    r.visible=wet?temporalWet_.source:r.sampled_source;
    r.processed=wet?temporalWet_.source:0;r.processed_reset=wet?displayedReset_:0;
    r.selected_dry=wet?0:r.visible;
    r.serial=wet?displayedSerial_:0;
    r.wet_texture=wet?wetTexture_:0;r.wet_width=wet?width_:0;r.wet_height=wet?height_:0;
    r.kind=wet?(r.fresh?ISO_DRAW_FRESH:ISO_DRAW_HELD):(r.degraded?ISO_DRAW_BYPASS:ISO_DRAW_DRY);
    r.revision=h.revision;r.retiring=computeRetiring_;r.fences=computeRetirementFence_?1u:0u;
    if(!paired)return live;
    r.slot=h.display.slot;r.generation=h.display.generation;
    return {h.width,h.height,h.width,h.height,h.slots[h.display.slot].texture};
}

void ISODatamosh::publishPresentation() {
    auto& h=history_;auto& r=h.row;
    r.degraded|=h.degraded && r.kind!=ISO_DRAW_FRESH;
    r.scheduler.struct_size=sizeof(r);
    r.scheduler.abi_version=ISO_GPU_DIAGNOSTICS_ABI_VERSION;
    r.presentation_version=ISO_PRESENTATION_VERSION;
    h.trace.add(r,h.recovery,h.clock);
    const bool recovering=h.recovery.phase!=iso::RecoveryPhase::Running;
    const bool preparing=h.preparing() || h.recovery.softLogged;
    h.recovery.presented(r.visible,r.kind==ISO_DRAW_FRESH);
    if(r.kind==ISO_DRAW_FRESH){
        if(r.route!=ISO_ROUTE_CPU){
            ++stats_.accepted; ++stats_.gpuOutputFrames;
            recordDelivery(logicalActive_);
        }
        if(r.route==ISO_ROUTE_CPU)cpuLastDisplay_=h.recovery.active;
        if(recovering)FFGLLog::LogToHost(r.route==ISO_ROUTE_CPU ?
            "ISO DataMosh temporal sync: recovered, matched CPU presentation resumed" :
            "ISO DataMosh temporal sync: recovered, matched GPU presentation resumed");
        else if(preparing && r.route==ISO_ROUTE_CPU && r.fallback)
            FFGLLog::LogToHost("ISO DataMosh temporal sync: matched CPU fallback frame presented");
        h.clock.accepted(h.current,r.visible);
        h.progress=iso::temporalTime();
        const bool refreshLabel=recovering || preparing || h.timeoutLogged || h.degraded || h.preparingCodec;
        h.preparingCodec=false;
        if(h.timeoutLogged){
            h.timeoutLogged=false;
            FFGLLog::LogToHost(r.route==ISO_ROUTE_CPU ?
                "ISO DataMosh temporal sync: CPU timeout recovered, fresh frame presented" :
                "ISO DataMosh temporal sync: GPU timeout recovered, fresh frame presented");
        }
        if(h.degraded){
            h.degraded=false;
            FFGLLog::LogToHost("ISO DataMosh temporal sync: recovered, matched presentation resumed");
        }
        if(refreshLabel)publishEngineStatus();
    }
    h.clock.visible=r.visible;
    // Even unbuffered bypass is a real visible ID. Pending pictures may
    // never step behind it. Resume from the first protected boundary.
    if(r.kind==ISO_DRAW_BYPASS && !r.generation)h.display={};
    h.published=r;
    if(!r.processed || h.degraded)publishEngineStatus();
}
