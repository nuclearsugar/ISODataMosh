#pragma once
#include "MetalShaderRegistry.hpp"
#include <algorithm>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

namespace iso::metal {
// A linked/adopted program owns its lookup table. Descriptor strings live in
// the immutable generated registry. No context-global names or uniform values
// are cached, and lookup allocates nothing on the render thread.
class ProgramLocations {
    std::vector<std::pair<std::string_view,std::int32_t>> entries_;
public:
    void clear() noexcept {entries_.clear();}
    void initialize(const Shader& shader) {
        std::vector<std::pair<std::string_view,std::int32_t>> entries;
        entries.reserve(shader.uniformCount+shader.resourceCount);
        for(std::size_t i=0;i<shader.uniformCount;++i)
            entries.emplace_back(shader.uniforms[i].name,std::int32_t(i));
        for(std::size_t i=0;i<shader.resourceCount;++i)
            if(shader.resources[i].kind==ResourceKind::SampledTexture||shader.resources[i].kind==ResourceKind::StorageImage)
                entries.emplace_back(shader.resources[i].name,std::int32_t(shader.uniformCount+i));
        // Preserve the original first-match behavior if a generated descriptor
        // happens to repeat a name across uniform/resource metadata.
        std::stable_sort(entries.begin(),entries.end(),[](const auto& a,const auto& b){return a.first<b.first;});
        entries_.swap(entries);
    }
    std::int32_t find(const char* name) const noexcept {
        if(!name)return -1;
        const std::string_view key(name);
        const auto found=std::lower_bound(entries_.begin(),entries_.end(),key,
            [](const auto& item,std::string_view value){return item.first<value;});
        return found!=entries_.end()&&found->first==key?found->second:-1;
    }
};
} // namespace iso::metal
