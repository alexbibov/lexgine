#ifndef LEXGINE_SCENEGRAPH_MATERIAL_H
#define LEXGINE_SCENEGRAPH_MATERIAL_H

#include <cstdint>
#include <memory>
#include <vector>
#include <string>

#include <engine/core/entity.h>
#include <engine/core/math/vector_types.h>
#include <engine/core/dx/dxcompilation/shader_function.h>
#include <engine/core/dx/d3d12/lexgine_core_dx_d3d12_fwd.h>
#include <engine/core/dx/d3d12/constant_buffer_reflection.h>
#include <engine/core/dx/d3d12/constant_buffer_data_mapper.h>
#include <engine/core/dx/d3d12/pipeline_state.h>
#include <engine/core/dx/d3d12/caches/pso_blob_cache.h>
#include <engine/core/stream_output.h>
#include <engine/core/vertex_attributes.h>
#include <engine/core/misc/hash_value.h>
#include <engine/core/misc/flags.h>
#include <engine/core/dx/dxcompilation/shader_function.h>
#include <engine/conversion/lexgine_conversion_fwd.h>

#include "lexgine_scenegraph_fwd.h"
#include "image.h"

namespace lexgine::scenegraph {

struct Texture {
    Image image;
    int sampler_id;
    lexgine::conversion::TextureConversionTask const* p_texture_conversion_task;
};

struct TextureInfo {
    std::string textureName;
    std::vector<glm::vec2> uvCoordinates;
    std::unique_ptr<Image> texture;
};

enum class AlphaMode
{
    opaque = 0,
    mask,
    blend
};

BEGIN_FLAGS_DECLARATION(MaterialDataTextureUsage)
FLAG(albedo, 0x1)
FLAG(normal, 0x2)
FLAG(metallic_roughness, 0x4)
FLAG(emissive, 0x8)
END_FLAGS_DECLARATION(MaterialDataTextureUsage);

struct MaterialPSOCompilationContext
{
    core::VertexAttributeSpecificationList va_list;
    DXGI_FORMAT render_target_formats[8];
    DXGI_FORMAT depth_stencil_format;
    core::BlendState blend_state;
    core::RasterizerDescriptor rasterization_descriptor;
    core::DepthStencilDescriptor depth_stencil_descriptor;
    core::StreamOutput stream_output;

    MaterialPSOCompilationContext(core::VertexAttributeSpecificationList const& va_list, bool double_sided = false);
};

struct MaterialShaderDesc
{
    core::dx::d3d12::caches::HLSLShaderHandle vertex_shader;
    core::dx::d3d12::caches::HLSLShaderHandle hull_shader;
    core::dx::d3d12::caches::HLSLShaderHandle domain_shader;
    core::dx::d3d12::caches::HLSLShaderHandle geometry_shader;
    core::dx::d3d12::caches::HLSLShaderHandle pixel_shader;

    std::string material_parameters_uniform_buffer_name;
    std::string scene_parameters_uniform_buffer_name;
};

class MaterialStaticState : public core::NamedEntity<MaterialStaticState>
{
public:
    constexpr static uint32_t c_reserved_srv_space_id_for_bindless_resources = 50;

    MaterialStaticState(
        core::dx::d3d12::BasicRenderingServices& basic_rendering_services,
        MaterialPSOCompilationContext const& context,
        MaterialShaderDesc const& shader_desc
    );

    void buildPipeline();     //! create PSO compilation contract in PSOBlobCache
    void allocateDescriptors();    //! allocates persistent descriptor tables required by the associated shaders

    core::dx::d3d12::ConstantBufferReflection const& getMaterialParametersUniformBufferReflection() const { return m_material_parameters_cb_reflection; }
    core::dx::d3d12::ConstantBufferReflection const& getObjectParametersUniformBufferReflection() const { return m_object_parameters_cb_reflection; }
    core::dx::d3d12::ConstantBufferReflection const& getSceneParametersUniformBufferReflection() const { return m_scene_parameters_cb_reflection; }
    core::dx::dxcompilation::ShaderStage* getShaderStage(core::dx::dxcompilation::ShaderType shader_type) const
    {
        return m_shader_function->getShaderStage(shader_type);
    }

    //! writes descriptor of @param texture into the bindless material texture array and returns its index in the array
    std::optional<uint32_t> bindMaterialTexture(core::dx::d3d12::Resource const& texture) const;

    //! binds bindless descriptor tables and the shared sampler table of the material pipeline
    void bindDescriptorTables(core::dx::d3d12::CommandList& target_command_list) const;

