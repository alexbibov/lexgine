#include "debug_textures_registry.h"

namespace lexgine::core {

void DebugTexturesRegistry::setResolveAtlas(tools::TextureResolveAtlas* p_resolve_atlas)
{
    m_resolve_atlas = p_resolve_atlas;
    for (DebugTextureEntry& entry : m_debug_textures)
    {
        entry.atlas_frame_index.reset();
    }
    m_dirty = !m_debug_textures.empty();
}

void DebugTexturesRegistry::registerDebugSurface(dx::d3d12::Resource const& debug_texture, std::string const& debug_surface_name, tools::AtlasResolveChannels channels)
{
    for (DebugTextureEntry& entry : m_debug_textures)
    {
        if (entry.debug_surface_name == debug_surface_name)
        {
            entry.resource = debug_texture;
            entry.channels = channels;
            entry.atlas_frame_index.reset();
            m_dirty = true;
            return;
        }
    }
    m_debug_textures.push_back(DebugTextureEntry{ debug_texture, debug_surface_name, channels, std::nullopt });
    m_dirty = true;
}

void DebugTexturesRegistry::resolve(dx::d3d12::CommandList& command_list)
{
    if (!m_resolve_atlas || m_debug_textures.empty())
    {
        return;
    }

    if (m_dirty)
    {
        m_resolve_atlas->reset();
        for (DebugTextureEntry& entry : m_debug_textures)
        {
            entry.atlas_frame_index = m_resolve_atlas->addResourceForResolve(entry.resource, c_preview_width, entry.channels);
        }
        m_dirty = false;
    }

    m_resolve_atlas->run(command_list);
}

void DebugTexturesRegistry::clear()
{
    m_debug_textures.clear();
    if (m_resolve_atlas)
    {
        m_resolve_atlas->reset();
    }
    m_dirty = false;
}

}
