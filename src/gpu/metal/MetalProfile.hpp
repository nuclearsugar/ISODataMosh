#pragma once
#include <cstring>
#include <string>

namespace iso::metal {
// A baseline run intentionally keeps the original shaders. Release enables
// only the promoted shaders, never the broader candidate experiment set.
enum class ShaderProfile { Release, Baseline, Candidate, Reference };

inline ShaderProfile shaderProfile(const char* name,bool referenceDevice) {
    if(referenceDevice || (name && !std::strcmp(name,"reference")))return ShaderProfile::Reference;
    if(!name || !*name || !std::strcmp(name,"release"))return ShaderProfile::Release;
    if(!std::strcmp(name,"candidate"))return ShaderProfile::Candidate;
    return ShaderProfile::Baseline;
}

inline const char* selectOption(ShaderProfile profile,const char* configured,
                                const char* candidate,const char* release="reference") {
    if(profile==ShaderProfile::Reference)return "reference";
    if(configured && *configured)return configured;
    if(profile==ShaderProfile::Candidate)return candidate;
    return profile==ShaderProfile::Release?release:"reference";
}

inline const char* reconstructionDefault(bool production) {
    return production?"1":"reference";
}
inline const char* mpeg2InverseDefault(bool production) {
    return production?"fused32":"reference";
}
inline const char* mpeg2SkipDefault(bool production) {
    return production?"1":"reference";
}
inline const char* mpeg4MappingDefault(bool production,bool reuse) {
    // The optional residual reuse experiment owns the IDCT slot.
    return production && !reuse?"both32":"reference";
}

// MPEG-2 preloads both originals. Commit a requested pair only when both
// replacement programs are available. A single-pass probe remains independent.
inline bool acceptInversePair(const std::string& width,const std::string& pass,
                              bool encoder,bool decoder) {
    return (width!="32" && width!="fused32") || (pass!="both" && pass!="reference") || (encoder && decoder);
}

// The two programs have distinct labels per tier. A partly compiled pair
// cannot be dispatched. Try the previous parallel kernels before the originals.
template<class Attempt>
inline std::string selectInversePair(const std::string& requested,Attempt attempt) {
    auto available=[&](const std::string& mode) {
        const bool encoder=attempt(0,mode);
        const bool decoder=attempt(1,mode);
        return acceptInversePair(mode,"both",encoder,decoder);
    };
    if(requested=="fused32" && available("fused32"))return "fused32";
    if((requested=="fused32" || requested=="32") && available("32"))return "32";
    return "reference";
}

// Evaluated in the owning Device scope, before the first dispatch.
std::string experiment(const char* key,const char* candidate="1",const char* release="reference");
const char* variantSource(const char* name);
}
