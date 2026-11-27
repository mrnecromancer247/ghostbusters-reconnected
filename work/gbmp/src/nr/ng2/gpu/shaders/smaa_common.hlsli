// gbmp: SMAA 1x on the game's final picture, before its HUD (video.cpp, RunPostEffects). The passes
// call the reference implementation, deps/smaa/SMAA.hlsl (Jimenez et al. 2013, MIT licence, unchanged),
// through its custom-language hooks: bindless textures and the linear clamp sampler from the push
// constants. "Point" fetches use the same sampler: every SMAA point fetch is at a pixel centre, where
// linear filtering returns the texel itself. The vertex shader parts (texture coordinates and search
// offsets) run per pixel here: they are linear in the position, so the result is the same.
struct PushConstants
{
    uint Tex0;     // colour (edges, blend) or edges (weights)
    uint Tex1;     // area texture (weights) or blend weights (blend)
    uint Tex2;     // search texture (weights)
    uint SamplerIndex;
    float Param;   // edges: the threshold
    uint Pad;
};

[[vk::push_constant]] ConstantBuffer<PushConstants> g_PushConstants;

Texture2D<float4> g_Texture2DDescriptorHeap[] : register(t0, space0);
SamplerState g_SamplerDescriptorHeap[] : register(s0, space3);

static float4 g_Metrics;  // 1 / width, 1 / height, width, height

#ifndef SMAA_POINT_FETCH
#define SMAA_POINT_FETCH(x) (x)
#endif
#define SMAA_CUSTOM_SL 1
#define SMAA_RT_METRICS g_Metrics
#define SMAA_LINEAR_SAMPLER g_SamplerDescriptorHeap[g_PushConstants.SamplerIndex]
#define SMAATexture2D(tex) Texture2D<float4> tex
#define SMAATexturePass2D(tex) tex
#define SMAASampleLevelZero(tex, coord) tex.SampleLevel(SMAA_LINEAR_SAMPLER, coord, 0)
#define SMAASampleLevelZeroPoint(tex, coord) SMAA_POINT_FETCH(tex.SampleLevel(SMAA_LINEAR_SAMPLER, coord, 0))
#define SMAASampleLevelZeroOffset(tex, coord, offset) tex.SampleLevel(SMAA_LINEAR_SAMPLER, coord, 0, offset)
#define SMAASample(tex, coord) tex.SampleLevel(SMAA_LINEAR_SAMPLER, coord, 0)
#define SMAASamplePoint(tex, coord) SMAA_POINT_FETCH(tex.SampleLevel(SMAA_LINEAR_SAMPLER, coord, 0))
#define SMAASampleOffset(tex, coord, offset) tex.SampleLevel(SMAA_LINEAR_SAMPLER, coord, 0, offset)
#define SMAA_FLATTEN [flatten]
#define SMAA_BRANCH [branch]

#include "SMAA.hlsl"

// The pixel's texture coordinate; sets the metrics from the texture's size.
float2 SmaaSetup(Texture2D<float4> tex, float4 position)
{
    uint width, height;
    tex.GetDimensions(width, height);
    g_Metrics = float4(1.0 / float(width), 1.0 / float(height), float(width), float(height));
    return position.xy * g_Metrics.xy;
}
