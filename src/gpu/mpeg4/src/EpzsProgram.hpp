#pragma once
#include "EmbeddedEpzs4.hpp"
#include <string>
namespace mp4gpu {
inline std::string epzsSource(bool lean,int lanes,bool shared) {
    std::string text(optimizedEpzs);
    std::string flags;
    if(lean)flags+="#define ISO_LEAN_PRODUCTION 1\n";
    if(lanes==32)flags+="#define ISO_EPZS_LANES 32\n";
    if(shared)flags+="#define ISO_EPZS_PORTABLE 1\n";
    text.insert(text.find('\n')+1,flags);
    return text;
}
}
