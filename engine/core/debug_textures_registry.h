#ifndef LEXGINE_CORE_DX_D3D12_DEBUG_TEXTURES_REGISTRY_H
#define LEXGINE_CORE_DX_D3D12_DEBUG_TEXTURES_REGISTRY_H

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

// TODO: for now we only support d3d12, so we include d3d12 resources directly. In future, we need to establish API agnostic barriers
#include "engine/core/dx/d3d12/lexgine_core_dx_d3d12_fwd.h"
#include "engine/core/dx/d3d12/resource.h"
#include "engine/core/tools/texture_resolve_atlas.h"

namespace lexgine::core {

class DebugTexturesRegistry final
{
    static constexpr unsigned int c_preview_width = 256;

public:
    struct DebugTextureEntry
    {
        dx::d3d12::Resource resource;
        std::string debug_surface_name;
        tools::AtlasResolveChannels channels;
        std::optional<size_t> atlas_frame_index;
    };

public:
    void setResolveAtlas(tools::TextureResolveAtlas* p_resolve_atlas);
    void registerDebugSurface(dx::d3d12::Resource const& debug_texture, std::string const& debug_surface_name, tools::AtlasResolveChannels channels);
    void resolve(dx::d3d12::CommandList& command_list);
    void clear();

    std::vector<DebugTextureEntry> const& entries() const { return m_debug_textures; }
    tools::TextureResolveAtlas const* resolveAtlas() const { return m_resolve_atlas; }

private:
    std::vector<DebugTextureEntry> m_debug_textures;
    tools::TextureResolveAtlas* m_resolve_atlas{ nullptr };
    bool m_dirty{ false };
};

}

#endif
