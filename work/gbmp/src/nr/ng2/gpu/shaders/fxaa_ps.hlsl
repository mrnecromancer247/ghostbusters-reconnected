// gbmp: FXAA on the game's final picture, before its HUD (video.cpp, RunPostEffects): the cheap
// anti-aliasing for old / integrated GPUs, where MSAA costs too much.
// Fast approximate anti-aliasing after Timothy Lottes' FXAA 3.11 (the PC quality path: local contrast
// test, edge orientation, a search along the edge for its ends, the pixel moved across the edge by how
// far it is from the nearer end, plus the sub-pixel blend), written here from its description.
// Quality (Param): 1 low, 2 medium, 3 high: the contrast thresholds and the edge search's steps.
// The picture is HDR (R16G16B16A16_FLOAT, the game's 7e3): nothing here clamps it.
struct PushConstants
{
    uint TextureIndex;
    uint SamplerIndex;
    float InvWidth;
    float InvHeight;
    float Param;
    uint Pad;
};

[[vk::push_constant]] ConstantBuffer<PushConstants> g_PushConstants;

Texture2D<float4> g_Texture2DDescriptorHeap[] : register(t0, space0);
SamplerState g_SamplerDescriptorHeap[] : register(s0, space3);

static Texture2D<float4> g_Source;
static SamplerState g_Sampler;
static int2 g_Last;

float Luma(float3 c)
{
    return dot(c, float3(0.299, 0.587, 0.114));
}

float3 Fetch(float2 uv)
{
    return g_Source.SampleLevel(g_Sampler, uv, 0).rgb;
}

float LumaAt(float2 uv)
{
    return Luma(Fetch(uv));
}

float4 LoadAt(int2 texel)
{
    return g_Source.Load(int3(clamp(texel, int2(0, 0), g_Last), 0));
}

// Search step multipliers by quality (the later steps reach further).
static const float kStepsLow[5] = {1.0, 1.5, 2.0, 4.0, 12.0};
static const float kStepsMedium[8] = {1.0, 1.0, 1.0, 1.5, 2.0, 2.0, 4.0, 8.0};
static const float kStepsHigh[12] = {1.0, 1.0, 1.0, 1.0, 1.0, 1.5, 2.0, 2.0, 2.0, 2.0, 4.0, 8.0};

float StepScale(uint quality, uint i)
{
    if (quality <= 1) return kStepsLow[min(i, 4u)];
    if (quality == 2) return kStepsMedium[min(i, 7u)];
    return kStepsHigh[min(i, 11u)];
}

