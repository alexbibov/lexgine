#include <algorithm>
#include <limits>

#include "engine/core/debug_textures_registry.h"

#include "engine/core/global_settings.h"
#include "engine/core/multisampling.h"
#include "engine/core/dx/d3d12/device.h"

#include "gbuffer.h"

namespace lexgine::core::dx::d3d12::rendering
{

Gbuffer::Gbuffer(Globals& globals)
    : m_globals{ globals }
    , m_globals_settings{ globals.d3d12().globalSettings() }
    , m_device{ m_globals.d3d12().device() }
{

}

void Gbuffer::init(uint32_t width, uint32_t height)
{
    m_width = width;
    m_height = height;

    DXGI_FORMAT const gbuffer_formats[] = {
        DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R16G16_FLOAT, DXGI_FORMAT_D32_FLOAT
    };
    MultiSamplingFormat const msaa_format = queryMultisamplingFormat(gbuffer_formats);

    std::vector<ResourceDescriptor> descriptors{
        ResourceDescriptor::createTexture2D(    // albedo
            m_width,
            m_height,
            1,
            DXGI_FORMAT_R8G8B8A8_UNORM,
            1,
            ResourceFlags::base_values::render_target,
            msaa_format
        ),
        ResourceDescriptor::createTexture2D(    // normals (rg) and roughness (b), a is reserved
            m_width,
            m_height,
            1,
            DXGI_FORMAT_R10G10B10A2_UNORM,
            1,
            ResourceFlags::base_values::render_target,
            msaa_format
        ),
        ResourceDescriptor::createTexture2D(    // emission
            m_width,
            m_height,
            1,
            DXGI_FORMAT_R11G11B10_FLOAT,
            1,
            ResourceFlags::base_values::render_target,
            msaa_format
        ),
        ResourceDescriptor::createTexture2D(    // motion
            m_width,
            m_height,
            1,
            DXGI_FORMAT_R16G16_FLOAT,
            1,
            ResourceFlags::base_values::render_target,
            msaa_format
        ),
        ResourceDescriptor::createTexture2D(    // depth
            m_width,
            m_height,
            1,
            DXGI_FORMAT_R32_TYPELESS,
            1,
            ResourceFlags::base_values::depth_stencil,
            msaa_format
        )
    };

    bool const is_msaa_enabled = msaa_format.count > 1;
    std::vector<ResourceHeapAllocationInfo> allocation_info;
    ResourceSetHeapAllocationInfo set_allocation_info = m_device.queryResourceAllocationInfo(descriptors, &allocation_info);

    m_rendering_target.reset();
    m_albedo = {};
    m_nr = {};
    m_emission = {};
    m_motion = {};
    m_depth = {};

    Heap heap = m_device.createHeap(AbstractHeapType::_default, set_allocation_info.size_in_bytes,
        HeapCreationFlags::base_values::allow_only_rt_ds, is_msaa_enabled);
    m_heap = std::make_unique<Heap>(std::move(heap));

    math::Vector4f const black_clear_color{ 0.f, 0.f, 0.f, 0.f };


    m_albedo = PlacedResource(*m_heap, allocation_info[static_cast<size_t>(GbufferSurface::R8G8B8_albedo_A8_metallness_unorm)].offset,
        ResourceState::base_values::pixel_shader,
        ResourceOptimizedClearValue{ DXGI_FORMAT_R8G8B8A8_UNORM, black_clear_color }, descriptors[static_cast<size_t>(GbufferSurface::R8G8B8_albedo_A8_metallness_unorm)]);
    m_albedo.setStringName("gbuffer_albedo");
    m_globals.debugTextureRegistry().registerDebugSurface(
        m_albedo, 
        "albedo", 
        tools::AtlasResolveChannels::base_values::red | tools::AtlasResolveChannels::base_values::green | tools::AtlasResolveChannels::base_values::blue
    );
    m_globals.debugTextureRegistry().registerDebugSurface(
        m_albedo,
        "metallness",
        tools::AtlasResolveChannels::base_values::alpha
    );

    
    m_nr = PlacedResource(*m_heap, allocation_info[static_cast<size_t>(GbufferSurface::R10G10_normals_B10_roughness_A2_reserved_unorm)].offset,
        ResourceState::base_values::pixel_shader,
        ResourceOptimizedClearValue{ DXGI_FORMAT_R10G10B10A2_UNORM, black_clear_color }, descriptors[static_cast<size_t>(GbufferSurface::R10G10_normals_B10_roughness_A2_reserved_unorm)]);
    m_nr.setStringName("gbuffer_nr");
    m_globals.debugTextureRegistry().registerDebugSurface(
        m_nr,
        "normals",
        tools::AtlasResolveChannels::base_values::red | tools::AtlasResolveChannels::base_values::green
    );
    m_globals.debugTextureRegistry().registerDebugSurface(
        m_nr,
        "roughness",
        tools::AtlasResolveChannels::base_values::blue
    );
    m_globals.debugTextureRegistry().registerDebugSurface(
        m_nr,
        "mode",
        tools::AtlasResolveChannels::base_values::alpha
    );

    m_emission = PlacedResource(*m_heap, allocation_info[static_cast<size_t>(GbufferSurface::RG11G11B10_emission_float)].offset,
        ResourceState::base_values::pixel_shader,
        ResourceOptimizedClearValue{ DXGI_FORMAT_R11G11B10_FLOAT, black_clear_color }, descriptors[static_cast<size_t>(GbufferSurface::RG11G11B10_emission_float)]);
    m_emission.setStringName("gbuffer_emission");
    m_globals.debugTextureRegistry().registerDebugSurface(
        m_emission,
        "emission",
        tools::AtlasResolveChannels::base_values::red | tools::AtlasResolveChannels::base_values::green | tools::AtlasResolveChannels::base_values::blue
    );

    m_motion = PlacedResource(*m_heap, allocation_info[static_cast<size_t>(GbufferSurface::R16G16_motion_float)].offset,
        ResourceState::base_values::pixel_shader,
        ResourceOptimizedClearValue{ DXGI_FORMAT_R16G16_FLOAT, black_clear_color }, descriptors[static_cast<size_t>(GbufferSurface::R16G16_motion_float)]);
    m_motion.setStringName("gbuffer_motion");
    m_globals.debugTextureRegistry().registerDebugSurface(
        m_motion,
        "motion",
        tools::AtlasResolveChannels::base_values::red | tools::AtlasResolveChannels::base_values::green
    );

    m_depth = PlacedResource(*m_heap, allocation_info[static_cast<size_t>(GbufferSurface::D32_depth_float)].offset,
        ResourceState::base_values::depth_read,
        ResourceOptimizedClearValue{ DXGI_FORMAT_D32_FLOAT, DepthStencilValue{ 1.f, 0 } }, descriptors[static_cast<size_t>(GbufferSurface::D32_depth_float)]);
    m_depth.setStringName("gbuffer_depth");
    m_globals.debugTextureRegistry().registerDebugSurface(
        m_depth,
        "depth",
        tools::AtlasResolveChannels::base_values::red
    );

    std::vector<ColorTarget> color_targets{
        ColorTarget{ m_albedo, ResourceState::base_values::pixel_shader, RTVTextureInfo{} },
        ColorTarget{ m_nr, ResourceState::base_values::pixel_shader, RTVTextureInfo{} },
        ColorTarget{ m_emission, ResourceState::base_values::pixel_shader, RTVTextureInfo{} },
        ColorTarget{ m_motion, ResourceState::base_values::pixel_shader, RTVTextureInfo{} }
    };
    DepthTarget depth_target{ m_depth, ResourceState::base_values::depth_read, DSVTextureInfo{} };
    m_rendering_target = std::make_unique<RenderingTarget>(m_globals, color_targets, misc::Optional<DepthTarget>{ depth_target });
}

Resource const& Gbuffer::surface(GbufferSurface s) const
{
    switch (s)
    {
    case GbufferSurface::R8G8B8_albedo_A8_metallness_unorm:
        return m_albedo;
    case GbufferSurface::R10G10_normals_B10_roughness_A2_reserved_unorm:
        return m_nr;
    case GbufferSurface::RG11G11B10_emission_float:
        return m_emission;
    case GbufferSurface::R16G16_motion_float:
        return m_motion;
    case GbufferSurface::D32_depth_float:
        return m_depth;
    default:
        LEXGINE_ASSUME;
        return m_albedo;
    }
    LEXGINE_ASSUME;
    return m_albedo;
}


MultiSamplingFormat Gbuffer::queryMultisamplingFormat(std::span<DXGI_FORMAT const> dxgi_formats) const
{
    auto const sample_count = static_cast<uint32_t>(m_globals_settings.msaaMode());
    uint32_t num_quality_levels = (std::numeric_limits<uint32_t>::max)();
    for (DXGI_FORMAT format : dxgi_formats)
    {
        num_quality_levels = (std::min)(num_quality_levels, m_device.queryFeatureQualityLevels(format, sample_count).num_quality_levels);
    }

    if (num_quality_levels == 0 || num_quality_levels == (std::numeric_limits<uint32_t>::max)())
    {
        return MultiSamplingFormat{ 1, 0 };
    }
    return MultiSamplingFormat{ sample_count, num_quality_levels - 1 };
}

}