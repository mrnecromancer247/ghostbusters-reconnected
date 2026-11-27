// gbmp: ground-truth ambient occlusion (GTAO: Jimenez et al. 2016, "Practical Real-Time Strategies
// for Accurate Indirect Occlusion"; the horizon search and slice integral follow Intel's XeGTAO,
// MIT licence, rewritten here for this renderer). One AO texel per Sampling.x host pixels: the
// visibility of the hemisphere around the surface's normal (1 open, 0 closed) and the view z, for the
// depth-aware filter of ao_apply_ps. Slice directions and step offsets are jittered with a 4x4
// pattern that the apply pass's 4x4 filter averages out.
#include "ao_common.hlsli"

static const float kPi = 3.14159265;
static const float kHalfPi = 1.57079633;

// acos for [-1, 1], max error ~1e-4 rad (XeGTAO's FastACos).
float FastAcos(float x)
{
    float a = abs(x);
    float r = (-0.156583 * a + kHalfPi) * sqrt(max(1.0 - a, 0.0));
    return x >= 0 ? r : kPi - r;
}

// 4x4 Bayer ranks / 16, plus a half: evenly spread over a 4x4 block.
float Bayer4(uint2 c)
{
    static const uint kBayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    return (float(kBayer[(c.y & 3) * 4 + (c.x & 3)]) + 0.5) / 16.0;
}

float2 main(in float4 position : SV_Position) : SV_Target
{
    AoParams p = LoadParams();
    uint2 aoTexel = uint2(position.xy);
    // The host pixel this AO texel stands for (its top-left one: an actual depth, no blending).
    int2 texel = int2(float2(aoTexel) * p.Sampling.x);
    float depth = LoadDepth(p, texel);
    if (IsSky(depth))
    {
        return float2(1.0, 0.0);
    }
    float3 center = ViewPosition(p, texel, depth);
    float3 normal = ViewNormal(p, texel, center);
    float3 viewVec = normalize(-center);

    float radius = p.Radius.x;
    float radiusPixels = radius * PixelsPerUnit(p, center.z);
    if (radiusPixels < p.Ao.w)
    {
        return float2(1.0, center.z);  // too far: the radius is under a pixel or two
    }
    radiusPixels = min(radiusPixels, p.Ao.z);

    uint slices = uint(p.Sampling.y);
    uint steps = uint(p.Sampling.z);
    float sliceNoise = Bayer4(aoTexel);
    float stepNoise = Bayer4(aoTexel.yx + uint2(1, 2));
    // Self-occlusion guard: steps start at least a pixel and a bit out.
    float minStep = 1.3 / radiusPixels;

    float visibility = 0;
    for (uint slice = 0; slice < slices; slice++)
    {
        float phi = (float(slice) + sliceNoise) * kPi / float(slices);
        float cosPhi = cos(phi), sinPhi = sin(phi);
        // Screen y goes down, view y up.
        float2 omega = float2(cosPhi, -sinPhi) * radiusPixels;
        float3 directionVec = float3(cosPhi, sinPhi, 0);
        float3 orthoDirectionVec = directionVec - dot(directionVec, viewVec) * viewVec;
        float3 axisVec = normalize(cross(orthoDirectionVec, viewVec));
        float3 projectedNormal = normal - axisVec * dot(normal, axisVec);
        float signNorm = dot(orthoDirectionVec, projectedNormal) >= 0 ? 1.0 : -1.0;
        float projectedNormalLength = length(projectedNormal);
        float cosNorm = saturate(dot(projectedNormal, viewVec) / max(projectedNormalLength, 1e-6));
        float n = signNorm * FastAcos(cosNorm);
        float lowHorizonCos0 = cos(n + kHalfPi);
        float lowHorizonCos1 = cos(n - kHalfPi);
        float horizonCos0 = lowHorizonCos0;
        float horizonCos1 = lowHorizonCos1;

        for (uint i = 0; i < steps; i++)
        {
            float s = (float(i) + stepNoise) / float(steps);
            s = s * s;  // more samples close in
            s += minStep;
            float2 offset = omega * s;
            float2 pixel0 = float2(texel) + 0.5 + offset;
            float2 pixel1 = float2(texel) + 0.5 - offset;
            int2 t0 = int2(floor(pixel0));
            int2 t1 = int2(floor(pixel1));
            float d0 = LoadDepth(p, t0);
            float d1 = LoadDepth(p, t1);
            // (sky samples count as far away: no occlusion from them)
            float3 delta0 = (IsSky(d0) ? center + viewVec * -1e4 : ViewPosition(p, t0, d0)) - center;
            float3 delta1 = (IsSky(d1) ? center + viewVec * -1e4 : ViewPosition(p, t1, d1)) - center;
            float dist0 = length(delta0);
            float dist1 = length(delta1);
            float shc0 = dot(delta0 / max(dist0, 1e-6), viewVec);
            float shc1 = dot(delta1 / max(dist1, 1e-6), viewVec);
            float weight0 = saturate(dist0 * p.Radius.y + p.Radius.z);
            float weight1 = saturate(dist1 * p.Radius.y + p.Radius.z);
            horizonCos0 = max(horizonCos0, lerp(lowHorizonCos0, shc0, weight0));
            horizonCos1 = max(horizonCos1, lerp(lowHorizonCos1, shc1, weight1));
        }

        float h0 = -FastAcos(horizonCos1);
        float h1 = FastAcos(horizonCos0);
        h0 = n + clamp(h0 - n, -kHalfPi, kHalfPi);
        h1 = n + clamp(h1 - n, -kHalfPi, kHalfPi);
        float sinN = sin(n);
        float iarc0 = (cosNorm + 2.0 * h0 * sinN - cos(2.0 * h0 - n)) / 4.0;
        float iarc1 = (cosNorm + 2.0 * h1 * sinN - cos(2.0 * h1 - n)) / 4.0;
        visibility += projectedNormalLength * (iarc0 + iarc1);
    }
    visibility = saturate(visibility / float(slices));
    visibility = pow(visibility, p.Radius.w);
    return float2(max(visibility, 0.03), center.z);
}
