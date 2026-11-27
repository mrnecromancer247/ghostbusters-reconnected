// gbmp: ambient occlusion debug views (GBMP_NR_AO_DEBUG), drawn over the scene in place of its colour.
// Mode 1: distance (white near, dark far, sky blue). Mode 2: normals rebuilt from the depth.
#include "ao_common.hlsli"

float4 main(in float4 position : SV_Position) : SV_Target
{
    AoParams p = LoadParams();
    int2 texel = int2(position.xy);
    float depth = LoadDepth(p, texel);
    if (IsSky(depth))
    {
        return float4(0.2, 0.3, 0.6, 1.0);
    }
    float3 center = ViewPosition(p, texel, depth);
    if (p.Misc.y < 1.5)
    {
        // Distance: 16 units half grey, far dark; a faint band each power of two.
        float g = 1.0 / (1.0 + center.z / 16.0);
        float band = frac(log2(max(center.z, 1e-3)));
        return float4(g.xxx * (0.85 + 0.15 * band), 1.0);
    }
    float3 n = ViewNormal(p, texel, center);
    return float4(n * 0.5 + 0.5, 1.0);
}
