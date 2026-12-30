#include "common/common.hlsli"
#include "resolve_common.hlsli"
#include "atlas_resolve.hlsli"

StructuredBuffer<AtlasEntry> atlas_entries : register(t0, PASS_SPACE);
#if defined MS_RESOLVE
Texture2DMS<float4> source_textures[] : register(t0, BINDLESS_TEXTURE2D_SPACE);
#else
Texture2D<float4> source_textures[] : register(t0, BINDLESS_TEXTURE2D_SPACE);
SamplerState linear_sampler : register(s0, PASS_SPACE);
#endif

float4 PSMain(AtlasResolveVertex input) : SV_Target0
{
    AtlasEntry entry = atlas_entries[input.instance_id];

    // Clamp the border to the outermost destination pixel centers so it repeats the frame edges.
    float2 size = float2(entry.size);
    float2 uv = clamp(input.position.xy - float2(entry.offset), 0.5, size - 0.5) / size;
    uint source_index = NonUniformResourceIndex(entry.texture_index);
    uint mask = entry.resolve_channels_mask;

#if defined MS_RESOLVE
    Texture2DMS<float4> source = source_textures[source_index];
    uint width, height, sample_count;
    source.GetDimensions(width, height, sample_count);
    return apply_color_channel_mask(bilinear_resolve(source, uv, width, height, sample_count), mask);
#else
    return apply_color_channel_mask(source_textures[source_index].SampleLevel(linear_sampler, uv, 0.0), mask);
#endif
}
