#ifndef ATLAS_RESOLVE_H
#define ATLAS_RESOLVE_H

struct AtlasEntry
{
    uint2 offset;
    uint2 size;
    uint texture_index;
    uint resolve_channels_mask;
    uint2 padding;
};

struct AtlasInfo
{
    uint2 atlas_size;
    uint2 padding;
};

struct AtlasResolveVertex
{
    float4 position : SV_Position;
    nointerpolation uint instance_id : SV_InstanceID;
};

float4 apply_color_channel_mask(float4 color, uint mask)
{
    uint m = mask & 0xFu;
    if (countbits(m) == 1u)
    {
        float v = dot(color, float4(m & 1u, (m >> 1u) & 1u, (m >> 2u) & 1u, (m >> 3u) & 1u));
        return float4(v, v, v, 1.0);
    }
    return float4(
        (m & 1u) ? color.r : 0.0,
        (m & 2u) ? color.g : 0.0,
        (m & 4u) ? color.b : 0.0,
        (m & 8u) ? color.a : 1.0
    );
}

#endif
