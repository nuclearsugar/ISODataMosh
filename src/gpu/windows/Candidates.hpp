// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <cstdlib>
#include <cstring>
#include <string>
#include <chrono>
#include <cstdio>
#include "KernelCandidates.hpp"

namespace iso::kernels {
inline bool requested(const char* key,const char* value="1") {
#if defined(ISO_METAL_CODECS)
    (void)key;(void)value;return false;
#else
    const char* s=std::getenv(key);
    return s && !std::strcmp(s,value);
#endif
}
// Resolve once at program creation. Standalone diagnostics retain their
// original buffers/programs. Explicit per-kernel choices take precedence.
inline bool releaseDefaults(bool production) {
    const char* profile=std::getenv("ISO_GL_PROFILE");
    return production && (!profile || !*profile || !std::strcmp(profile,"1.54.30"));
}
inline bool enabled(const char* key,bool defaults) {
    const char* value=std::getenv(key);
    return value && *value ? !std::strcmp(value,"1") : defaults;
}
inline std::string define(std::string source,const std::string& flags) {
    source.insert(source.find('\n')+1,flags);
    return source;
}
inline std::string inverse(bool edit,bool lean,int width,bool fuse) {
    std::string flags="#define ISO_LANES "+std::to_string(width)+"\n";
    if(lean)flags+="#define ISO_LEAN_PRODUCTION 1\n";
    if(fuse)flags+="#define ISO_FUSE 1\n";
    return define(edit?dec:enc,flags);
}
struct Startup {
    const char* phase;
    bool on;
    std::chrono::steady_clock::time_point start;
    explicit Startup(const char* tag,bool enabled=true):phase(tag),on(enabled && requested("ISO_GL_STARTUP")){
        if(on)start=std::chrono::steady_clock::now();
    }
    ~Startup(){
        if(on)std::fprintf(stderr,"ISO_STARTUP phase=%s cpu_ms=%.6f\n",phase,
            std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
    }
};
}
namespace iso::kernels {
inline thread_local bool asyncRoute=false;
inline thread_local bool rejected=false;
inline bool subgroupOK(bool extension,int width,int stages,int features,int lanes){
    return extension && width==32 && lanes==32 && (stages&0x20) && (features&5)==5;
}
inline std::string search(const std::string& mode,bool lean,int lanes,bool subgroup,bool count=false){
    std::string flags="#define ISO_EPZS_LANES "+std::to_string(lanes)+"\n";
    if(lean)flags+="#define ISO_LEAN_PRODUCTION 1\n";
    if(!subgroup)flags+="#define ISO_EPZS_PORTABLE 1\n";
    if(mode=="pixels")flags+="#define ISO_PIXELS 1\n";
    if(count)flags+="#define ISO_COUNT 1\n";
    flags+=mode=="half"?"#define ISO_AXIS 0\n":"#define ISO_AXIS 1\n";
    return define(mode=="reduce"||mode=="subgroup"||mode=="pixels"?isolated:batched,flags);
}
}
