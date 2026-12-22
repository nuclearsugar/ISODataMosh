#pragma once
#include "MetalShaderRegistry.hpp"
#include <array>
#include <stdexcept>
#include <string>

namespace iso::metal {

// Validate the private generated binding ABI before asking the driver to compile
// it. Metal has one texture table for sampled textures and storage images;
// their original OpenGL binding numbers belong to separate logical tables.
// These table sizes describe our ABI, not a query of a device's feature limits.
inline void validateShaderBindings(const Shader& shader) {
    const std::string prefix=std::string(shader.name?shader.name:"unnamed kernel")+": ";
    auto fail=[&](const std::string& detail){throw std::runtime_error(prefix+detail);};
    if(shader.resourceCount&&!shader.resources)fail("missing Metal resource metadata");
    if(shader.uniformBytes>4096)fail("Metal scalar uniform block exceeds setBytes limit");
    std::array<const char*,31> buffers{};
    std::array<const char*,MetalTextureBindingCount> textures{};
    std::array<const char*,TextureUnitCount> samplers{};
    auto reserve=[&](auto& table,std::uint32_t index,const char* name,const char* kind){
        const char* label=name?name:"unnamed resource";
        if(index>=table.size())fail(std::string("Metal ")+kind+" argument index out of private ABI range: "+std::to_string(index));
        if(table[index])fail(std::string("duplicate Metal ")+kind+" argument "+std::to_string(index)+": "+table[index]+" and "+label);
        table[index]=label;
    };
    if(shader.uniformBytes)reserve(buffers,UniformBufferIndex,"scalar uniforms","buffer");
    for(std::size_t i=0;i<shader.resourceCount;++i){
        const auto& r=shader.resources[i];
        if(r.kind!=ResourceKind::BufferSizes&&r.binding>=TextureUnitCount)
            fail(std::string("logical resource binding out of range: ")+(r.name?r.name:"unnamed resource"));
        switch(r.kind){
        case ResourceKind::StorageBuffer:
            reserve(buffers,r.metalIndex,r.name,"buffer");
            if(r.metalIndex!=r.binding)fail("storage buffer mapping differs from the generated ABI");
            break;
        case ResourceKind::BufferSizes:
            reserve(buffers,r.metalIndex,r.name,"buffer");
            if(r.binding!=BufferSizesIndex||r.metalIndex!=BufferSizesIndex||r.minimumBytes!=31*4)
                fail("invalid Metal buffer-size metadata binding");
            break;
        case ResourceKind::SampledTexture:
            reserve(textures,r.metalIndex,r.name,"texture");
            reserve(samplers,r.samplerIndex,r.name,"sampler");
            if(r.metalIndex!=r.binding||r.samplerIndex!=r.binding)
                fail("sampled texture mapping differs from the generated ABI");
            break;
        case ResourceKind::StorageImage:
            reserve(textures,r.metalIndex,r.name,"texture");
            if(r.metalIndex!=StorageImageTextureBase+r.binding)
                fail("storage image mapping differs from the generated ABI");
            break;
        default: fail("unknown Metal resource kind");
        }
    }
}

} // namespace iso::metal
