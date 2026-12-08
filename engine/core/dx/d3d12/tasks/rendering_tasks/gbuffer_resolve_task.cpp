#include "engine/core/globals.h"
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
    , m_gbuffer_resolve_atlas{ globals }
    , m_cmd_list_ptr{ addCommandList() }
    , m_resolve_pass { globals }
    , m_resolve_pass_ms { globals }
{
    caches::HLSLShaderBlobCache& shader_cache = globals.d3d12().hlslShaderBlobCache();
    caches::HLSLFileTranslationUnit vs_translation_unit{ globals, "fullscreen_resolve.vs", "resolve/fullscreen_resolve.vs.hlsl" };
    caches::HLSLFileTranslationUnit ps_translation_unit{ globals, "fullscreen_resolve.ps", "resolve/fullscreen_resolve.ps.hlsl" };
    caches::HLSLShaderHandle vs_handle = shader_cache.createHLSLShaderBlobCompilationContract(
        vs_translation_unit, dxcompilation::ShaderModel::model_61, dxcompilation::ShaderType::vertex, "VSMain"
    );
    caches::HLSLShaderHandle ps_handle = shader_cache.createHLSLShaderBlobCompilationContract(
        vs_translation_unit, dxcompilation::ShaderModel::model_61, dxcompilation::ShaderType::pixel, "PSMain"
    );
    caches::HLSLShaderHandle psms_handle = shader_cache.createHLSLShaderBlobCompilationContract(
        vs_translation_unit, dxcompilation::ShaderModel::model_61, dxcompilation::ShaderType::pixel, "PSMain", { { "MS_RESOLVE", "1" } }
    );
    shader_cache.createShaderBlobs();
    shader_cache.waitTillReady();

    caches::PSOBlobCache& pso_cache = globals.d3d12().psoBlobCache();
    
    {
        m_resolve_pass.shader_function.createShaderStage(vs_handle);
        m_resolve_pass.shader_function.createShaderStage(ps_handle);

        m_resolve_pass.rs_handle = m_resolve_pass.shader_function.buildInputResourceBindings();
    }
    {
        m_resolve_pass_ms.shader_function.createShaderStage(vs_handle);
        m_resolve_pass_ms.shader_function.createShaderStage(psms_handle);
        m_resolve_pass_ms.rs_handle = m_resolve_pass.rs_handle;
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
        
        fetchPipeline();
    }
}

bool GBufferResolveTask::fetchPipeline()
{
    if (!m_resolve_pass.p_baked_pso || !m_resolve_pass_ms.p_baked_pso)
    {
        m_resolve_pass.p_baked_pso = m_globals.d3d12().psoBlobCache().getGraphicsPipelineState(m_resolve_pass.pso_handle).first;
        m_resolve_pass_ms.p_baked_pso = m_globals.d3d12().psoBlobCache().getGraphicsPipelineState(m_resolve_pass_ms.pso_handle).first;
        m_resolve_pass.p_compiled_rs = m_globals.d3d12().rootSignatureBlobCache().getNativeRootSignature(m_resolve_pass.rs_handle).first;
        m_resolve_pass_ms.p_compiled_rs = m_globals.d3d12().rootSignatureBlobCache().getNativeRootSignature(m_resolve_pass_ms.rs_handle).first;
    }
    return m_resolve_pass.p_baked_pso && m_resolve_pass.p_compiled_rs
        && m_resolve_pass_ms.p_baked_pso && m_resolve_pass_ms.p_compiled_rs;
}

bool GBufferResolveTask::doTask(uint8_t worker_id, uint64_t user_data)
{
    core::rendering::FrameContext const& frame_context = m_basic_rendering_services.frameContext(user_data);
    m_basic_rendering_services.beginRendering(*m_cmd_list_ptr, frame_context);
    m_basic_rendering_services.setDefaultResources(*m_cmd_list_ptr);
    m_basic_rendering_services.setDefaultViewport(*m_cmd_list_ptr);
    m_basic_rendering_services.setDefaultRenderingTarget(*m_cmd_list_ptr, frame_context);
    m_basic_rendering_services.clearDefaultRenderingTarget(*m_cmd_list_ptr, frame_context);

    if (!m_gbuffer || !fetchPipeline())
    {
        return true;
    }

    if (m_gbuffer->needsAlbedoResolve())
    {
        Resource const& albedo = m_gbuffer->albedo();
        Resource const& resolved_albedo = m_gbuffer->sampleableAlbedo();

        StaticResourceBarrierPack<2> to_resolve;
        to_resolve.addTransitionBarrier(&albedo, ResourceState::base_values::pixel_shader, ResourceState::base_values::resolve_source);
        to_resolve.addTransitionBarrier(&resolved_albedo, ResourceState::base_values::pixel_shader, ResourceState::base_values::resolve_destination);
        to_resolve.applyBarriers(*m_cmd_list_ptr);

        m_cmd_list_ptr->resolveSubresource(resolved_albedo, 0, albedo, 0, DXGI_FORMAT_R11G11B10_FLOAT);

        StaticResourceBarrierPack<2> from_resolve;
        from_resolve.addTransitionBarrier(&albedo, ResourceState::base_values::resolve_source, ResourceState::base_values::pixel_shader);
        from_resolve.addTransitionBarrier(&resolved_albedo, ResourceState::base_values::resolve_destination, ResourceState::base_values::pixel_shader);
        from_resolve.applyBarriers(*m_cmd_list_ptr);
    }

    m_cmd_list_ptr->setPipelineState(*m_resolve_pass.p_baked_pso);
    m_cmd_list_ptr->setRootSignature(*m_resolve_pass.p_compiled_rs);

    /*m_shader_function.bindTexture(*m_texture_table, "gbuffer_albedo", m_gbuffer->sampleableAlbedo());
    m_shader_function.setDescriptorTable(*m_cmd_list_ptr, *m_texture_table);
    m_shader_function.setDescriptorTable(*m_cmd_list_ptr, *m_sampler_table);*/

    m_cmd_list_ptr->inputAssemblySetPrimitiveTopology(PrimitiveTopology::triangle_list);
    m_cmd_list_ptr->drawInstanced(3, 1, 0, 0);

    return true;
}

}