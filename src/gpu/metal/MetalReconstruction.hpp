// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include "MetalProfile.hpp"
#include "../GpuOptimizationLog.hpp"
#include <exception>
#include <cstdio>

namespace iso::metal {
inline std::string reconstructionMode(bool production) {
    return experiment("ISO_METAL_TILE","1",reconstructionDefault(production));
}

// Only commit a tile after the pipeline links. Each caller retains its own
// reference path and logs the actual selection after that path is ready.
template<class Link>
inline bool prepareTile(const std::string& mode,const char* feature,const char* key,Link link) {
    if(mode!="1") {
        if(mode!="reference" && mode!="0")
            GpuOptimizationLog::reject(feature,"override","unknown ISO_METAL_TILE");
        return false;
    }
    try {
        link(key);
        return true;
    } catch(const std::exception& e) {
        GpuOptimizationLog::reject(feature,key,e.what());
        std::fprintf(stderr,"ISO_VARIANT rejected=%s fallback=reference error=%s\n",key,e.what());
        return false;
    }
}
}