float4 main(in float4 position : SV_Position) : SV_Target
{
    g_Source = g_Texture2DDescriptorHeap[g_PushConstants.TextureIndex];
    g_Sampler = g_SamplerDescriptorHeap[g_PushConstants.SamplerIndex];
    const float2 rcp = float2(g_PushConstants.InvWidth, g_PushConstants.InvHeight);
    const uint quality = uint(g_PushConstants.Param + 0.5);
    const uint steps = quality <= 1 ? 5 : quality == 2 ? 8 : 12;
    const float edgeThreshold = quality <= 1 ? 0.25 : quality == 2 ? 0.166 : 0.125;
    const float edgeThresholdMin = quality <= 1 ? 0.0833 : quality == 2 ? 0.0625 : 0.0312;
    // Sub-pixel blend: 0.25 (FXAA 3.11 defaults to 0.75, which blurred the textures).
    const float subpixelQuality = 0.25;

    uint width, height;
    g_Source.GetDimensions(width, height);
    g_Last = int2(width, height) - 1;
    int2 texel = int2(position.xy);
    float4 center = LoadAt(texel);
    float2 uv = (float2(texel) + 0.5) * rcp;

    float lumaM = Luma(center.rgb);
    float lumaN = Luma(LoadAt(texel + int2(0, -1)).rgb);
    float lumaS = Luma(LoadAt(texel + int2(0, 1)).rgb);
    float lumaW = Luma(LoadAt(texel + int2(-1, 0)).rgb);
    float lumaE = Luma(LoadAt(texel + int2(1, 0)).rgb);
    float lumaMin = min(lumaM, min(min(lumaN, lumaS), min(lumaW, lumaE)));
    float lumaMax = max(lumaM, max(max(lumaN, lumaS), max(lumaW, lumaE)));
    float range = lumaMax - lumaMin;
    if (range < max(edgeThresholdMin, lumaMax * edgeThreshold))
    {
        return center;
    }

    float lumaNW = Luma(LoadAt(texel + int2(-1, -1)).rgb);
    float lumaNE = Luma(LoadAt(texel + int2(1, -1)).rgb);
    float lumaSW = Luma(LoadAt(texel + int2(-1, 1)).rgb);
    float lumaSE = Luma(LoadAt(texel + int2(1, 1)).rgb);

    float lumaNS = lumaN + lumaS;
    float lumaWE = lumaW + lumaE;
    float lumaWCorners = lumaNW + lumaSW;
    float lumaECorners = lumaNE + lumaSE;
    float lumaNCorners = lumaNW + lumaNE;
    float lumaSCorners = lumaSW + lumaSE;
    float edgeHorizontal = abs(-2.0 * lumaW + lumaWCorners) + abs(-2.0 * lumaM + lumaNS) * 2.0 +
                           abs(-2.0 * lumaE + lumaECorners);
    float edgeVertical = abs(-2.0 * lumaN + lumaNCorners) + abs(-2.0 * lumaM + lumaWE) * 2.0 +
                         abs(-2.0 * lumaS + lumaSCorners);
    bool horizontal = edgeHorizontal >= edgeVertical;

    // Side 1 is the negative direction across the edge (up or left), side 2 the positive.
    float luma1 = horizontal ? lumaN : lumaW;
    float luma2 = horizontal ? lumaS : lumaE;
    float gradient1 = luma1 - lumaM;
    float gradient2 = luma2 - lumaM;
    bool steepest1 = abs(gradient1) >= abs(gradient2);
    float gradientScaled = 0.25 * max(abs(gradient1), abs(gradient2));
    float stepLength = horizontal ? rcp.y : rcp.x;
    float lumaLocalAverage;
    if (steepest1)
    {
        stepLength = -stepLength;
        lumaLocalAverage = 0.5 * (luma1 + lumaM);
    }
    else
    {
        lumaLocalAverage = 0.5 * (luma2 + lumaM);
    }

    // On the edge, between this pixel and the steeper neighbour; then along it both ways.
    float2 edgeUv = uv;
    if (horizontal) edgeUv.y += stepLength * 0.5;
    else edgeUv.x += stepLength * 0.5;
    float2 offset = horizontal ? float2(rcp.x, 0.0) : float2(0.0, rcp.y);
    float2 uv1 = edgeUv - offset * StepScale(quality, 0);
    float2 uv2 = edgeUv + offset * StepScale(quality, 0);
    float lumaEnd1 = LumaAt(uv1) - lumaLocalAverage;
    float lumaEnd2 = LumaAt(uv2) - lumaLocalAverage;
    bool reached1 = abs(lumaEnd1) >= gradientScaled;
    bool reached2 = abs(lumaEnd2) >= gradientScaled;
    for (uint i = 1; i < steps && !(reached1 && reached2); i++)
    {
        if (!reached1)
        {
            uv1 -= offset * StepScale(quality, i);
            lumaEnd1 = LumaAt(uv1) - lumaLocalAverage;
            reached1 = abs(lumaEnd1) >= gradientScaled;
        }
        if (!reached2)
        {
            uv2 += offset * StepScale(quality, i);
            lumaEnd2 = LumaAt(uv2) - lumaLocalAverage;
            reached2 = abs(lumaEnd2) >= gradientScaled;
        }
    }

    float distance1 = horizontal ? (uv.x - uv1.x) : (uv.y - uv1.y);
    float distance2 = horizontal ? (uv2.x - uv.x) : (uv2.y - uv.y);
    bool direction1 = distance1 < distance2;
    float distanceFinal = min(distance1, distance2);
    float edgeLength = distance1 + distance2;
    float pixelOffset = -distanceFinal / max(edgeLength, 1e-6) + 0.5;
    bool centerSmaller = lumaM < lumaLocalAverage;
    bool correctVariation = ((direction1 ? lumaEnd1 : lumaEnd2) < 0.0) != centerSmaller;
    float finalOffset = correctVariation ? pixelOffset : 0.0;

    // Sub-pixel aliasing: by how far the pixel stands out from its 3x3 neighbourhood.
    float lumaAverage = (1.0 / 12.0) * (2.0 * (lumaNS + lumaWE) + lumaWCorners + lumaECorners);
    float subpixel1 = saturate(abs(lumaAverage - lumaM) / range);
    float subpixel2 = (-2.0 * subpixel1 + 3.0) * subpixel1 * subpixel1;
    float subpixelOffset = subpixel2 * subpixel2 * subpixelQuality;
    finalOffset = max(finalOffset, subpixelOffset);

    float2 finalUv = uv;
    if (horizontal) finalUv.y += finalOffset * stepLength;
    else finalUv.x += finalOffset * stepLength;
    return float4(Fetch(finalUv), center.a);
}
