#ifndef RESOLVE_COMMON_HLSLI
#define RESOLVE_COMMON_HLSLI

float4 resolve_texel(Texture2DMS<float4> source, int2 texel, uint sample_count)
{
    float4 color = 0.0;
    for (uint sample_index = 0; sample_index < sample_count; ++sample_index)
    {
        color += source.Load(texel, sample_index);
    }
    return color / float(sample_count);
}

float4 bilinear_resolve(Texture2DMS<float4> source, float2 uv, uint width, uint height, uint sample_count)
{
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
}

#endif