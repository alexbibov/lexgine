#include <algorithm>
#include <cstring>
#include <unordered_set>

#include "engine/core/globals.h"
#include "engine/core/exception.h"
#include "engine/core/viewport.h"
#include "engine/core/dx/d3d12/command_list.h"
#include "engine/core/dx/d3d12/device.h"
#include "engine/core/dx/d3d12/descriptor_allocator.h"
#include "engine/core/dx/d3d12/resource_barrier_pack.h"
#include "engine/core/dx/d3d12/rtv_descriptor.h"
#include "engine/core/dx/d3d12/caches/pso_blob_cache.h"
#include "engine/core/dx/dxcompilation/shader_stage.h"

#include "texture_resolve_atlas.h"

namespace lexgine::core::tools
{

using namespace dx;
using namespace dx::d3d12;

namespace
{

constexpr DXGI_FORMAT c_atlas_format = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr uint32_t c_atlas_info_size = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT;

// Matches AtlasEntry in atlas_resolve.hlsli.
struct ShaderAtlasEntry
{
    uint32_t offset[2];
    uint32_t size[2];
    uint32_t texture_index;
    uint32_t resolve_channels_mask;
    uint32_t padding[2];
};

static_assert(sizeof(ShaderAtlasEntry) == 32);
static_assert(c_atlas_info_size % sizeof(ShaderAtlasEntry) == 0);

}

TextureResolveAtlas::ResolvePass::ResolvePass(Globals& globals)
    : shader_function{ globals, dxcompilation::ShaderFunctionRootUniformBuffers::base_values::None }
{
}

TextureResolveAtlas::TextureResolveAtlas(Globals& globals)
    : m_device{ globals.d3d12().device() }
    , m_passes{ ResolvePass{ globals }, ResolvePass{ globals } }
{
    auto& shader_cache = globals.d3d12().hlslShaderBlobCache();
    caches::HLSLFileTranslationUnit vs{ globals, "atlas_resolve.vs", "resolve/atlas_resolve.vs.hlsl" };
    caches::HLSLFileTranslationUnit ps{ globals, "atlas_resolve.ps", "resolve/atlas_resolve.ps.hlsl" };
    caches::HLSLFileTranslationUnit ps_ms{ globals, "atlas_resolve_ms.ps", "resolve/atlas_resolve.ps.hlsl" };
    auto vs_handle = shader_cache.createHLSLShaderBlobCompilationContract(
        vs, dxcompilation::ShaderModel::model_61, dxcompilation::ShaderType::vertex, "VSMain");
    std::array ps_handles{
        shader_cache.createHLSLShaderBlobCompilationContract(
            ps, dxcompilation::ShaderModel::model_61, dxcompilation::ShaderType::pixel, "PSMain"),
        shader_cache.createHLSLShaderBlobCompilationContract(
            ps_ms, dxcompilation::ShaderModel::model_61, dxcompilation::ShaderType::pixel, "PSMain", { { "MS_RESOLVE", "1" } })
    };
    shader_cache.createShaderBlobs();
    shader_cache.waitTillReady();

    auto& root_cache = globals.d3d12().rootSignatureBlobCache();
    auto& pso_cache = globals.d3d12().psoBlobCache();
    std::array<caches::RootSignatureHandle, 2> root_handles{};
    std::array<caches::GraphicsPSOHandle, 2> pipeline_handles{};
    for (size_t i = 0; i < m_passes.size(); ++i)
    {
        auto& pass = m_passes[i];
        auto& shader = pass.shader_function;
        auto* vs_stage = shader.createShaderStage(vs_handle);
        auto* ps_stage = shader.createShaderStage(ps_handles[i]);
        vs_stage->build();
        ps_stage->build();
        shader.collectInputResourceBindings();
        root_handles[i] = shader.buildInputResourceBindings();

        auto inputs_id = shader.getReflectedDescriptorTableId(dxcompilation::BindingDomain::pass, DescriptorHeapType::cbv_srv_uav);
        if (!inputs_id)
        {
            LEXGINE_THROW_ERROR_FROM_NAMED_ENTITY(this, "Texture resolve atlas: missing shader input table");
        }
        pass.inputs = shader.createDescriptorTable(*inputs_id, m_device.persistentDescriptorAllocator(DescriptorHeapType::cbv_srv_uav));

        if (i == 0)
        {
            auto samplers_id = shader.getReflectedDescriptorTableId(dxcompilation::BindingDomain::pass, DescriptorHeapType::sampler);
            if (!samplers_id)
            {
                LEXGINE_THROW_ERROR_FROM_NAMED_ENTITY(this, "Texture resolve atlas: missing sampler table");
            }
            pass.samplers = shader.createDescriptorTable(*samplers_id, m_device.persistentDescriptorAllocator(DescriptorHeapType::sampler));
            if (!shader.bindSampler(pass.samplers, "linear_sampler",
                FilterPack{ MinificationFilter::linear, MagnificationFilter::linear, 1, WrapMode::clamp, WrapMode::clamp, WrapMode::clamp },
                math::Vector4f{ 0.f }))
            {
                LEXGINE_THROW_ERROR_FROM_NAMED_ENTITY(this, "Texture resolve atlas: unable to bind the linear sampler");
            }
        }

        GraphicsPSODescriptor descriptor{};
        descriptor.rtv_formats[0] = c_atlas_format;
        descriptor.num_render_targets = 1;
        descriptor.primitive_topology_type = PrimitiveTopologyType::triangle;
        descriptor.rasterization_descriptor = RasterizerDescriptor{ FillMode::solid, CullMode::none };
        descriptor.depth_stencil_descriptor = DepthStencilDescriptor{ false, false, ComparisonFunction::always };
        descriptor.node_mask = 1;
        descriptor.vertex_shader = vs_stage->getShaderBytecode();
        descriptor.pixel_shader = ps_stage->getShaderBytecode();
        if (!descriptor.vertex_shader || !descriptor.pixel_shader)
        {
            LEXGINE_THROW_ERROR_FROM_NAMED_ENTITY(this, "Texture resolve atlas: shader compilation failed");
        }
        pipeline_handles[i] = pso_cache.createGraphicsPSOBlobCompilationContract(descriptor, root_handles[i]);
    }

    root_cache.createRootSignatures();
    root_cache.waitTillReady();
    pso_cache.createPipelineStates();
    pso_cache.waitTillReady();
    for (size_t i = 0; i < m_passes.size(); ++i)
    {
        auto& pass = m_passes[i];
        pass.root_signature = root_cache.getNativeRootSignature(root_handles[i]).first;
        pass.pipeline = pso_cache.getGraphicsPipelineState(pipeline_handles[i]).first;
        if (!pass.root_signature || !pass.pipeline)
        {
            LEXGINE_THROW_ERROR_FROM_NAMED_ENTITY(this, "Texture resolve atlas: unable to create graphics pipeline");
        }
    }

    m_atlas_rtv = m_device.persistentDescriptorAllocator(DescriptorHeapType::rtv).allocateDescriptorTable(1);
}

TextureResolveAtlas::~TextureResolveAtlas() = default;

Resource const& TextureResolveAtlas::atlasTexture() const
{
    if (!m_atlas_texture)
    {
        LEXGINE_THROW_ERROR_FROM_NAMED_ENTITY(this, "Texture resolve atlas: no atlas has been created");
    }
    return m_atlas_texture;
}

TextureResolveAtlas::AtlasFrame TextureResolveAtlas::atlasFrame(size_t index) const
{
    return m_entries.at(index).frame;
}

void TextureResolveAtlas::reset()
{
    m_entries.clear();
    m_atlas_size = { 0, 0 };
    m_next_frame = { 0, 0 };
    m_row_height = 0;
    m_atlas_dirty = false;
    m_atlas_texture = {};
    for (auto& pass : m_passes)
    {
        pass.inputs_buffer = {};
        pass.instance_count = 0;
    }
}

size_t TextureResolveAtlas::addResourceForResolve(Resource const& resource, math::Vector2u const& target_size, AtlasResolveChannels resolve_channels)
{
    assert(resource);

    ResourceDescriptor const& descriptor = resource.descriptor();
    assert(descriptor.dimension == ResourceDimension::texture2d && descriptor.depth == 1
        && !descriptor.flags.isSet(ResourceFlags::base_values::deny_shader_resource)
        && resource != m_atlas_texture);
    

    constexpr unsigned int border_width = 2 * c_atlas_frame_border;
    assert(target_size.x != 0 && target_size.y != 0
        && target_size.x <= c_atlas_dimension - border_width && target_size.y <= c_atlas_dimension - border_width);

    unsigned int width = target_size.x + border_width;
    unsigned int height = target_size.y + border_width;
    math::Vector2u next_frame = m_next_frame;
    auto row_height = m_row_height;
    if (next_frame.x + width > c_atlas_dimension)
    {
        next_frame.x = 0;
        next_frame.y += row_height;
        row_height = 0;
    }
    if (next_frame.y + height > c_atlas_dimension)
    {
        LEXGINE_THROW_ERROR_FROM_NAMED_ENTITY(this, "Texture resolve atlas: no space for the requested frame");
    }

    bool multisampled = descriptor.multisampling_format.count > 1;
    std::optional<uint32_t> texture_index = m_passes[multisampled].shader_function.bindBindlessTexture(
        "source_textures", resource, m_device.bindlessDescriptorCache());
    if (!texture_index)
    {
        LEXGINE_THROW_ERROR_FROM_NAMED_ENTITY(this, "Texture resolve atlas: unable to bind the source texture");
    }

    size_t index = m_entries.size();
    m_entries.push_back({ resource,
        { target_size, { next_frame.x + c_atlas_frame_border, next_frame.y + c_atlas_frame_border }, resolve_channels },
        *texture_index, multisampled });

    m_atlas_size.x = (std::max)(m_atlas_size.x, next_frame.x + width);
    m_atlas_size.y = (std::max)(m_atlas_size.y, next_frame.y + height);
    m_next_frame = { next_frame.x + width, next_frame.y };
    m_row_height = (std::max)(row_height, height);
    m_atlas_dirty = true;
    return index;
}

size_t TextureResolveAtlas::addResourceForResolve(Resource const& resource, unsigned int target_width, AtlasResolveChannels resolve_channels)
{
    if (!resource || resource.descriptor().dimension != ResourceDimension::texture2d)
    {
        LEXGINE_THROW_ERROR_FROM_NAMED_ENTITY(this, "Texture resolve atlas: expected a 2D source texture");
    }

    auto const& descriptor = resource.descriptor();
    uint64_t height = (uint64_t{ target_width } * descriptor.height + descriptor.width / 2) / descriptor.width;
    height = (std::max)(uint64_t{ 1 }, height);
    if (height > c_atlas_dimension)
    {
        LEXGINE_THROW_ERROR_FROM_NAMED_ENTITY(this, "Texture resolve atlas: aspect-preserving target height exceeds the atlas dimensions");
    }
    return addResourceForResolve(resource, { target_width, static_cast<unsigned int>(height) }, resolve_channels);
}

void TextureResolveAtlas::prepareAtlas()
{
    ResourceDescriptor atlas_descriptor = ResourceDescriptor::createTexture2D(m_atlas_size.x, m_atlas_size.y, 1, c_atlas_format, 1, ResourceFlags::base_values::render_target);
    auto atlas = CommittedResource{
        m_device, 
        ResourceState::base_values::pixel_shader,
        ResourceOptimizedClearValue{ c_atlas_format, math::Vector4f{0.f, 0.f, 0.f, 0.f} },
        atlas_descriptor,
        AbstractHeapType::_default, 
        HeapCreationFlags::base_values::allow_only_rt_ds 
    };

    std::array<std::vector<ShaderAtlasEntry>, 2> entries_by_pass;
    for (auto const& entry : m_entries)
    {
        auto const& frame = entry.frame;
        entries_by_pass[entry.multisampled].push_back({
            { frame.offset.x, frame.offset.y }, 
            { frame.target_size.x, frame.target_size.y }, 
            entry.texture_index, 
            static_cast<uint32_t>(entry.frame.resolve_channels_mask.getValue()),
            {}
        });
    }

    // Keep AtlasInfo at the front of each upload buffer, aligned for the CBV.
    std::array<uint32_t, 4> atlas_info{ m_atlas_size.x, m_atlas_size.y, 0, 0 };
    for (size_t i = 0; i < m_passes.size(); ++i)
    {
        auto const& entries = entries_by_pass[i];
        if (entries.empty())
        {
            continue;
        }

        uint64_t entry_bytes = entries.size() * sizeof(ShaderAtlasEntry);
        CommittedResource buffer{ m_device, ResourceState::base_values::generic_read, {},
            ResourceDescriptor::createBuffer(c_atlas_info_size + entry_bytes),
            AbstractHeapType::upload, HeapCreationFlags::base_values::allow_only_buffers };
        auto* data = static_cast<std::byte*>(buffer.map(0, 0, 0));
        std::memcpy(data, atlas_info.data(), sizeof(atlas_info));
        std::memcpy(data + c_atlas_info_size, entries.data(), entry_bytes);
        buffer.unmap();

        auto& pass = m_passes[i];
        if (!pass.shader_function.bindConstantBuffer(pass.inputs, "atlas_info", buffer, 0, c_atlas_info_size)
            || !pass.shader_function.bindTextureBuffer(pass.inputs, "atlas_entries",
                buffer, c_atlas_info_size / sizeof(ShaderAtlasEntry), sizeof(ShaderAtlasEntry)))
        {
            LEXGINE_THROW_ERROR_FROM_NAMED_ENTITY(this, "Texture resolve atlas: unable to bind frame data");
        }
        pass.inputs_buffer = std::move(buffer);
        pass.instance_count = static_cast<uint32_t>(entries.size());
    }

    m_atlas_rtv.p_heap->createRenderTargetViewDescriptor(m_atlas_rtv.offset, RTVDescriptor{ atlas, RTVTextureInfo{} });
    m_atlas_texture = std::move(atlas);
    m_atlas_dirty = false;
}

void TextureResolveAtlas::run(CommandList& command_list)
{
    if (m_entries.empty())
    {
        return;
    }
    if (command_list.commandType() != CommandType::direct || &command_list.device() != &m_device)
    {
        LEXGINE_THROW_ERROR_FROM_NAMED_ENTITY(this, "Texture resolve atlas: expected a direct command list from the atlas device");
    }
    if (m_atlas_dirty)
    {
        prepareAtlas();
    }

    constexpr auto shader_state = ResourceState::base_values::pixel_shader;
    constexpr auto target_state = ResourceState::base_values::render_target;
    DynamicResourceBarrierPack before;
    DynamicResourceBarrierPack after;
    before.addTransitionBarrier(&m_atlas_texture, shader_state, target_state);
    after.addTransitionBarrier(&m_atlas_texture, target_state, shader_state);

    std::unordered_set<ID3D12Resource*> transitioned;
    for (auto const& entry : m_entries)
    {
        auto const& resource = entry.resource;
        auto const& state = resource.defaultState();
        if (!state.isSet(shader_state) && transitioned.insert(resource.native().Get()).second)
        {
            before.addTransitionBarrier(&resource, state, shader_state);
            after.addTransitionBarrier(&resource, shader_state, state);
        }
    }

    before.applyBarriers(command_list);
    std::array<DescriptorHeap const*, 2> heaps{
        &m_device.descriptorHeap(DescriptorHeapType::cbv_srv_uav),
        &m_device.descriptorHeap(DescriptorHeapType::sampler)
    };
    command_list.setDescriptorHeaps(heaps);
    command_list.outputMergerSetRenderTargets(&m_atlas_rtv, 1, nullptr, 0);
    command_list.clearRenderTargetView(m_atlas_rtv, 0, math::Vector4f{ 0.f });

    math::Vector2f atlas_size{ static_cast<float>(m_atlas_size.x), static_cast<float>(m_atlas_size.y) };
    command_list.rasterizerStateSetViewports({ Viewport{ { 0.f, 0.f }, atlas_size, { 0.f, 1.f } } });
    command_list.rasterizerStateSetScissorRectangles({ math::Rectangle{ { 0.f, 0.f }, atlas_size.x, atlas_size.y } });
    command_list.inputAssemblySetPrimitiveTopology(PrimitiveTopology::triangle_list);

    for (auto const& pass : m_passes)
    {
        if (pass.instance_count == 0)
        {
            continue;
        }

        command_list.setPipelineState(*pass.pipeline);
        command_list.setRootSignature(*pass.root_signature);
        pass.shader_function.setDescriptorTable(command_list, pass.inputs);
        pass.shader_function.setBindlessDescriptorTables(command_list);
        if (pass.samplers.id != dxcompilation::ShaderFunctionDescriptorTable::c_invalid_id)
        {
            pass.shader_function.setDescriptorTable(command_list, pass.samplers);
        }
        command_list.drawInstanced(6, pass.instance_count, 0, 0);
    }
    after.applyBarriers(command_list);
}

}
