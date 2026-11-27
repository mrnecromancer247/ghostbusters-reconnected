// gbmp: SMAA pass 1, luma edge detection (smaa_common.hlsli). The picture is HDR (R16G16B16A16_FLOAT,
// the game's 7e3): its luma is taken clamped to 0-1, the range SMAA's thresholds are made for. The
// threshold comes from the push constants (the quality's).
#define SMAA_POINT_FETCH(x) saturate(x)
#define SMAA_THRESHOLD g_PushConstants.Param
#include "smaa_common.hlsli"

float2 main(in float4 position : SV_Position) : SV_Target
{
    Texture2D<float4> color = g_Texture2DDescriptorHeap[g_PushConstants.Tex0];
    float2 texcoord = SmaaSetup(color, position);
    float4 offset[3];
    SMAAEdgeDetectionVS(texcoord, offset);
    return SMAALumaEdgeDetectionPS(texcoord, offset, color);
}
