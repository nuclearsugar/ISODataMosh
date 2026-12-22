#pragma once
#include <cstddef>
#include <cstdint>

namespace iso::metal {
// This metadata describes the generated MSL binding ABI, not the host FFGL API.
// Buffer 30 carries scalar uniforms. Buffer 0..7 retain the existing SSBO slots.
enum class ScalarKind : std::uint8_t { Int, UInt, Float };
struct Uniform {
    const char* name;
    std::uint32_t offset;
    std::uint32_t components;
    std::uint32_t arrayCount;
    std::uint32_t arrayStride;
    ScalarKind kind;
};
enum class ResourceKind : std::uint8_t { StorageBuffer, SampledTexture, StorageImage, BufferSizes };
struct Resource {
    const char* name;
    ResourceKind kind;
    std::uint32_t binding;
    std::uint32_t metalIndex;
    std::uint32_t samplerIndex;
    std::uint32_t minimumBytes;
};
struct Shader {
    const char* name;
    std::uint64_t sourceHash;
    const char* glsl;
    const char* msl;
    const Uniform* uniforms;
    std::size_t uniformCount;
    const Resource* resources;
    std::size_t resourceCount;
    std::uint32_t uniformBytes;
    std::uint32_t localSize[3];
};
constexpr std::uint32_t UniformBufferIndex = 30;
constexpr std::uint32_t BufferSizesIndex = 25;
// Private texture ABI span; this is not a hardware-limit declaration.
// OpenGL sampled units and image units are distinct; Metal texture slots are not.
constexpr std::uint32_t TextureUnitCount = 16;
constexpr std::uint32_t StorageImageTextureBase = 16;
constexpr std::uint32_t MetalTextureBindingCount = 32;
std::uint64_t sourceHash(const char* source, std::size_t size) noexcept;
const Shader* findShader(const char* source, std::size_t size) noexcept;
const Shader* shaderRegistry(std::size_t& count) noexcept;
// Explicit Metal-only candidate, excluded from the GLSL lookup registry so the
// original key stays unique. Both descriptors have the same resource ABI.
const Shader* refreshAnalysisParallelShader() noexcept;
} // namespace iso::metal
