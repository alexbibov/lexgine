#include "common/common.hlsli"
#include "resolve_common.hlsli"
#include "atlas_resolve.hlsli"

#if defined MS_RESOLVE
Texture2DMS<float4> source_textures[] : register(t0, BINDLESS_TEXTURE2D_SPACE);
#else
Texture2D<float4> source_textures[] : register(t0, BINDLESS_TEXTURE2D_SPACE);
SamplerState linear_sampler : register(s0, PASS_SPACE);
#endif

float4 PSMain(AtlasResolveVertex input) : SV_Target0
{
    // Clamp the border to the outermost destination pixel centers so it repeats the frame edges.
    float2 size = float2(input.frame.zw);
    float2 uv = clamp(input.position.xy - float2(input.frame.xy), 0.5, size - 0.5) / size;
    uint source_index = NonUniformResourceIndex(input.texture_index);

#if defined MS_RESOLVE
    Texture2DMS<float4> source = source_textures[source_index];
    uint width, height, sample_count;
    source.GetDimensions(width, height, sample_count);
    return bilinear_resolve(source, uv, width, height, sample_count);
#else
    return source_textures[source_index].SampleLevel(linear_sampler, uv, 0.0);
#endif

}
