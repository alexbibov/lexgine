#ifndef LEXGINE_CORE_TOOLS_TEXTURE_RESOLVE_ATLAS_H
#define LEXGINE_CORE_TOOLS_TEXTURE_RESOLVE_ATLAS_H

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>
#include <unordered_map>

#include "engine/core/entity.h"
#include "engine/core/lexgine_core_fwd.h"
#include "engine/core/dx/dxcompilation/shader_function.h"
#include "engine/core/dx/d3d12/lexgine_core_dx_d3d12_fwd.h"
#include "engine/core/dx/d3d12/caches/root_signature_blob_cache.h"
#include "engine/core/math/vector_types.h"

namespace lexgine::core::tools
{

class TextureResolveAtlas final : public NamedEntity<TextureResolveAtlas>
{
    static constexpr unsigned int c_atlas_dimension = 4096;
    static constexpr unsigned int c_atlas_frame_fringe = 2;  // !< gives 1 pixel fringe to each of the atlas entires to avoid spurious sampling by bilinear sampler
public:
    TextureResolveAtlas(Globals& globals);
    
    ~TextureResolveAtlas();

    void addResourceForResolve(core::dx::d3d12::Resource const& resource, math::Vector2u const& target_size);
    void addResourceForResolve(core::dx::d3d12::Resource const& resource, unsigned int target_width);  //! keeps the aspect ratio of the source resource with the target width
    
    dx::d3d12::Resource const& atlasTexture() const;

private:
    struct AtlasFrame
    {
        math::Vector2u target_size;
        math::Vector2u offset;
    };

    struct AtlasEntry 
    {
        core::dx::d3d12::Resource resource;
        size_t atlas_frame_id;
    };

private:
    Globals& m_globals;
    dx::d3d12::Device& m_device;
    math::Vector2u m_atlas_size;
    std::unique_ptr<dx::d3d12::CommittedResource> m_atlas_texture;
    std::vector<AtlasFrame> m_atlas_frames;
    unsigned int m_row_height{ 0 };
    std::unordered_map<uint64_t, AtlasEntry> m_resource_entries;
    dx::dxcompilation::ShaderFunction m_shader_function;
    dx::d3d12::caches::RootSignatureHandle m_rs_handle;
    dx::dxcompilation::ShaderFunctionDescriptorTable m_textures;
    dx::dxcompilation::ShaderFunctionDescriptorTable m_samplers;
    
};

}

#endif // LEXGINE_CORE_TOOLS_TEXTURE_RESOLVE_ATLAS_H