#pragma once
#include "MetalShaderRegistry.hpp"
#include "EmbeddedMetalEpzs.hpp"
#include "EmbeddedMetalEpzs4.hpp"
#include <array>
#include <cstring>
#include <stdexcept>
#include <string>

namespace iso::metal::epzs {
enum class Mode { Automatic, Shared, Reference, Invalid };

inline Mode requested(const char* value) noexcept {
    if(!value || !*value || !std::strcmp(value,"auto")) return Mode::Automatic;
    if(!std::strcmp(value,"shared")) return Mode::Shared;
    if(!std::strcmp(value,"reference")) return Mode::Reference;
    return Mode::Invalid;
}

// Alternate pipelines retain the reference's exact uniform layout, resource
// indices, phase label and profiler key. Pipeline caches key by stable address.
struct Options {
    bool mpeg4=false;
    const Shader* original=nullptr;
    Shader shared{},simd{};
};
inline const auto& options() {
    static const auto table=[] {
        constexpr auto m2=sizeof(variants)/sizeof(variants[0]);
        constexpr auto m4=sizeof(epzs4::variants)/sizeof(epzs4::variants[0]);
        std::array<Options,m2+m4> result{};
        std::size_t n=0;
        const Shader* base=shaderRegistry(n);
        auto add=[&](std::size_t i,const auto& text,bool mpeg4) {
            for(std::size_t j=0;j<n;++j) if(!std::strcmp(base[j].name,text.sourceName)) {
                auto& row=result[i];
                row.original=base+j;
                row.mpeg4=mpeg4;
                row.shared=row.simd=base[j];
                row.shared.msl=text.shared;
                row.simd.msl=text.simd;
                break;
            }
        };
        for(std::size_t i=0;i<m2;++i)add(i,variants[i],false);
        for(std::size_t i=0;i<m4;++i)add(m2+i,epzs4::variants[i],true);
        return result;
    }();
    return table;
}
inline const Options* lookup(const Shader* original) {
    if(!original || !original->name || (std::strncmp(original->name,"mpeg2/epzs_motion",17) && std::strncmp(original->name,"mpeg4/live_epzs",15)))return nullptr;
    for(const auto& row:options()) if(row.original==original)return &row;
    return nullptr;
}
inline bool usesSimd(const Shader& s) noexcept {
    for(const auto& v:variants)if(v.simd && s.msl==v.simd)return true;
    for(const auto& v:epzs4::variants)if(v.simd && s.msl==v.simd)return true;
    return false;
}
inline const char* label(const Options& o,const Shader* s) noexcept {
    return s==&o.simd?"simd":s==&o.shared?"shared":"reference";
}
struct Choice {
    const Shader* program;
    std::string reason;
};
// Only a single full SIMD group may replace the shared workgroup reduction.
// The callback creates and validates the actual candidate pipeline before
// returning its execution width. No assumption based on a device name.
template<class Build>
Choice select(const Options& o,Mode mode,bool supportsSimd,Build&& build) {
    if(!o.original)throw std::runtime_error("Missing reference Metal EPZS descriptor");
    if(mode==Mode::Reference)return {o.original,"reference override"};
    if(mode==Mode::Invalid)return {o.original,"unrecognized EPZS override"};
    std::string detail;
    if(mode==Mode::Automatic && supportsSimd && o.simd.msl && o.simd.localSize[0]==32) {
        try {
            if(build(o.simd)==32)return {&o.simd,"32 threads, single SIMD group"};
            detail="SIMD width differs from threadgroup. ";
        } catch(const std::exception& e) {
            detail=std::string("SIMD pipeline rejected: ")+e.what()+". ";
        }
    }
    try {
        build(o.shared);
        return {&o.shared,detail+(mode==Mode::Shared?"shared override":"shared workgroup sum")};
    } catch(const std::exception& e) {
        return {o.original,detail+"shared pipeline rejected: "+e.what()};
    }
}
} // namespace iso::metal::epzs
