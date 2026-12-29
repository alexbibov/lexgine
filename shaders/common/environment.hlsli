#ifndef ENVIRONMENT_H
#define ENVIRONMENT_H

#include "common/common.hlsli"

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

// G-buffer structure (output per-fragment)
struct GBufferOutput {
    float4 albedo : SV_Target0;  // Albedo (RGB + metallness A)
    float4 normal : SV_Target1;  // Normals (RG), and roughness (B), and A reserved for future use
    float3 emissive : SV_Target2;  // Emission/bloom
    float2 motion_vector : SV_Target3; // Motion vector (RG)
};

#endif
