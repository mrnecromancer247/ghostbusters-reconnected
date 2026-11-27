// gbmp: SMAA pass 2, blending weights (smaa_common.hlsli), for the preset the including file defines.
#include "smaa_common.hlsli"

float4 main(in float4 position : SV_Position) : SV_Target
{
    Texture2D<float4> edges = g_Texture2DDescriptorHeap[g_PushConstants.Tex0];
    Texture2D<float4> area = g_Texture2DDescriptorHeap[g_PushConstants.Tex1];
    Texture2D<float4> search = g_Texture2DDescriptorHeap[g_PushConstants.Tex2];
    float2 texcoord = SmaaSetup(edges, position);
    float2 pixcoord;
    float4 offset[3];
    SMAABlendingWeightCalculationVS(texcoord, pixcoord, offset);
    return SMAABlendingWeightCalculationPS(texcoord, pixcoord, offset, edges, area, search, float4(0.0, 0.0, 0.0, 0.0));
}
