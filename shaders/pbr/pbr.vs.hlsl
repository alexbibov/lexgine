#include "common/environment.hlsli"
#include "common/object.hlsli"
#include "common/material.hlsli"

struct VSInput {
    float3 position : POSITION;
    float3 normal : NORMAL;
    float2 texcoord : TEXCOORD0;
    float4 tangent : TANGENT;
    uint instance_id : SV_InstanceID;
};

struct VSOutput {
    float4 position : SV_POSITION;
    float3 world_pos : TEXCOORD0;
    float3 normal : TEXCOORD1;
    float2 uv : TEXCOORD2;
    float4 tangent : TEXCOORD3;
};

VSOutput VSMain(VSInput input) {
    VSOutput output;

    float4x4 model = object_data[input.instance_id].model;
    float4 local_pos = float4(input.position, 1.0f);
    float4 world_pos = mul(model, local_pos);
    output.position = mul(environment_data.view_projection, world_pos);
    output.world_pos = world_pos.xyz;

    float3x3 model_3x3 = (float3x3)model;
    float3 c0 = float3(model_3x3[0][0], model_3x3[1][0], model_3x3[2][0]);
    float3 c1 = float3(model_3x3[0][1], model_3x3[1][1], model_3x3[2][1]);
    float3 c2 = float3(model_3x3[0][2], model_3x3[1][2], model_3x3[2][2]);

    float3 adj_c0 = cross(c1, c2);
    float3 adj_c1 = cross(c2, c0);
    float3 adj_c2 = cross(c0, c1);
    float det = dot(c0, adj_c0);
    float det_sign = det < 0.0f ? -1.0f : 1.0f;

    float3 N = normalize(det_sign * (input.normal.x * adj_c0 + input.normal.y * adj_c1 + input.normal.z * adj_c2));

    float3 T_world = mul(model_3x3, input.tangent.xyz);
    T_world = T_world - dot(T_world, N) * N;
    float T_len_sq = dot(T_world, T_world);
    float3 T = T_len_sq > 1e-12f ? T_world * rsqrt(T_len_sq) : float3(0.0f, 0.0f, 0.0f);

    output.normal = N;
    output.tangent = float4(T, input.tangent.w * det_sign);
    output.uv = input.texcoord;

    return output;
}
