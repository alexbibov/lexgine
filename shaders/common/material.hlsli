#ifndef MATERIAL_H
#define MATERIAL_H

#include "common/common.hlsli"

struct MaterialData {
    float4 base_color_factor;

    float3 emissive_factor;
    float metallic_factor;

    float roughness_factor;
    float alpha_cutoff;
    uint alpha_mode;
    uint is_double_sided;

    uint albedo_tex_index;
    uint normal_tex_index;
    uint mr_tex_index;
    uint emissive_tex_index;
    uint occlusion_tex_index;

    uint usage_flags; // Bitmask for texture usage
};

ConstantBuffer<MaterialData> material_data : register(MATERIAL_DATA_REGISTER, SHADER_FUNCTION_SPACE);

#endif