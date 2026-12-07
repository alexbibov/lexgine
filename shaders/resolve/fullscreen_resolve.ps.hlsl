#include "common/common.hlsli"
#include "resolve_common.hlsli"

#if defined MS_RESOLVE
Texture2DMS<float4> gbuffer_source : register(t0, PASS_SPACE);
#else
Texture2D<float4> gbuffer_source : register(t0, PASS_SPACE);
SamplerState linear_sampler : register(s0, PASS_SPACE);
#endif

struct VSInput {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD;
};

float4 PSMain(VSInput input) : SV_Target0 
{
#if defined MS_RESOLVE
    uint width, height, sample_count;
    gbuffer_source.GetDimensions(width, height, sample_count);
    return bilinear_resolve(gbuffer_source, input.uv, width, height, sample_count);
#else
    return float4(gbuffer_source.Sample(linear_sampler, input.uv).rgb, 1.f);
#endif
}