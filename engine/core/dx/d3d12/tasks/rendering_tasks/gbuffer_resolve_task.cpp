#include "engine/core/globals.h"
#include "engine/core/debug_textures_registry.h"
#include "engine/core/engine_api.h"
#include "engine/core/global_settings.h"
#include "engine/core/rendering_configuration.h"
#include "engine/core/math/utility.h"
#include "engine/core/dx/d3d12/device.h"
#include "engine/core/dx/d3d12/descriptor_allocator.h"
#include "engine/core/dx/d3d12/basic_rendering_services.h"
#include "engine/core/dx/d3d12/resource_barrier_pack.h"
#include "engine/core/dx/d3d12/caches/root_signature_blob_cache.h"
#include "engine/core/dx/d3d12/caches/pso_blob_cache.h"
#include "engine/core/dx/d3d12/caches/hlsl_shader_blob_cache.h"
#include "engine/core/dx/dxcompilation/shader_stage.h"
#include "engine/core/dx/d3d12/rendering/gbuffer.h"

#include "gbuffer_resolve_task.h"


namespace lexgine::core::dx::d3d12::tasks::rendering_tasks
{

GBufferResolveTask::GBufferResolveTask(Globals& globals, BasicRenderingServices& rendering_services)
    : RenderingWork{ globals, "GBuffer resolve task", CommandType::direct }
    , m_globals{ globals }
    , m_device{ globals.d3d12().device() }
    , m_basic_rendering_services{ rendering_services }
    , m_cmd_list_ptr{ addCommandList() }
    , m_resolve_pass { globals }
    , m_msaa_enabled { m_globals.d3d12().globalSettings().msaaMode() != MSAAMode::none }
{
    caches::HLSLShaderBlobCache& shader_cache = globals.d3d12().hlslShaderBlobCache();
    caches::HLSLFileTranslationUnit vs_translation_unit{ globals, "fullscreen_resolve.vs", "resolve/fullscreen_resolve.vs.hlsl" };
    caches::HLSLFileTranslationUnit ps_translation_unit{ globals, "fullscreen_resolve.ps", "resolve/fullscreen_resolve.ps.hlsl" };
    caches::HLSLShaderHandle vs_handle = shader_cache.createHLSLShaderBlobCompilationContract(
        vs_translation_unit, dxcompilation::ShaderModel::model_61, dxcompilation::ShaderType::vertex, "VSMain"
    );

    std::list<dxcompilation::HLSLMacroDefinition> macro_definitions{};
    if (m_msaa_enabled)
    {
        macro_definitions.push_back({ "MS_RESOLVE", "1" });
    }
    caches::HLSLShaderHandle ps_handle = shader_cache.createHLSLShaderBlobCompilationContract(
        ps_translation_unit, dxcompilation::ShaderModel::model_61, dxcompilation::ShaderType::pixel, "PSMain", macro_definitions
    );
    
    shader_cache.createShaderBlobs();
    shader_cache.waitTillReady();

    m_resolve_pass.shader_function.createShaderStage(vs_handle);
    m_resolve_pass.shader_function.createShaderStage(ps_handle);
    m_resolve_pass.shader_function.collectInputResourceBindings();
    m_resolve_pass.rs_handle = m_resolve_pass.shader_function.buildInputResourceBindings();
    
    if (auto table_id = m_resolve_pass.shader_function.getReflectedDescriptorTableId(dxcompilation::BindingDomain::pass, DescriptorHeapType::cbv_srv_uav))
    {
        m_resolve_pass.descriptor_table = m_resolve_pass.shader_function.createDescriptorTable(*table_id, m_device.persistentDescriptorAllocator(DescriptorHeapType::cbv_srv_uav));
    }
    if (auto sampler_table_id = m_resolve_pass.shader_function.getReflectedDescriptorTableId(dxcompilation::BindingDomain::pass, DescriptorHeapType::sampler))
    {
        m_resolve_pass.sampler_table = m_resolve_pass.shader_function.createDescriptorTable(*sampler_table_id, m_device.persistentDescriptorAllocator(DescriptorHeapType::sampler));
    }
}

void GBufferResolveTask::updateRenderingConfiguration(RenderingConfigurationUpdateFlags update_flags, RenderingConfiguration const& rendering_configuration)
{
    if (update_flags.isSet(RenderingConfigurationUpdateFlags::base_values::color_format_changed)
        || update_flags.isSet(RenderingConfigurationUpdateFlags::base_values::depth_format_changed))
    {
        caches::PSOBlobCache& pso_blob_cache = m_globals.d3d12().psoBlobCache();

        GraphicsPSODescriptor pso_descriptor{};

        pso_descriptor.vertex_shader = m_resolve_pass.shader_function.getShaderStage(dx::dxcompilation::ShaderType::vertex)->getShaderBytecode();
        pso_descriptor.pixel_shader = m_resolve_pass.shader_function.getShaderStage(dx::dxcompilation::ShaderType::pixel)->getShaderBytecode();
        pso_descriptor.primitive_restart = false;
        pso_descriptor.primitive_topology_type = PrimitiveTopologyType::triangle;
        pso_descriptor.num_render_targets = 1;
        pso_descriptor.rtv_formats[0] = rendering_configuration.color_buffer_format;
        pso_descriptor.dsv_format = rendering_configuration.depth_buffer_format;
        pso_descriptor.node_mask = 1;
        pso_descriptor.rasterization_descriptor = RasterizerDescriptor{ FillMode::solid, CullMode::none };
        pso_descriptor.depth_stencil_descriptor = DepthStencilDescriptor{ false, false, ComparisonFunction::always };
        m_resolve_pass.pso_handle = pso_blob_cache.createGraphicsPSOBlobCompilationContract(pso_descriptor, m_resolve_pass.rs_handle);
        pso_blob_cache.createPipelineStates();
        pso_blob_cache.waitTillReady();
        caches::PSOBlobCompilationStatus pso_status;
        std::tie(m_resolve_pass.p_baked_pso, pso_status) = pso_blob_cache.getGraphicsPipelineState(m_resolve_pass.pso_handle);
        if (pso_status != caches::PSOBlobCompilationStatus::Completed)
        {
            m_resolve_pass.p_baked_pso = nullptr;
        }
        caches::RootSignatureBlobCache& rs_cache = m_globals.d3d12().rootSignatureBlobCache();
        rs_cache.waitTillReady();
        caches::RootSignatureBlobCompilationStatus rs_status;
        std::tie(m_resolve_pass.p_compiled_rs, rs_status) = rs_cache.getNativeRootSignature(m_resolve_pass.rs_handle);
        if (rs_status != caches::RootSignatureBlobCompilationStatus::Completed)
        {
            m_resolve_pass.p_compiled_rs = nullptr;
        }
    }
    if (m_gbuffer
        && update_flags.isSet(RenderingConfigurationUpdateFlags::base_values::viewport_changed)
        && rendering_configuration.viewport.width() > 0.f 
        && rendering_configuration.viewport.height() > 0.f)
    {
        m_resolve_pass.shader_function.bindTexture(m_resolve_pass.descriptor_table, "gbuffer_source", m_gbuffer->surface(rendering::GbufferSurface::R8G8B8_albedo_A8_metallness_unorm));
    }
}

bool GBufferResolveTask::doTask(uint8_t worker_id, uint64_t user_data)
{
    core::rendering::FrameContext const& frame_context = m_basic_rendering_services.frameContext(user_data);
    m_basic_rendering_services.beginRendering(*m_cmd_list_ptr, frame_context);
    m_globals.debugTextureRegistry().resolve(*m_cmd_list_ptr);
    m_basic_rendering_services.setDefaultResources(*m_cmd_list_ptr);
    m_basic_rendering_services.setDefaultViewport(*m_cmd_list_ptr);
    m_basic_rendering_services.setDefaultRenderingTarget(*m_cmd_list_ptr, frame_context);
    m_basic_rendering_services.clearDefaultRenderingTarget(*m_cmd_list_ptr, frame_context);

    if (!m_gbuffer || !m_resolve_pass.p_baked_pso || !m_resolve_pass.p_compiled_rs)
    {
        return true;
    }

    m_cmd_list_ptr->setPipelineState(*m_resolve_pass.p_baked_pso);
    m_cmd_list_ptr->setRootSignature(*m_resolve_pass.p_compiled_rs);

    m_resolve_pass.shader_function.setDescriptorTable(*m_cmd_list_ptr, m_resolve_pass.descriptor_table);
    if (m_resolve_pass.sampler_table)
    {
        m_resolve_pass.shader_function.setDescriptorTable(*m_cmd_list_ptr, m_resolve_pass.sampler_table);
    }

    m_cmd_list_ptr->inputAssemblySetPrimitiveTopology(PrimitiveTopology::triangle_list);
    m_cmd_list_ptr->drawInstanced(3, 1, 0, 0);

    return true;
}

}