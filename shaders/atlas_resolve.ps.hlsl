#include "atlas_resolve.hlsli"

#if defined MS_RESOLVE
Texture2DMS<float4> source_textures[] : register(t0, BINDLESS_TEXTURE2D_SPACE);

float4 resolve_texel(Texture2DMS<float4> source, int2 texel, uint sample_count)
{
    float4 color = 0.0;
    for (uint sample_index = 0; sample_index < sample_count; ++sample_index)
    {
        color += source.Load(texel, sample_index);
    }
    return color / float(sample_count);
}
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

    // Reproduce clamp/bilinear sampling on the resolved texels.
    float2 texel = clamp(uv * float2(width, height) - 0.5, 0.0, float2(width, height) - 1.0);
    int2 lo = int2(texel);
    int2 hi = min(lo + 1, int2(width, height) - 1);
    float2 weight = frac(texel);
    float4 top = lerp(resolve_texel(source, lo, sample_count),
        resolve_texel(source, int2(hi.x, lo.y), sample_count), weight.x);
    float4 bottom = lerp(resolve_texel(source, int2(lo.x, hi.y), sample_count),
        resolve_texel(source, hi, sample_count), weight.x);
    return lerp(top, bottom, weight.y);
#else
    return source_textures[source_index].SampleLevel(linear_sampler, uv, 0.0);
#endif
}
