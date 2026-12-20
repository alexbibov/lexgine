#ifndef LEXGINE_CORE_DX_D3D12_TASKS_RENDERING_TASKS_GBUFFER_RESOLVE_TASK_H
#define LEXGINE_CORE_DX_D3D12_TASKS_RENDERING_TASKS_GBUFFER_RESOLVE_TASK_H

#include <memory>
#include <optional>

#include "engine/core/lexgine_core_fwd.h"

#include "engine/core/concurrency/schedulable_task.h"

#include "engine/core/dx/d3d12/lexgine_core_dx_d3d12_fwd.h"
#include "engine/core/dx/d3d12/tasks/lexgine_core_dx_d3d12_tasks_fwd.h"
#include "engine/core/dx/d3d12/caches/lexgine_core_dx_d3d12_caches_fwd.h"
#include "engine/core/dx/d3d12/rendering/lexgine_core_dx_d3d12_rendering_fwd.h"

#include "engine/core/dx/dxcompilation/shader_function.h"

#include "engine/core/tools/texture_resolve_atlas.h"

#include "rendering_work.h"

namespace lexgine::core::dx::d3d12::tasks::rendering_tasks
{

enum class GbufferActiveView
{
    Lit,
    Albedo,
    Normals,
    Metallic,
    Roughness,
    Emission,
    Depth
};

class GBufferResolveTask final : public RenderingWork
{
public:
    static std::shared_ptr<GBufferResolveTask> create(
        Globals& globals,
        BasicRenderingServices& rendering_services
    )
    {
        return std::shared_ptr<GBufferResolveTask>{new GBufferResolveTask{ globals, rendering_services }};
    }

    void setGbuffer(rendering::Gbuffer* p_gbuffer)
    {
        m_gbuffer = p_gbuffer;
    }


public:  // Required by RenderinWork
    void updateRenderingConfiguration(
        RenderingConfigurationUpdateFlags update_flags,
        RenderingConfiguration const& rendering_configuration
    ) override;

private:
    struct ResolvePass
    {
        dxcompilation::ShaderFunction shader_function;
        caches::RootSignatureHandle rs_handle;
        caches::GraphicsPSOHandle pso_handle;
        PipelineState const* p_baked_pso { nullptr };
        CompiledRootSignature const* p_compiled_rs { nullptr };

        ResolvePass(Globals& globals)
            : shader_function{ globals, dxcompilation::ShaderFunctionRootUniformBuffers::base_values::None }
        {
        }
    };

private:    // required by AbstractTask interface
    bool doTask(uint8_t worker_id, uint64_t user_data) override;
    concurrency::TaskType type() const override { return concurrency::TaskType::cpu; }

private:
    GBufferResolveTask(Globals& globals, BasicRenderingServices& rendering_services);

    //! retrieves the resolve pipeline state and root signature from the caches if they are not yet available;
    //! returns 'true' when both are ready for use
    bool fetchPipeline();

private:
    Globals& m_globals;
    Device& m_device;
    BasicRenderingServices& m_basic_rendering_services;
    tools::TextureResolveAtlas m_gbuffer_resolve_atlas;
    rendering::Gbuffer* m_gbuffer{ nullptr };
    CommandList* m_cmd_list_ptr;
    ResolvePass m_resolve_pass;
    ResolvePass m_resolve_pass_ms;
    GbufferActiveView m_active_view{ GbufferActiveView::Lit };
};

}

#endif
