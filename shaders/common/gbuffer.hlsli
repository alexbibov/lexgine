#ifndef GBUFFER_HLSLI
#define GBUFFER_HLSLI

// G-buffer output per-fragment. See docs/gbuffer-contract.md for the full layout specification.
struct GBufferOutput {
    float4 albedo : SV_Target0;        // RGB: linear base color [0, 1], A: metallic [0, 1] (R8G8B8A8_UNORM)
    float4 normal : SV_Target1;        // RG: octahedral world-space unit normal [0, 1], B: perceptual roughness [0, 1], A: reserved (R10G10B10A2_UNORM)
    float3 emissive : SV_Target2;      // RGB: linear HDR emissive radiance >= 0 (R11G11B10_FLOAT)
    float2 motion_vector : SV_Target3; // RG: screen-space motion vector (R16G16_FLOAT)
};

float2 signNotZero(float2 v) {
    return float2(v.x >= 0.0f ? 1.0f : -1.0f, v.y >= 0.0f ? 1.0f : -1.0f);
}

// Cigolle et al., "A Survey of Efficient Representations for Independent Unit Vectors", JCGT 2014
float2 encodeNormalOctahedral(float3 n) {
    n /= (abs(n.x) + abs(n.y) + abs(n.z));
    if (n.z < 0.0f) {
        n.xy = (1.0f - abs(n.yx)) * signNotZero(n.xy);
    }
    return n.xy * 0.5f + 0.5f;
}

// Cigolle et al., "A Survey of Efficient Representations for Independent Unit Vectors", JCGT 2014
float3 decodeNormalOctahedral(float2 enc) {
    float2 f = enc * 2.0f - 1.0f;
    float3 n = float3(f.x, f.y, 1.0f - abs(f.x) - abs(f.y));
    float t = saturate(-n.z);
    n.xy += float2(n.x >= 0.0f ? -t : t, n.y >= 0.0f ? -t : t);
    return normalize(n);
}

#endif
