#ifndef LEXGINE_CORE_DX_D3D12_RENDERING_GBUFFER_H
#define LEXGINE_CORE_DX_D3D12_RENDERING_GBUFFER_H

#include <span>

#include "engine/core/lexgine_core_fwd.h"
#include "engine/core/globals.h"
#include "engine/core/dx/d3d12/lexgine_core_dx_d3d12_fwd.h"
#include "engine/core/dx/d3d12/resource.h"
#include "engine/core/dx/d3d12/rendering_target.h"

namespace lexgine::core::dx::d3d12::rendering
{

enum class GbufferSurface
{
    R8G8B8_albedo_A8_metallness_unorm,
    R10G10_normals_B10_roughness_A2_reserved_unorm,
    RG11G11B10_emission_float,
    R16G16_motion_float,
    D32_depth_float
};

class Gbuffer final
{
public:
    Gbuffer(Globals& globals);
    void init(uint32_t width, uint32_t height);

    //! returns the rendering target viewing the GBuffer surfaces. The default state of the color targets leaves
    //! them ready for pixel shader access, so a pass rendering into the GBuffer returns them sample-able
    RenderingTarget const& renderingTarget() const { return *m_rendering_target; }

    //! returns a surface of GBuffer
    Resource const& surface(GbufferSurface s) const;

private:
    MultiSamplingFormat queryMultisamplingFormat(std::span<DXGI_FORMAT const> dxgi_formats) const;

private:
    Globals& m_globals;
    GlobalSettings& m_globals_settings;
    Device& m_device;
    std::unique_ptr<Heap> m_heap;
    PlacedResource m_albedo;  // RGB components of albedo and metallness (DXGI_FORMAT_R8G8B8A8_UNORM)
    PlacedResource m_nr; // normals (RG), and roughness (B), alpha-channel is reserved (DXGI_FORMAT_R10G10B10A2_UNORM)
    PlacedResource m_emission;  // Indirect illumination (emission/bloom) (DXGI_FORMAT_R11G11B10_FLOAT)
    PlacedResource m_motion;  // motion vectors (DXGI_FORMAT_R16G16_FLOAT)
    PlacedResource m_depth;  // depth target (DXGI_FORMAT_D32_FLOAT)

    std::unique_ptr<Heap> m_resolved_heap;  // heap holding the non-multisampled copies of the GBuffer targets; exists only when MSAA is enabled
    PlacedResource m_resolved_albedo;  // non-multisampled copy of the albedo target; exists only when MSAA is enabled
    std::unique_ptr<RenderingTarget> m_rendering_target;
    uint32_t m_width, m_height;
};

}

#endif