    void bindMaterialParameters(
        core::dx::d3d12::CommandList& target_command_list,
        core::dx::d3d12::ConstantBufferDataMapper const& data_mapper
    ) const;

    //! fetches the compiled pipeline state and the root signature of the material from the caches and sets them on @param target_command_list.
    //! Returns 'false' if the pipeline or the root signature is not compiled yet
    bool bindPipeline(core::dx::d3d12::CommandList& target_command_list) const;

    //! writes the view of the per-instance data buffer into the material's descriptor table and binds the table.
    //! The view covers @param instance_buffer starting from @param first_buffer_element up to the end of the buffer
    bool bindInstanceData(
        core::dx::d3d12::CommandList& target_command_list,
        core::dx::d3d12::Resource const& instance_buffer,
        uint64_t first_buffer_element
    ) const;

    void bindSceneParameters(
        core::dx::d3d12::CommandList& target_command_list,
        core::dx::d3d12::ConstantBufferDataMapper& data_mapper
    ) const;

    core::dx::d3d12::GraphicsPSODescriptor const& pipelineDescriptor() const { return m_pso_descriptor; }

    bool operator==(MaterialStaticState const& other) const;

private:
    core::dx::d3d12::BasicRenderingServices& m_basic_rendering_services;
    std::unique_ptr<core::dx::dxcompilation::ShaderFunction> m_shader_function;
    std::string m_material_parameters_ub_name;
    std::string m_scene_parameters_ub_name;
    core::dx::d3d12::ConstantBufferReflection m_material_parameters_cb_reflection;
    core::dx::d3d12::ConstantBufferReflection m_object_parameters_cb_reflection;
    core::dx::d3d12::ConstantBufferReflection m_scene_parameters_cb_reflection;
    core::dx::d3d12::GraphicsPSODescriptor m_pso_descriptor;
    core::dx::d3d12::caches::RootSignatureHandle m_rs_handle { nullptr };
    core::dx::d3d12::caches::GraphicsPSOHandle m_pso_handle { nullptr };
    std::optional<core::dx::dxcompilation::ShaderFunctionDescriptorTable> m_sampler_table;
    std::optional<core::dx::dxcompilation::DescriptorTableId> m_instance_data_table_id;
};

class Material : public core::NamedEntity<Material>
{
public:
    static const char* const c_material_parameters_uniform_buffer_name;

public:
    struct MetallicRoughness
    {
        core::math::Vector4f base_color_factor;
        float metallic_factor;
        float roughness_factor;
        Texture* p_base_color;
        Texture* p_metallic_roughness;
    };

public:
    Material(MaterialStaticState const& material_static_state);
    Material(Material&& other) noexcept;

    void setStringName(std::string const& entity_string_name);

    void setEmissiveFactor(glm::vec3 const& value) { m_emissive_factor = value; }
    void setAlphaMode(AlphaMode value) { m_alpha_mode = static_cast<uint32_t>(value); }
    void setAlphaCutoff(float value) { m_alpha_cutoff = value; }
    void setDoubleSided(bool value) { m_is_double_sided = value ? 1u : 0u; }

    void setMetallicRoughness(MetallicRoughness const& value);
    void setNormalTexture(Texture* p_texture);
    void setOcclusionTexture(Texture* p_texture);
    void setEmissiveTexture(Texture* p_texture);

    MaterialStaticState const& getStaticState() const { return m_material_static_state; }
    core::dx::d3d12::ConstantBufferDataMapper const& getMaterialConstants() const { return m_material_parameters_cb_data_mapper; }

private:
    void bindConstantBufferParameters();

private:
    MaterialStaticState const& m_material_static_state;
    core::dx::d3d12::ConstantBufferDataMapper m_material_parameters_cb_data_mapper;
    
    core::math::Vector3f m_emissive_factor{ 0.f };
    uint32_t m_alpha_mode{ static_cast<uint32_t>(AlphaMode::opaque) };
    float m_alpha_cutoff{ 0.5f };
    uint32_t m_is_double_sided{ 0 };
    std::vector<Material*> m_lod_materials;

    core::math::Vector4f m_base_color_factor{ 1.f };
    float m_metallic_factor{ 1.f };
    float m_roughness_factor{ 1.f };

    MaterialDataTextureUsage m_usage_flags;

    size_t m_normal_texture_binding_id{ 0 };
    size_t m_occlusion_texture_binding_id{ 0 };
    size_t m_emissive_texture_binding_id{ 0 };

    size_t m_base_color_texture_binding_id{ 0 };
    size_t m_metallic_roughness_texture_binding_id{ 0 };
};



}

#endif
