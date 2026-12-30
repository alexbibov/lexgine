#include <cassert>

#include "dsv_descriptor.h"
#include "resource.h"

using namespace lexgine::core::dx::d3d12;

namespace
{

DXGI_FORMAT resolveDsvFormat(DXGI_FORMAT format)
{
    switch (format)
    {
    case DXGI_FORMAT_R16_TYPELESS:
        return DXGI_FORMAT_D16_UNORM;

    case DXGI_FORMAT_R32_TYPELESS:
        return DXGI_FORMAT_D32_FLOAT;

    case DXGI_FORMAT_R24G8_TYPELESS:
        return DXGI_FORMAT_D24_UNORM_S8_UINT;

    case DXGI_FORMAT_R32G8X24_TYPELESS:
        return DXGI_FORMAT_D32_FLOAT_S8X24_UINT;

    default:
        return format;
    }
}

}  // namespace


DSVDescriptor::DSVDescriptor(Resource const& resource, 
    DSVTextureInfo const& texture_info, DSVFlags flags)
    : HashableDescriptor{ resource }
    , m_resource_ref{ resource }
{
    auto resource_desc = resource.descriptor();

    assert(resource_desc.dimension == ResourceDimension::texture1d
        || resource_desc.dimension == ResourceDimension::texture2d);

    m_native.Format = resolveDsvFormat(resource_desc.format);
    m_native.Flags = static_cast<D3D12_DSV_FLAGS>(flags);

    switch (resource_desc.dimension)
    {
    case ResourceDimension::texture1d:
        m_native.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE1D;
        m_native.Texture1D.MipSlice = static_cast<UINT>(texture_info.mip_level_slice);
        break;

    case ResourceDimension::texture2d:
        m_native.ViewDimension = resource_desc.multisampling_format.count <= 1
            ? D3D12_DSV_DIMENSION_TEXTURE2D
            : D3D12_DSV_DIMENSION_TEXTURE2DMS;
        m_native.Texture2D.MipSlice = static_cast<UINT>(texture_info.mip_level_slice);
        break;
    }
}

DSVDescriptor::DSVDescriptor(Resource const& resource, 
    DSVTextureArrayInfo const& texture_array_info, DSVFlags flags)
    : HashableDescriptor{ resource }
    , m_resource_ref{ resource }
{
    auto resource_desc = resource.descriptor();

    assert(resource_desc.dimension == ResourceDimension::texture1d
        || resource_desc.dimension == ResourceDimension::texture2d);

    m_native.Format = resolveDsvFormat(resource_desc.format);
    m_native.Flags = static_cast<D3D12_DSV_FLAGS>(flags);

    switch (resource_desc.dimension)
    {
    case ResourceDimension::texture1d:
        m_native.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE1DARRAY;
        m_native.Texture1DArray.FirstArraySlice = static_cast<UINT>(texture_array_info.first_array_element);
        m_native.Texture1DArray.ArraySize = static_cast<UINT>(texture_array_info.num_array_elements);
        m_native.Texture1DArray.MipSlice = static_cast<UINT>(texture_array_info.mip_level_slice);
        break;

    case ResourceDimension::texture2d:
        if (resource_desc.multisampling_format.count <= 1)
        {
            m_native.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
            m_native.Texture2DArray.FirstArraySlice = static_cast<UINT>(texture_array_info.first_array_element);
            m_native.Texture2DArray.ArraySize = static_cast<UINT>(texture_array_info.num_array_elements);
            m_native.Texture2DArray.MipSlice = static_cast<UINT>(texture_array_info.mip_level_slice);
        }
        else
        {
            m_native.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DMSARRAY;
            m_native.Texture2DMSArray.FirstArraySlice = static_cast<UINT>(texture_array_info.first_array_element);
            m_native.Texture2DMSArray.ArraySize = static_cast<UINT>(texture_array_info.mip_level_slice);
        }
        break;
    }
}

void DSVDescriptor::overrideFormat(DXGI_FORMAT format)
{
    m_native.Format = format;
}

Resource const& DSVDescriptor::associatedResource() const
{
    return m_resource_ref;
}

uint32_t DSVDescriptor::mipmapLevel() const
{
    switch (m_native.ViewDimension)
    {
    case D3D12_DSV_DIMENSION_TEXTURE1D:
    case D3D12_DSV_DIMENSION_TEXTURE1DARRAY:
    case D3D12_DSV_DIMENSION_TEXTURE2D:
    case D3D12_DSV_DIMENSION_TEXTURE2DARRAY:
        return m_native.Texture1D.MipSlice;

    case D3D12_DSV_DIMENSION_TEXTURE2DMS:
    case D3D12_DSV_DIMENSION_TEXTURE2DMSARRAY:
        return 0;
    }

    return static_cast<uint32_t>(-1);
}

std::pair<uint64_t, uint32_t> DSVDescriptor::arrayOffsetAndSize() const
{
    switch (m_native.ViewDimension)
    {
    case D3D12_DSV_DIMENSION_TEXTURE1D:
    case D3D12_DSV_DIMENSION_TEXTURE2D:
    case D3D12_DSV_DIMENSION_TEXTURE2DMS:
        return std::make_pair(0U, 1U);

    case D3D12_DSV_DIMENSION_TEXTURE1DARRAY:
    case D3D12_DSV_DIMENSION_TEXTURE2DARRAY:
        return std::make_pair(m_native.Texture1DArray.FirstArraySlice,
            static_cast<uint32_t>(m_native.Texture1DArray.ArraySize));

    case D3D12_DSV_DIMENSION_TEXTURE2DMSARRAY:
        return std::make_pair(m_native.Texture2DMSArray.FirstArraySlice,
            static_cast<uint32_t>(m_native.Texture2DMSArray.ArraySize));
    }

    return std::make_pair(static_cast<uint64_t>(-1), static_cast<uint32_t>(-1));
}
