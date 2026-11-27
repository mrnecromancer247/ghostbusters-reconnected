// gbmp: ambient occlusion applied to the scene: the AO texture filtered over 4x4 of its texels
// (the size of ao_ps's jitter pattern), each weighted by how close its view z is to this pixel's, so
// the filter stays on one surface; then upscaled to the host pixel. The pipeline multiplies the
// scene's colour by the result (mode 3, GBMP_NR_AO_DEBUG=3: the result alone, written over it).
#include "ao_common.hlsli"

float4 main(in float4 position : SV_Position) : SV_Target
{
    AoParams p = LoadParams();
    int2 texel = int2(position.xy);
    float depth = LoadDepth(p, texel);
    float ao = 1.0;
    if (!IsSky(depth))
    {
        float z = ViewZ(p, depth);
        // This pixel in AO texels; the 4x4 texels around it (2 each side).
        float2 aoPos = (float2(texel) + 0.5) / p.Sampling.x - 0.5;
        int2 base = int2(floor(aoPos)) - 1;
        int2 aoMax = int2(p.Ao.xy) - 1;
        float sum = 0, weights = 0;
        // Relative depth tolerance: a few percent of the distance.
        float invTolerance = 1.0 / (0.03 * z);
        [unroll] for (int y = 0; y < 4; y++)
        {
            [unroll] for (int x = 0; x < 4; x++)
            {
                int2 at = clamp(base + int2(x, y), int2(0, 0), aoMax);
                float2 aoSample = g_Texture2DDescriptorHeap[g_PushConstants.AoIndex].Load(int3(at, 0)).xy;
                float w = aoSample.y > 0 ? exp2(-abs(aoSample.y - z) * invTolerance) : 0.0;
                // A little spatial falloff towards the pixel's own texels.
                float2 d = float2(base + int2(x, y)) - aoPos;
                w *= 1.0 / (1.0 + 0.25 * dot(d, d));
                sum += aoSample.x * w;
                weights += w;
            }
        }
        if (weights > 1e-4)
        {
            ao = sum / weights;
        }
        // Strength 0-1: the AO to that power (0 none, 1 full).
        ao = pow(max(ao, 1e-3), p.Sampling.w);
    }
    return float4(ao.xxx, 1.0);
}
