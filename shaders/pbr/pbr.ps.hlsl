#include "common/environment.hlsli"
#include "common/material.hlsli"

Texture2D material_textures[] : register(t0, BINDLESS_TEXTURE2D_SPACE);

struct VSOutput {
    float4 position : SV_POSITION;
    float3 world_pos : TEXCOORD0;
    float3 normal : TEXCOORD1;
    float2 uv : TEXCOORD2;
    float4 tangent : TEXCOORD3;
};

GBufferOutput PSMain(VSOutput input, bool is_front_face : SV_IsFrontFace) {
    float4 base_color = material_data.base_color_factor;
    if (material_data.usage_flags & MATERIAL_DATA_TEXTURE_USAGE_ALBEDO) {
        base_color *= material_textures[material_data.albedo_tex_index].Sample(linear_sampler, input.uv);
    }

#if defined(MASK)
    clip(base_color.a - material_data.alpha_cutoff);
#endif

    float metallic = material_data.metallic_factor;
    float roughness = material_data.roughness_factor;
    if (material_data.usage_flags & MATERIAL_DATA_TEXTURE_USAGE_METALLIC_ROUGHNESS) {
        float4 mr_sample = material_textures[material_data.mr_tex_index].Sample(linear_sampler, input.uv);
        roughness *= mr_sample.g;
        metallic *= mr_sample.b;
    }

    float3 N = normalize(input.normal);
    if (material_data.usage_flags & MATERIAL_DATA_TEXTURE_USAGE_NORMAL) {
        float3 T = input.tangent.xyz - dot(input.tangent.xyz, N) * N;
        float T_len_sq = dot(T, T);
        if (T_len_sq > 1e-12f) {
            T *= rsqrt(T_len_sq);
            float3 B = cross(N, T) * input.tangent.w;
            float3 tangent_normal = material_textures[material_data.normal_tex_index].Sample(linear_sampler, input.uv).xyz * 2.0f - 1.0f;
            float tn_len_sq = dot(tangent_normal, tangent_normal);
            if (tn_len_sq > 1e-12f) {
                tangent_normal *= rsqrt(tn_len_sq);
                N = normalize(tangent_normal.x * T + tangent_normal.y * B + tangent_normal.z * N);
            }
        }
    }

    if (!is_front_face) {
        N = -N;
    }

    float3 emissive = material_data.emissive_factor;
    if (material_data.usage_flags & MATERIAL_DATA_TEXTURE_USAGE_EMISSIVE) {
        emissive *= material_textures[material_data.emissive_tex_index].Sample(linear_sampler, input.uv).rgb;
    }

    GBufferOutput g_out;
    g_out.albedo = float4(saturate(base_color.rgb), saturate(metallic));
    g_out.normal = float4(encodeNormalOctahedral(N), saturate(roughness), 0.0f);
    g_out.emissive = max(emissive, 0.0f);
    g_out.motion_vector = float2(0.0f, 0.0f);
    return g_out;
}
