#include <bit>
#include <type_traits>

#include <engine/core/dx/d3d12/command_list.h>

#include <engine/core/globals.h>
#include <engine/core/global_settings.h>
#include <engine/core/dx/d3d12/device.h>
#include <engine/core/dx/d3d12/descriptor_allocator.h>
#include <engine/core/dx/d3d12/basic_rendering_services.h>
#include <engine/core/dx/d3d12/caches/pso_blob_cache.h>
#include <engine/core/dx/d3d12/caches/hlsl_shader_blob_cache.h>
#include <engine/core/dx/d3d12/caches/root_signature_blob_cache.h>
#include <engine/core/misc/datetime.h>
#include <engine/core/dx/d3d12/dx_resource_factory.h>
#include <engine/core/dx/dxcompilation/shader_stage.h>
#include <engine/conversion/texture_converter.h>
#include "engine/core/misc/hashes/xxhash64.h"

#include "image.h"

#include "material.h"

namespace lexgine::scenegraph
{

#pragma region MaterialPSOCompilationContext
MaterialPSOCompilationContext::MaterialPSOCompilationContext(core::VertexAttributeSpecificationList const& va_list, bool double_sided)
    : va_list { va_list }
    , rasterization_descriptor{ core::FillMode::solid, double_sided ? core::CullMode::none : core::CullMode::back }
    , depth_stencil_format { DXGI_FORMAT_D32_FLOAT }
{
    std::fill(render_target_formats, render_target_formats + sizeof(render_target_formats) / sizeof(DXGI_FORMAT), DXGI_FORMAT_UNKNOWN);
    render_target_formats[0] = DXGI_FORMAT_R8G8B8A8_UNORM; // Albedo (RGB + metallness A)
    render_target_formats[1] = DXGI_FORMAT_R10G10B10A2_UNORM; // Normals (RG), and roughness (B)
    render_target_formats[2] = DXGI_FORMAT_R11G11B10_FLOAT; // Emission/bloom
    render_target_formats[3] = DXGI_FORMAT_R16G16_FLOAT; // Motion

}
#pragma endregion

#pragma region MaterialStaticState
MaterialStaticState::MaterialStaticState(
    core::dx::d3d12::BasicRenderingServices& basic_rendering_services,
    MaterialPSOCompilationContext const& context,
    MaterialShaderDesc const& shader_desc
)
    : m_basic_rendering_services{ basic_rendering_services }
    , m_shader_function{ std::make_unique<core::dx::dxcompilation::ShaderFunction>(m_basic_rendering_services.globals(), core::dx::dxcompilation::ShaderFunctionRootUniformBuffers::base_values::All) }
    , m_material_parameters_ub_name{ shader_desc.material_parameters_uniform_buffer_name }
    , m_scene_parameters_ub_name{ shader_desc.scene_parameters_uniform_buffer_name }
{
    m_pso_descriptor.stream_output = context.stream_output;
    m_pso_descriptor.blend_state = context.blend_state;
    m_pso_descriptor.rasterization_descriptor = context.rasterization_descriptor;
    m_pso_descriptor.depth_stencil_descriptor = context.depth_stencil_descriptor;
    m_pso_descriptor.vertex_attributes = context.va_list;
    m_pso_descriptor.primitive_restart = false;
    m_pso_descriptor.primitive_topology_type = core::PrimitiveTopologyType::triangle;

    for (m_pso_descriptor.num_render_targets = 0;
        m_pso_descriptor.num_render_targets < 8;
        ++m_pso_descriptor.num_render_targets)
    {
        if (context.render_target_formats[m_pso_descriptor.num_render_targets] == DXGI_FORMAT_UNKNOWN)
        {
            break;
        }
        m_pso_descriptor.rtv_formats[m_pso_descriptor.num_render_targets] = context.render_target_formats[m_pso_descriptor.num_render_targets];
    }
    m_pso_descriptor.dsv_format = context.depth_stencil_format;

    auto* p_global_settings = &m_shader_function->globals().d3d12().globalSettings();
    core::MSAAMode msaa_mode = p_global_settings->msaaMode();
    auto* p_device = &m_shader_function->globals().d3d12().device();
    uint32_t num_quality_levels = std::numeric_limits<uint32_t>::max();
    for (int i = 0; i < static_cast<int>(m_pso_descriptor.num_render_targets); ++i)
    {
        core::dx::d3d12::FeatureMultisampleQualityLevels quality_level = p_device->queryFeatureQualityLevels(m_pso_descriptor.rtv_formats[i], static_cast<uint32_t>(msaa_mode));
        num_quality_levels = (std::min)(num_quality_levels, quality_level.num_quality_levels);
    }
    if (m_pso_descriptor.dsv_format != DXGI_FORMAT_UNKNOWN)
    {
        num_quality_levels = (std::min)(num_quality_levels,
            p_device->queryFeatureQualityLevels(m_pso_descriptor.dsv_format, static_cast<uint32_t>(msaa_mode)).num_quality_levels);
    }
    if (num_quality_levels == 0 || num_quality_levels == std::numeric_limits<uint32_t>::max())
    {
        msaa_mode = core::MSAAMode::none;
        num_quality_levels = 1;
    }
    m_pso_descriptor.multi_sampling_format = core::MultiSamplingFormat{ static_cast<uint32_t>(msaa_mode), num_quality_levels - 1 };

    assert(shader_desc.vertex_shader.p_internal && shader_desc.pixel_shader.p_internal);
    m_shader_function->createShaderStage(shader_desc.vertex_shader);
    m_shader_function->createShaderStage(shader_desc.pixel_shader);
    if (shader_desc.hull_shader.p_internal)
    {
        m_shader_function->createShaderStage(shader_desc.hull_shader);
    }
    if (shader_desc.domain_shader.p_internal)
    {
        m_shader_function->createShaderStage(shader_desc.domain_shader);
    }
    if (shader_desc.geometry_shader.p_internal)
    {
        m_shader_function->createShaderStage(shader_desc.geometry_shader);
    }
}

void MaterialStaticState::buildPipeline()
{
    m_shader_function->collectInputResourceBindings();
    m_rs_handle = m_shader_function->buildInputResourceBindings();

    m_pso_descriptor.vertex_shader = m_shader_function->getShaderStage(core::dx::dxcompilation::ShaderType::vertex)->getShaderBytecode();
    m_pso_descriptor.pixel_shader = m_shader_function->getShaderStage(core::dx::dxcompilation::ShaderType::pixel)->getShaderBytecode();
    if (auto* p_stage = m_shader_function->getShaderStage(core::dx::dxcompilation::ShaderType::hull))
        m_pso_descriptor.hull_shader = p_stage->getShaderBytecode();
    if (auto* p_stage = m_shader_function->getShaderStage(core::dx::dxcompilation::ShaderType::domain))
        m_pso_descriptor.domain_shader = p_stage->getShaderBytecode();
    if (auto* p_stage = m_shader_function->getShaderStage(core::dx::dxcompilation::ShaderType::geometry))
        m_pso_descriptor.geometry_shader = p_stage->getShaderBytecode();
    m_pso_descriptor.invalidateHash();

    core::dx::d3d12::caches::PSOBlobCache& pso_blob_cache = m_basic_rendering_services.globals().d3d12().psoBlobCache();
    m_pso_handle = pso_blob_cache.createGraphicsPSOBlobCompilationContract(m_pso_descriptor, m_rs_handle);
}

void MaterialStaticState::allocateDescriptors()
{
    core::dx::d3d12::Device& device = m_basic_rendering_services.globals().d3d12().device();
    if (std::optional<core::dx::dxcompilation::DescriptorTableId> sampler_table_id
        = m_shader_function->getReflectedDescriptorTableId(core::dx::dxcompilation::BindingDomain::pass, core::dx::d3d12::DescriptorHeapType::sampler))
    {
        m_sampler_table = m_shader_function->createDescriptorTable(*sampler_table_id,
            device.persistentDescriptorAllocator(core::dx::d3d12::DescriptorHeapType::sampler));
        m_shader_function->bindSampler(*m_sampler_table, "linear_sampler",
            core::FilterPack{ core::MinificationFilter::linear_mipmap_linear, core::MagnificationFilter::linear, 16,
                core::WrapMode::repeat, core::WrapMode::repeat, core::WrapMode::repeat },
            core::math::Vector4f{ 0.f });
    }
    m_instance_data_table_id = m_shader_function->getReflectedDescriptorTableId(
        core::dx::dxcompilation::BindingDomain::pass, core::dx::d3d12::DescriptorHeapType::cbv_srv_uav);

    m_material_parameters_cb_reflection = m_shader_function->getShaderStage(lexgine::core::dx::dxcompilation::ShaderType::pixel)->buildConstantBufferReflection(m_material_parameters_ub_name);
    m_scene_parameters_cb_reflection = m_shader_function->getShaderStage(lexgine::core::dx::dxcompilation::ShaderType::vertex)->buildConstantBufferReflection(m_scene_parameters_ub_name);
}

std::optional<uint32_t> MaterialStaticState::bindMaterialTexture(core::dx::d3d12::Resource const& texture) const
{
    return m_shader_function->bindBindlessTexture("material_textures", texture,
        m_basic_rendering_services.globals().d3d12().device().bindlessDescriptorCache());
}

void MaterialStaticState::bindDescriptorTables(core::dx::d3d12::CommandList& target_command_list) const
{
    m_shader_function->setBindlessDescriptorTables(target_command_list);
    if (m_sampler_table)
    {
        m_shader_function->setDescriptorTable(target_command_list, *m_sampler_table);
    }
}

void MaterialStaticState::bindMaterialParameters(
    core::dx::d3d12::CommandList& target_command_list, 
    core::dx::d3d12::ConstantBufferDataMapper const& data_mapper
) const
{
    auto allocation = m_basic_rendering_services.constantDataStream().allocateAndUpdate(data_mapper);
    m_shader_function->bindRootConstantBuffer(
        target_command_list, 
        core::dx::dxcompilation::ShaderFunctionConstantBufferRootIds::material_uniforms, 
        allocation->virtualGpuAddress()
    );
}

bool MaterialStaticState::bindPipeline(core::dx::d3d12::CommandList& target_command_list) const
{
    core::dx::d3d12::caches::PSOBlobCache& pso_blob_cache = m_basic_rendering_services.globals().d3d12().psoBlobCache();
    core::dx::d3d12::caches::RootSignatureBlobCache& rs_blob_cache = m_basic_rendering_services.globals().d3d12().rootSignatureBlobCache();

    auto [p_pso, pso_status] = pso_blob_cache.getGraphicsPipelineState(m_pso_handle);
    auto [p_root_signature, rs_status] = rs_blob_cache.getNativeRootSignature(m_rs_handle);
    if (!p_pso || !p_root_signature)
    {
        return false;
    }

    target_command_list.setPipelineState(*p_pso);
    target_command_list.setRootSignature(*p_root_signature);
    return true;
}

bool MaterialStaticState::bindInstanceData(
    core::dx::d3d12::CommandList& target_command_list,
    core::dx::d3d12::Resource const& instance_buffer,
    uint64_t first_buffer_element
) const
{
    if (!m_instance_data_table_id)
    {
        return true;
    }

    core::dx::d3d12::Device& device = m_basic_rendering_services.globals().d3d12().device();
    core::dx::dxcompilation::ShaderFunctionDescriptorTable instance_data_table =
        m_shader_function->createDescriptorTable(*m_instance_data_table_id, device.transientDescriptorAllocator());
    bool const bound = m_shader_function->bindTextureBuffer(instance_data_table, "object_data", instance_buffer,
        first_buffer_element, static_cast<uint32_t>(sizeof(core::math::Matrix4f)));
    if (bound)
    {
        m_shader_function->setDescriptorTable(target_command_list, instance_data_table);
    }
    return bound;
}

void MaterialStaticState::bindSceneParameters(
    core::dx::d3d12::CommandList& target_command_list, 
    core::dx::d3d12::ConstantBufferDataMapper& data_mapper
) const
{
    auto allocation = m_basic_rendering_services.constantDataStream().allocateAndUpdate(data_mapper);
    m_shader_function->bindRootConstantBuffer(
        target_command_list,
        core::dx::dxcompilation::ShaderFunctionConstantBufferRootIds::scene_uniforms,
        allocation->virtualGpuAddress()
    );
}


bool MaterialStaticState::operator==(MaterialStaticState const& other) const
{
    return m_pso_handle == other.m_pso_handle;
}

const char* const Material::c_material_parameters_uniform_buffer_name = "MaterialUniforms";


Material::Material(MaterialStaticState const& material_static_state)
    : m_material_static_state{ material_static_state }
    , m_material_parameters_cb_data_mapper{ material_static_state.getMaterialParametersUniformBufferReflection() }
{
    bindConstantBufferParameters();
}

Material::Material(Material&& other) noexcept
    : core::NamedEntity<Material>{ std::move(other) }
    , m_material_static_state{ other.m_material_static_state }
    , m_material_parameters_cb_data_mapper{ std::move(other.m_material_parameters_cb_data_mapper) }
    , m_emissive_factor{ other.m_emissive_factor }
    , m_alpha_mode{ other.m_alpha_mode }
    , m_alpha_cutoff{ other.m_alpha_cutoff }
    , m_is_double_sided{ other.m_is_double_sided }
    , m_lod_materials{ std::move(other.m_lod_materials) }
    , m_base_color_factor{ other.m_base_color_factor }
    , m_metallic_factor{ other.m_metallic_factor }
    , m_roughness_factor{ other.m_roughness_factor }
    , m_usage_flags{ other.m_usage_flags }
    , m_normal_texture_binding_id{ other.m_normal_texture_binding_id }
    , m_occlusion_texture_binding_id{ other.m_occlusion_texture_binding_id }
    , m_emissive_texture_binding_id{ other.m_emissive_texture_binding_id }
    , m_base_color_texture_binding_id{ other.m_base_color_texture_binding_id }
    , m_metallic_roughness_texture_binding_id{ other.m_metallic_roughness_texture_binding_id }
{
    bindConstantBufferParameters();
}

void Material::bindConstantBufferParameters()
{
    m_material_parameters_cb_data_mapper.addOrUpdateDataBinding("emissive_factor", m_emissive_factor);
    m_material_parameters_cb_data_mapper.addOrUpdateDataBinding("alpha_mode", m_alpha_mode);
    m_material_parameters_cb_data_mapper.addOrUpdateDataBinding("alpha_cutoff", m_alpha_cutoff);
    m_material_parameters_cb_data_mapper.addOrUpdateDataBinding("is_double_sided", m_is_double_sided);
    m_material_parameters_cb_data_mapper.addOrUpdateDataBinding("base_color_factor", m_base_color_factor);
    m_material_parameters_cb_data_mapper.addOrUpdateDataBinding("metallic_factor", m_metallic_factor);
    m_material_parameters_cb_data_mapper.addOrUpdateDataBinding("roughness_factor", m_roughness_factor);

    m_material_parameters_cb_data_mapper.addOrUpdateDataBinding("normal_tex_index", m_normal_texture_binding_id);
    m_material_parameters_cb_data_mapper.addOrUpdateDataBinding("occlusion_tex_index", m_occlusion_texture_binding_id);
    m_material_parameters_cb_data_mapper.addOrUpdateDataBinding("emissive_tex_index", m_emissive_texture_binding_id);
    m_material_parameters_cb_data_mapper.addOrUpdateDataBinding("albedo_tex_index", m_base_color_texture_binding_id);
    m_material_parameters_cb_data_mapper.addOrUpdateDataBinding("mr_tex_index", m_metallic_roughness_texture_binding_id);
    m_material_parameters_cb_data_mapper.addOrUpdateDataBinding("usage_flags", m_usage_flags);
}

void Material::setStringName(std::string const& entity_string_name)
{
    Entity::setStringName(entity_string_name);
}

void Material::setMetallicRoughness(MetallicRoughness const& value)
{
    m_base_color_factor = value.base_color_factor;
    m_metallic_factor = value.metallic_factor;
    m_roughness_factor = value.roughness_factor;

    if (value.p_base_color)
    {
        assert(value.p_base_color->p_texture_conversion_task->getStatus() == lexgine::conversion::TextureConversionStatus::completed);
        lexgine::conversion::TextureUploadWork* p_base_color_texture_upload_work = value.p_base_color->p_texture_conversion_task->getUploadWork();
        assert(p_base_color_texture_upload_work->isCompleted());
        if (std::optional<uint32_t> texture_index = m_material_static_state.bindMaterialTexture(p_base_color_texture_upload_work->resource()))
        {
            m_base_color_texture_binding_id = *texture_index;
            m_usage_flags |= MaterialDataTextureUsage::base_values::albedo;
        }
    }
    if (value.p_metallic_roughness)
    {
        assert(value.p_metallic_roughness->p_texture_conversion_task->getStatus() == lexgine::conversion::TextureConversionStatus::completed);
        lexgine::conversion::TextureUploadWork* p_metallic_roughness_texture_upload_work = value.p_metallic_roughness->p_texture_conversion_task->getUploadWork();
        assert(p_metallic_roughness_texture_upload_work->isCompleted());
        if (std::optional<uint32_t> texture_index = m_material_static_state.bindMaterialTexture(p_metallic_roughness_texture_upload_work->resource()))
        {
            m_metallic_roughness_texture_binding_id = *texture_index;
            m_usage_flags |= MaterialDataTextureUsage::base_values::metallic_roughness;
        }
    }
}

void Material::setNormalTexture(Texture* p_texture)
{
    if (!p_texture)
    {
        return;
    }
    assert(p_texture->p_texture_conversion_task->getStatus() == lexgine::conversion::TextureConversionStatus::completed);
    lexgine::conversion::TextureUploadWork* p_texture_upload_work = p_texture->p_texture_conversion_task->getUploadWork();
    assert(p_texture_upload_work->isCompleted());
    if (std::optional<uint32_t> texture_index = m_material_static_state.bindMaterialTexture(p_texture_upload_work->resource()))
    {
        m_normal_texture_binding_id = *texture_index;
        m_usage_flags |= MaterialDataTextureUsage::base_values::normal;
    }

}

void Material::setOcclusionTexture(Texture* p_texture)
{
    if (!p_texture)
    {
        return;
    }
    assert(p_texture->p_texture_conversion_task->getStatus() == lexgine::conversion::TextureConversionStatus::completed);
    lexgine::conversion::TextureUploadWork* p_texture_upload_work = p_texture->p_texture_conversion_task->getUploadWork();
    assert(p_texture_upload_work->isCompleted());
    if (std::optional<uint32_t> texture_index = m_material_static_state.bindMaterialTexture(p_texture_upload_work->resource()))
    {
        m_occlusion_texture_binding_id = *texture_index;
    }
}

void Material::setEmissiveTexture(Texture* p_texture)
{
    if (!p_texture)
    {
        return;
    }
    assert(p_texture->p_texture_conversion_task->getStatus() == lexgine::conversion::TextureConversionStatus::completed);
    lexgine::conversion::TextureUploadWork* p_texture_upload_work = p_texture->p_texture_conversion_task->getUploadWork();
    assert(p_texture_upload_work->isCompleted());
    if (std::optional<uint32_t> texture_index = m_material_static_state.bindMaterialTexture(p_texture_upload_work->resource()))
    {
        m_emissive_texture_binding_id = *texture_index;
        m_usage_flags |= MaterialDataTextureUsage::base_values::emissive;
    }
}

#pragma endregion

}
