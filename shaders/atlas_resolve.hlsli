#ifndef ATLAS_RESOLVE_H
#define ATLAS_RESOLVE_H

#include "common/common.hlsli"

struct AtlasEntry
{
    uint2 offset;
    uint2 size;
    uint texture_index;
    uint3 padding;
};

struct AtlasInfo
{
    uint2 atlas_size;
    uint2 padding;
};

struct AtlasResolveVertex
{
    float4 position : SV_Position;
    nointerpolation uint4 frame : TEXCOORD0; // offset.xy, size.zw
    nointerpolation uint texture_index : TEXCOORD1;
};

#endif
