#include "GpuModCoordinator.hpp"
#include "GpuModTrace.hpp"
#include <algorithm>
#include <utility>

namespace iso {
namespace {
int programKey(int id) { return id == 0 ? 0 : id < 100 ? GpuModLegacyKey : id; }
void liveBayControls(IsoScriptControls& to,const IsoScriptControls& from) {
    to.modMix=from.modMix;
    to.deactivated=from.deactivated;
    to.disableSerial=from.disableSerial;
    to.triggerThreshold=from.triggerThreshold;
    to.burstFrames=from.burstFrames;
}
}
GpuModCoordinator::GpuModCoordinator(SourceFactory factory):factory_(std::move(factory)) {}
void GpuModCoordinator::setCompiler(std::shared_ptr<GpuModCompiler> compiler) {
    if(compiler_==compiler)return;
    if(compiler_)suspend();
    compiler_=std::move(compiler);bays_={};delivery_={};demandSignature_.clear();demand_.clear();haveReset_=false;
    traceSession_=gpuModNextTraceSession();delivery_.traceSession=traceSession_;
}
void GpuModCoordinator::appendDiagnostic(std::string message) {
    constexpr std::size_t MaximumDiagnostics=256;
    if(diagnostics_.size()<MaximumDiagnostics)diagnostics_.push_back(std::move(message));
}
void GpuModCoordinator::trace(const char* stage,unsigned bay,int id,std::uint64_t serial,
                              std::uint64_t revision,int key) noexcept {
    if(!gpuModTraceEnabled())return;
    try {appendDiagnostic(gpuModTraceLine(stage,traceSession_,bay,id,serial,revision,key));}
    catch(...) {} // Optional diagnostics cannot change a committed frame.
}
void GpuModCoordinator::suspend() noexcept {
    for(unsigned i=0;i<3;++i)if(delivery_.pendingMask&(1u<<i))
        trace("cancelled",i,bays_[i].wanted,bays_[i].serial,bays_[i].revision,programKey(bays_[i].wanted));
    if(compiler_)compiler_->suspend();
    demandSignature_.clear();demand_.clear();delivery_.pendingMask=delivery_.failedMask=0;
}
std::vector<std::string> GpuModCoordinator::takeDiagnostics() {
    auto result=std::move(diagnostics_);diagnostics_.clear();return result;
}

Parameters GpuModCoordinator::resolve(const Parameters& requested,int w,int h,
                                     std::uint64_t resetToken,bool enabled,const Activate& activate) {
    Parameters effective=requested;
    if(!compiler_){ // Explicit synchronous reference harness: all requested Mods apply now.
        delivery_.pendingMask=delivery_.failedMask=0;
        for(unsigned i=0;i<3;++i){const auto& setting=requested.mod(i);
            if(delivery_.ids[i]!=setting.experiment||delivery_.appliedSerials[i]!=setting.script.resetSerial||delivery_.seeds[i]!=setting.script.seed)
                ++delivery_.revisions[i];
            delivery_.ids[i]=delivery_.requestedIds[i]=setting.experiment;
            delivery_.appliedSerials[i]=delivery_.requestSerials[i]=setting.script.resetSerial;
            delivery_.seeds[i]=setting.script.seed;
        }
        return effective;
    }
    compiler_->poll();
    auto logs=compiler_->takeDiagnostics();
    for(auto& log:logs)appendDiagnostic(std::move(log));
    const bool retryReset=haveReset_&&resetToken_!=resetToken;
    haveReset_=true;resetToken_=resetToken;
    delivery_.pendingMask=delivery_.failedMask=0;
    std::vector<std::pair<int,std::uint64_t>> signature;
    std::array<bool,3> changed{};
    for(unsigned i=0;i<3;++i){
        auto& b=bays_[i];const auto& target=requested.mod(i);
        changed[i]=b.wanted!=target.experiment||b.serial!=target.script.resetSerial;
        const bool cancelledToActive=changed[i]&&b.wanted!=b.active.experiment&&target.experiment==b.active.experiment;
        if(changed[i]||retryReset){
            if(changed[i]&&b.wanted!=b.active.experiment&&b.wanted)
                trace("cancelled",i,b.wanted,b.serial,b.revision,programKey(b.wanted));
            b.wanted=target.experiment;b.serial=target.script.resetSerial;b.epoch=++epoch_;
            b.failed=false;b.error.clear();b.traceReady=false;b.traceDemanded=false;
            // This is the processing boundary at which a coherent request is
            // observed, not a timestamp synthesized for an earlier UI click.
            trace("request-seen",i,b.wanted,b.serial,b.revision,programKey(b.wanted));
            // Selection clears the old hold. Never inject the incoming press
            // serial into an outgoing algorithm, including short pending taps.
            b.active.script.triggerHeld=0;
        }
        if(target.experiment==b.active.experiment){
            const auto applied=b.active.script.resetSerial;
            const auto seed=b.active.script.seed;
            b.active=target;
            // Return to the running Mod cancels intent without resetting its
            // history. Subsequent slider snapshots keep this applied serial.
            b.active.script.resetSerial=(cancelledToActive||!changed[i])?applied:target.script.resetSerial;
            if(seed!=b.active.script.seed)++b.revision;
            b.failed=false;
            if(cancelledToActive)trace("active-retained",i,b.active.experiment,b.serial,b.revision,programKey(b.active.experiment));
        }else{
            liveBayControls(b.active.script,target.script);
            b.active.script.triggerHeld=0;
        }
        if(enabled&&target.experiment&&target.experiment!=b.active.experiment&&!b.failed){
            const int key=programKey(target.experiment);
            if(!b.traceDemanded){trace("demand",i,b.wanted,b.serial,b.revision,key);b.traceDemanded=true;}
            const auto found=std::find_if(signature.begin(),signature.end(),[&](const auto& k){return k.first==key;});
            if(found==signature.end())signature.emplace_back(key,b.epoch);
            else found->second=std::max(found->second,b.epoch);
        }
    }
    if(!signature.empty()){
        std::uint64_t epoch=0;for(const auto& k:signature)epoch=std::max(epoch,k.second);
        signature.insert(signature.begin(),{{GpuModMixKey,epoch},{GpuModGateKey,epoch}});
    }
    if(signature!=demandSignature_){
        std::vector<GpuModProgramRequest> demand;demand.reserve(signature.size());
        for(const auto& entry:signature){
            unsigned bay=0;
            const bool common=entry.first==GpuModMixKey||entry.first==GpuModGateKey;
            for(;bay<2;++bay){
                const auto& b=bays_[bay];
                if(common?(b.wanted&&b.wanted!=b.active.experiment&&!b.failed):programKey(b.wanted)==entry.first)break;
            }
            auto job=factory_(entry.first,bay,bays_[bay].wanted,bays_[bay].serial);
            job.retryToken=entry.second;job.traceSession=traceSession_;demand.push_back(std::move(job));
        }
        demand_=std::move(demand);demandSignature_=signature;
    }
    // A backend may skip a brief contended publication lock. Reconcile the
    // bounded immutable demand again next frame without rebuilding source.
    compiler_->setDemand(demand_);
    // Poll only once before the cutoff. A completion published after it belongs
    // to the next frame; cache hits are already visible without another poll.
    for(unsigned i=0;i<3;++i){
        auto& b=bays_[i];const auto& target=requested.mod(i);
        if(target.experiment!=b.active.experiment&&!b.failed){
            bool ready=target.experiment==0;std::string failure;
            std::uint32_t program=0,mix=0,gate=0;
            if(!ready&&enabled){
                const auto p=compiler_->lookup(programKey(target.experiment));
                const auto m=compiler_->lookup(GpuModMixKey),g=compiler_->lookup(GpuModGateKey);
                for(const auto* view:{&m,&g,&p})if(view->state==GpuModProgramState::Failed){failure=view->error;break;}
                ready=p.state==GpuModProgramState::Ready&&m.state==GpuModProgramState::Ready&&g.state==GpuModProgramState::Ready;
                program=p.program;mix=m.program;gate=g.program;
            }
            if(ready){
                if(!b.traceReady){trace("ready",i,b.wanted,b.serial,b.revision,programKey(b.wanted));b.traceReady=true;}
                if(activate(i,target,w,h,program,mix,gate,failure)){
                    b.active=target;++b.revision;
                    trace("committed",i,b.active.experiment,b.serial,b.revision,programKey(b.active.experiment));
                }
                // Empty failure means newer host intent superseded a prepared
                // candidate at the final commit cutoff. Keep the outgoing bay;
                // reconcile that new intent on the next frame without a fault.
            }
            if(!failure.empty()){
                b.failed=true;b.error=failure;
                appendDiagnostic("B"+std::to_string(i+1)+" Mod "+std::to_string(b.wanted)+
                    " request="+std::to_string(b.serial)+" preparation failed: "+failure);
            }
        }
        effective.mod(i)=b.active;
        if(b.failed)delivery_.failedMask|=std::uint8_t(1u<<i);
        else if(b.active.experiment!=target.experiment)delivery_.pendingMask|=std::uint8_t(1u<<i);
        delivery_.ids[i]=b.active.experiment;delivery_.seeds[i]=b.active.script.seed;
        delivery_.appliedSerials[i]=b.active.script.resetSerial;delivery_.revisions[i]=b.revision;
        delivery_.requestedIds[i]=target.experiment;delivery_.requestSerials[i]=target.script.resetSerial;
    }
    return effective;
}
} // namespace iso
