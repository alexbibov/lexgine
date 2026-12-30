#ifndef ENVIRONMENT_H
#define ENVIRONMENT_H

#include "common/common.hlsli"
#include "common/gbuffer.hlsli"

struct EnvironmentData {
    float4x4 view;
    float4x4 projection;
    float4x4 view_projection;
    float4x4 inv_projection;
    float4x4 inv_view_projection;
    float3 camera_position;
    float padding; // Align to 16-byte boundary
};

#define MATERIAL_DATA_TEXTURE_USAGE_ALBEDO             0x1
#define MATERIAL_DATA_TEXTURE_USAGE_NORMAL             0x2
#define MATERIAL_DATA_TEXTURE_USAGE_METALLIC_ROUGHNESS 0x4
#define MATERIAL_DATA_TEXTURE_USAGE_EMISSIVE           0x8

ConstantBuffer<EnvironmentData> environment_data : register(SCENE_DATA_REGISTER, SHADER_FUNCTION_SPACE);
SamplerState linear_sampler : register(s0, PASS_SPACE); // Shared sampler

#endif
