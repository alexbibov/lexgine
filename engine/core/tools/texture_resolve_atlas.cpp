#include "engine/core/globals.h"
#include "engine/core/dx/d3d12/device.h"
#include "engine/core/dx/d3d12/caches/hlsl_shader_blob_cache.h"
#include "engine/core/dx/dxcompilation/shader_stage.h"
#include "engine/core/dx/d3d12/resource.h"

#include "texture_resolve_atlas.h"

namespace lexgine::core::tools
{

TextureResolveAtlas::TextureResolveAtlas(Globals& globals)
    : m_globals { globals }
    , m_device { globals.d3d12().device() }
    , m_shader_function { globals, dx::dxcompilation::ShaderFunctionRootUniformBuffers::base_values::None }
{
    dx::d3d12::caches::HLSLShaderBlobCache& hlsl_shader_blob_cache = globals.d3d12().hlslShaderBlobCache();
    
    dx::d3d12::caches::HLSLFileTranslationUnit translation_unit_vs { globals, "atlas_resolve.vs", "resolve/atlas_resolve.vs.hlsl" };
    dx::d3d12::caches::HLSLShaderHandle vs_handle = hlsl_shader_blob_cache.createHLSLShaderBlobCompilationContract(
        translation_unit_vs, dx::dxcompilation::ShaderModel::model_61, dx::dxcompilation::ShaderType::vertex, "VSMain");

    dx::d3d12::caches::HLSLFileTranslationUnit translation_unit_ps { globals, "atlas_resolve.ps", "resolve/atlas_resolve.ps.hlsl" };
    dx::d3d12::caches::HLSLShaderHandle ps_handle = hlsl_shader_blob_cache.createHLSLShaderBlobCompilationContract(
        translation_unit_ps, dx::dxcompilation::ShaderModel::model_61, dx::dxcompilation::ShaderType::pixel, "PSMain");

    dx::dxcompilation::ShaderStage* p_vs_stage = m_shader_function.createShaderStage(vs_handle);
    dx::dxcompilation::ShaderStage* p_ps_stage = m_shader_function.createShaderStage(ps_handle);
    p_vs_stage->build();
    p_ps_stage->build();
    m_shader_function.collectInputResourceBindings();
    m_rs_handle = m_shader_function.buildInputResourceBindings();
}

TextureResolveAtlas::~TextureResolveAtlas() = default;

dx::d3d12::Resource const& TextureResolveAtlas::atlasTexture() const
{
    return *m_atlas_texture;
}

}