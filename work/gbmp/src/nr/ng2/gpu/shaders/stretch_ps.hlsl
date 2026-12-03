// gbmp: a rect of a texture stretched over the viewport, bilinear (a resolve
// texture's pixels carried between render scales, StretchCopy).
struct PushConstants
{
    uint TextureIndex;
    uint SamplerIndex;
    float U;       // the source rect's corner,
    float V;
    float Width;   // and its size, in texture coordinates
    float Height;
};

[[vk::push_constant]] ConstantBuffer<PushConstants> g_PushConstants;

Texture2D<float4> g_Texture2DDescriptorHeap[] : register(t0, space0);
SamplerState g_SamplerDescriptorHeap[] : register(s0, space3);

float4 main(in float4 position : SV_Position, in float2 texCoord : TEXCOORD0) : SV_Target
{
    float2 uv = float2(g_PushConstants.U, g_PushConstants.V) +
                texCoord * float2(g_PushConstants.Width, g_PushConstants.Height);
    return g_Texture2DDescriptorHeap[g_PushConstants.TextureIndex].SampleLevel(
        g_SamplerDescriptorHeap[g_PushConstants.SamplerIndex], uv, 0.0);
}
