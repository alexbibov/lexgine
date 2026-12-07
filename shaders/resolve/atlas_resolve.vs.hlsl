#include "common/common.hlsli"
#include "atlas_resolve.hlsli"

StructuredBuffer<AtlasEntry> atlas_entries : register(t0, PASS_SPACE);
ConstantBuffer<AtlasInfo> atlas_info : register(b0, PASS_SPACE);

AtlasResolveVertex VSMain(uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID)
{
    static const float2 corners[6] = {
        float2(0, 0), float2(1, 0), float2(0, 1),
        float2(0, 1), float2(1, 0), float2(1, 1)
    };

    AtlasEntry entry = atlas_entries[instance_id];
    // Draw the content and its one-pixel border as a single quad.
    float2 pixel = float2(entry.offset) - 1.0 + corners[vertex_id] * (float2(entry.size) + 2.0);
    float2 clip = pixel / float2(atlas_info.atlas_size) * float2(2.0, -2.0) + float2(-1.0, 1.0);

    AtlasResolveVertex output;
    output.position = float4(clip, 0.0, 1.0);
    output.frame = uint4(entry.offset, entry.size);
    output.texture_index = entry.texture_index;
    return output;
}
