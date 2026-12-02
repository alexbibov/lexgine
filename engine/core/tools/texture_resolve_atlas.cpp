#include "engine/core/globals.h"
#include "engine/core/misc/log.h"
#include "engine/core/exception.h"
#include "engine/core/dx/d3d12/device.h"
#include "engine/core/dx/d3d12/descriptor_allocator.h"
#include "engine/core/dx/d3d12/caches/hlsl_shader_blob_cache.h"
#include "engine/core/dx/dxcompilation/shader_stage.h"
#include "engine/core/dx/d3d12/resource.h"

#include "texture_resolve_atlas.h"

namespace lexgine::core::tools
{

using namespace dx;
using namespace dx::d3d12;

TextureResolveAtlas::TextureResolveAtlas(Globals& globals)
    : m_globals { globals }
    , m_device { globals.d3d12().device() }
    , m_atlas_size{ 0, 0 }
    , m_shader_function { globals, dx::dxcompilation::ShaderFunctionRootUniformBuffers::base_values::None }
{
    caches::HLSLShaderBlobCache& hlsl_shader_blob_cache = globals.d3d12().hlslShaderBlobCache();
    
    caches::HLSLFileTranslationUnit translation_unit_vs { globals, "atlas_resolve.vs", "resolve/atlas_resolve.vs.hlsl" };
    caches::HLSLShaderHandle vs_handle = hlsl_shader_blob_cache.createHLSLShaderBlobCompilationContract(
        translation_unit_vs, dxcompilation::ShaderModel::model_61, dxcompilation::ShaderType::vertex, "VSMain");

    caches::HLSLFileTranslationUnit translation_unit_ps { globals, "atlas_resolve.ps", "resolve/atlas_resolve.ps.hlsl" };
    caches::HLSLShaderHandle ps_handle = hlsl_shader_blob_cache.createHLSLShaderBlobCompilationContract(
        translation_unit_ps, dxcompilation::ShaderModel::model_61, dxcompilation::ShaderType::pixel, "PSMain");

    dxcompilation::ShaderStage* p_vs_stage = m_shader_function.createShaderStage(vs_handle);
    dxcompilation::ShaderStage* p_ps_stage = m_shader_function.createShaderStage(ps_handle);
    p_vs_stage->build();
    p_ps_stage->build();
    m_shader_function.collectInputResourceBindings();
    m_rs_handle = m_shader_function.buildInputResourceBindings();

    if (std::optional<dxcompilation::DescriptorTableId> textures_table_id = m_shader_function.findDescriptorTable(dxcompilation::BindingDomain::pass, DescriptorHeapType::cbv_srv_uav))
    {
        PersistentDescriptorAllocator& cbv_srv_uav_allocator = m_device.persistentDescriptorAllocator(DescriptorHeapType::cbv_srv_uav);
        m_textures = m_shader_function.createDescriptorTable(*textures_table_id, cbv_srv_uav_allocator);
    }
    else
    {
        LEXGINE_THROW_ERROR_FROM_NAMED_ENTITY(this, "Texture resolve atlas error: unable to locate compatible texture descriptor table in resolve shader reflection");
    }

    if(std::optional<dxcompilation::DescriptorTableId> samplers_table_id = m_shader_function.findDescriptorTable(dxcompilation::BindingDomain::pass, DescriptorHeapType::sampler))
    {
        PersistentDescriptorAllocator& sampler_allocator = m_device.persistentDescriptorAllocator(DescriptorHeapType::sampler);
        m_samplers = m_shader_function.createDescriptorTable(*samplers_table_id, sampler_allocator);
        bool result = m_shader_function.bindSampler(
            m_samplers,
            "linear_sampler",
            FilterPack{ MinificationFilter::linear, MagnificationFilter::linear, 1, WrapMode::clamp, WrapMode::clamp, WrapMode::clamp },
            math::Vector4f{ 0.f }
        );
        if (!result)
        {
            LEXGINE_THROW_ERROR_FROM_NAMED_ENTITY(this, "Texture resolve atlas error: unable to bind sampler descriptor table")
        }
    }
    else
    {
        LEXGINE_THROW_ERROR_FROM_NAMED_ENTITY(this, "Texture resolve atlas error: unable to locate compatible samler descriptor table in resolve shader reflection");
    }
}

TextureResolveAtlas::~TextureResolveAtlas() = default;

dx::d3d12::Resource const& TextureResolveAtlas::atlasTexture() const
{
    return *m_atlas_texture;
}

void TextureResolveAtlas::addResourceForResolve(core::dx::d3d12::Resource const& resource, math::Vector2u const& target_size)
{
    size_t id = m_atlas_frames.size();
    m_resource_entries.emplace(std::make_pair<uint64_t, AtlasEntry>(resource.getGPUVirtualAddress(), { .resource = resource, .atlas_frame_id = id }));
    
    unsigned int frame_x = m_atlas_size.x;
    m_row_height = (std::max)(m_row_height, target_size.y);
    m_atlas_size.x += target_size.x + c_atlas_frame_fringe;
    if (m_atlas_size.x >= c_atlas_dimension)
    {
        m_atlas_size.x = 0;
        m_atlas_size.y += m_row_height + c_atlas_frame_fringe;
    }
    unsigned int frame_y = m_atlas_size.y;
    m_atlas_frames.push_back(
        { .target_size = target_size, .offset = { frame_x, frame_y } }
    );
}

void TextureResolveAtlas::addResourceForResolve(core::dx::d3d12::Resource const& resource, unsigned int target_width)
{

}

}