// gbmp: motion vectors for FSR (video.cpp, RunFsr), from the camera alone: each pixel's point (the
// scene's resolved depth, reversed Z) taken back through this frame's view-projection and forward
// through the last frame's (one matrix, Reprojection = previous x inverse(current), on NDC). Previous
// position minus current, in host pixels. Things that move on their own are drawn over it (fsr_object_ps).
struct PushConstants
{
    uint64_t Params;  // MotionParams below, in an upload buffer
    uint DepthIndex;  // the scene's resolved depth (R32_FLOAT, host pixels)
    uint Unused;
    uint Pad0;
    uint Pad1;
};

[[vk::push_constant]] ConstantBuffer<PushConstants> g_PushConstants;

Texture2D<float4> g_Texture2DDescriptorHeap[] : register(t0, space0);

float2 main(in float4 position : SV_Position) : SV_Target
{
    uint64_t a = g_PushConstants.Params;
    float4 r0 = vk::RawBufferLoad<float4>(a + 0, 16);
    float4 r1 = vk::RawBufferLoad<float4>(a + 16, 16);
    float4 r2 = vk::RawBufferLoad<float4>(a + 32, 16);
    float4 r3 = vk::RawBufferLoad<float4>(a + 48, 16);
    float4 viewport = vk::RawBufferLoad<float4>(a + 64, 16);  // guest pixels = scale * ndc + offset: xs, xo, ys, yo
    float4 depthMap = vk::RawBufferLoad<float4>(a + 80, 16);  // zScale, zOffset, guest pixels per host pixel, -
    float4 size = vk::RawBufferLoad<float4>(a + 96, 16);      // depth width, height, view (GBMP_FSR_MV_VIEW)

    int2 texel = clamp(int2(position.xy), int2(0, 0), int2(size.xy) - 1);
    float depth = g_Texture2DDescriptorHeap[g_PushConstants.DepthIndex].Load(int3(texel, 0)).x;
    float2 guest = position.xy * depthMap.z;
    float4 ndc = float4((guest - viewport.yw) / viewport.xz, (depth - depthMap.y) / depthMap.x, 1.0);
    float4 previous = float4(dot(r0, ndc), dot(r1, ndc), dot(r2, ndc), dot(r3, ndc));
    if (abs(previous.w) < 1e-6)
    {
        return float2(0.0, 0.0);
    }
    float2 previousGuest = previous.xy / previous.w * viewport.xz + viewport.yw;
    // (GBMP_FSR_MV_VIEW: the camera's left out, so that only the objects' own motion shows)
    return size.z != 0.0 ? float2(0.0, 0.0) : previousGuest / depthMap.z - position.xy;
}
