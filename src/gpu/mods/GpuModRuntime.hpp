#pragma once
#include "DatamoshTypes.hpp"
#include "GpuModCompiler.hpp"
#include <cstdint>
#include <memory>
#include <string>

namespace iso {

// Every field is ivec4[width*height*4], with slots grouped by macroblock.
// xy are signed half-pixel components, z is validity, w is partition count.
// The current production Mod catalog uses one forward vector per macroblock;
// the unused three slots and every invalid slot must survive unchanged.
struct GpuModReset {
    int scriptId=0,width=0,height=0;
    uint32_t seed=1;
};

// Shared runtime owns gate clocks, physical bays, route order and all mixing.
// A provider owns only its effect state, edit RNG, and full-wet arithmetic.
// It MUST update eligible bypass state, and may never read a GPU field to CPU.
struct GpuModInvocation {
    unsigned bay=0;
    int scriptId=0,width=0,height=0;
    uint32_t inputBuffer=0,outputBuffer=0;
    // SSBO7, offset in uint32 words: Run, HasForward, Active, Triggered,
    // BurstFrame, BurstSize, AutomaticEpoch, GestureEpoch, FrameLo/Hi,
    // ActiveFrameLo/Hi. Zero buffer retains provider scalar fixture mode.
    uint32_t scheduleBuffer=0,scheduleOffset=0;
    IsoScriptControls controls=iso_script_controls_default();
    bool active=false,triggered=false;
    int burstFrame=0,burstSize=0;
    uint32_t automaticEpoch=0,gestureEpoch=0;
    uint64_t frame=0,activeFrame=0;
};

class GpuModProvider {
public:
    virtual ~GpuModProvider()=default;
    virtual bool supports(int scriptId) const noexcept=0;
    virtual bool collectsHistory(int scriptId) const noexcept=0;
    virtual bool resetBay(unsigned bay,const GpuModReset&,std::string& error)=0;
    // Isolated replacement resources. These calls are used by the asynchronous
    // production coordinator; synchronous fixtures continue using resetBay.
    virtual bool stageBay(unsigned,const GpuModReset&,const IsoScriptControls&,
                          uint32_t,std::string& error) { error="Provider cannot stage a Mod";return false; }
    virtual void commitBay(unsigned) noexcept {}
    virtual void discardBay(unsigned) noexcept {}
    // Called for every host control snapshot, even when no effect dispatch is
    // eligible. controls.deactivated is the user's gate, not probability bypass.
    // Reset follows production runtime reset; this call handles live updates.
    virtual bool updateBay(unsigned,const IsoScriptControls&,uint32_t,uint32_t,std::string&) {return true;}
    virtual bool process(const GpuModInvocation&,std::string& error)=0;
    virtual uint64_t allocatedBytes() const noexcept {return 0;}
    virtual void releaseGL() noexcept=0;
};

class GpuModRuntime final {
public:
    GpuModRuntime();
    ~GpuModRuntime();
    GpuModRuntime(const GpuModRuntime&)=delete;
    GpuModRuntime& operator=(const GpuModRuntime&)=delete;
    // Optional non-owning provider. Caller must outlive this runtime and call
    // releaseGL while the GL context is current. Native provider is owned here.
    void setLegacyProvider(GpuModProvider* provider) noexcept;
    bool supports(const Parameters&,std::string* reason=nullptr) const;
    bool initialize(std::string& error);
    bool activateBay(unsigned,const ModSettings&,int gridWidth,int gridHeight,
                     uint32_t program,uint32_t mixProgram,uint32_t gateProgram,std::string& error,
                     const GpuModIntentValidator& stillWanted = {});
    // Call once per source frame, including clean/idle frames. resetState means
    // the same clean/fresh reset passed to RuntimeBay::prepare in MoshCodec.
    bool prepare(const Parameters&,int gridWidth,int gridHeight,bool resetState,std::string& error);
    // Call only at the eligible Mods stage. hasForwardMotion=false performs no
    // customized gate/history tick. Default legacy no-forward entry behavior is
    // retained. inferForwardFromMask detects original codec presence on GPU;
    // explicit presence remains useful for actual exported forward fixtures.
    // Edits fieldBuffer in place using private ping-pong buffers. All GL state
    // touched by this runtime/provider is restored (program and SSBO slots0..7).
    bool process(uint32_t fieldBuffer,bool hasForwardMotion,std::string& error,bool inferForwardFromMask=false);
    void reset() noexcept;
    void releaseGL() noexcept;
    uint64_t allocatedBytes() const noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace iso
