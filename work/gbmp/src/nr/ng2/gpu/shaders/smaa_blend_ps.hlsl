// gbmp: SMAA pass 3, neighbourhood blending (smaa_common.hlsli): the picture mixed with its neighbours
// by the blending weights. Nothing clamps it (HDR).
#include "smaa_common.hlsli"

float4 main(in float4 position : SV_Position) : SV_Target
{
    Texture2D<float4> color = g_Texture2DDescriptorHeap[g_PushConstants.Tex0];
    Texture2D<float4> weights = g_Texture2DDescriptorHeap[g_PushConstants.Tex1];
    float2 texcoord = SmaaSetup(color, position);
    float4 offset;
    SMAANeighborhoodBlendingVS(texcoord, offset);
    return SMAANeighborhoodBlendingPS(texcoord, offset, color, weights);
}
