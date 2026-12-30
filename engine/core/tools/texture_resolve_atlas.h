#ifndef LEXGINE_CORE_TOOLS_TEXTURE_RESOLVE_ATLAS_H
#define LEXGINE_CORE_TOOLS_TEXTURE_RESOLVE_ATLAS_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "engine/core/entity.h"
#include "engine/core/lexgine_core_fwd.h"
#include "engine/core/dx/dxcompilation/shader_function.h"
#include "engine/core/dx/d3d12/lexgine_core_dx_d3d12_fwd.h"
#include "engine/core/math/vector_types.h"

namespace lexgine::core::tools
{

BEGIN_FLAGS_DECLARATION(AtlasResolveChannels)
FLAG(red, 1)
FLAG(green, 2)
FLAG(blue, 4)
FLAG(alpha, 8)
END_FLAGS_DECLARATION(AtlasResolveChannels);

class TextureResolveAtlas final : public NamedEntity<TextureResolveAtlas>
{
    static constexpr unsigned int c_atlas_dimension = 4096;
    static constexpr unsigned int c_atlas_frame_border = 1;

public:
    struct AtlasFrame
    {
        math::Vector2u target_size;
        math::Vector2u offset;  //!< top-left pixel of the content, excluding the border
        AtlasResolveChannels resolve_channels_mask;
    };

    TextureResolveAtlas(Globals& globals);
    ~TextureResolveAtlas();

    //! Registers a float-sampleable, non-array 2D color texture and returns its frame index.
    size_t addResourceForResolve(dx::d3d12::Resource const& resource, math::Vector2u const& target_size, AtlasResolveChannels resolve_channels);
    size_t addResourceForResolve(dx::d3d12::Resource const& resource, unsigned int target_width, AtlasResolveChannels resolve_channels);  //! preserves aspect ratio
    void reset();
    AtlasFrame atlasFrame(size_t index) const;
    math::Vector2u atlasSize() const { return m_atlas_size; }
    bool hasAtlasTexture() const { return static_cast<bool>(m_atlas_texture); }

    //! Available after the first non-empty run. A run after registration may replace the atlas texture.
    dx::d3d12::Resource const& atlasTexture() const;

    //! Records on a direct command list. Sources enter and leave in their default states. The atlas
    //! enters and leaves in the pixel-shader resource state. Complete prior GPU use before running
    //! with new registrations or destroying the atlas.
    void run(dx::d3d12::CommandList& command_list);

private:
    struct AtlasEntry
    {
        dx::d3d12::Resource resource;
        AtlasFrame frame;
        uint32_t texture_index;
        bool multisampled;
    };

    struct ResolvePass
    {
        explicit ResolvePass(Globals& globals);

        dx::dxcompilation::ShaderFunction shader_function;
        dx::dxcompilation::ShaderFunctionDescriptorTable inputs;
        dx::dxcompilation::ShaderFunctionDescriptorTable samplers;
        dx::d3d12::CompiledRootSignature const* root_signature = nullptr;
        dx::d3d12::PipelineState const* pipeline = nullptr;
        dx::d3d12::CommittedResource inputs_buffer;
        uint32_t instance_count = 0;
    };

    void prepareAtlas();

    dx::d3d12::Device& m_device;
    math::Vector2u m_atlas_size{ 0, 0 };
    math::Vector2u m_next_frame{ 0, 0 };
    unsigned int m_row_height = 0;
    bool m_atlas_dirty = false;
    dx::d3d12::CommittedResource m_atlas_texture;
    dx::d3d12::DescriptorTable m_atlas_rtv;
    std::vector<AtlasEntry> m_entries;
    std::array<ResolvePass, 2> m_passes;
};

}

#endif // LEXGINE_CORE_TOOLS_TEXTURE_RESOLVE_ATLAS_H
