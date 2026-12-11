// gbmp: an object's own motion for FSR (video.cpp, FsrDrawObjects): the scene's draw of something that
// moved since the last frame (a player, a ghost, debris) drawn again with its own vertex shader and
// constants into the motion target. Where it is what the scene shows (its depth the scene's resolved
// depth), the pixel's point goes back through this draw's c0..c3 and forward through last frame's (one
// matrix, Reprojection = previous x inverse(current), on NDC). Previous position minus current, in host
// pixels, as fsr_motion_ps. Parameters in the pixel shader constants' place (push constant 1).
// Second target (when bound): the characters' mask, size.w where the object shows (the pipeline writes
// it for skinned draws only; the motion target is left alone for those that didn't move).
struct PushConstants
{
    uint64_t VertexShaderConstants;
    uint64_t PixelShaderConstants;
    uint64_t SharedConstants;
};

[[vk::push_constant]] ConstantBuffer<PushConstants> g_PushConstants;

Texture2D<float4> g_Texture2DDescriptorHeap[] : register(t0, space0);

struct Output
{
    float2 motion : SV_Target0;
    float mask : SV_Target1;
};

Output main(in float4 position : SV_Position)
{
    Output o;
    uint64_t a = g_PushConstants.PixelShaderConstants;
    float4 r0 = vk::RawBufferLoad<float4>(a + 0, 16);
    float4 r1 = vk::RawBufferLoad<float4>(a + 16, 16);
    float4 r2 = vk::RawBufferLoad<float4>(a + 32, 16);
    float4 r3 = vk::RawBufferLoad<float4>(a + 48, 16);
    float4 viewport = vk::RawBufferLoad<float4>(a + 64, 16);  // guest pixels = scale * ndc + offset: xs, xo, ys, yo
    float4 depthMap = vk::RawBufferLoad<float4>(a + 80, 16);  // zScale, zOffset, guest pixels per host pixel, depth index
    float4 size = vk::RawBufferLoad<float4>(a + 96, 16);      // depth width, height, view (GBMP_FSR_MV_VIEW), mask
    o.mask = size.w;

    int2 texel = clamp(int2(position.xy), int2(0, 0), int2(size.xy) - 1);
    float scene = g_Texture2DDescriptorHeap[asuint(depthMap.w)].Load(int3(texel, 0)).x;
    // (not this object there: something in front of it, or behind a cut-out of it)
    if (abs(scene - position.z) > max(2e-6, abs(scene) * 2e-3))
    {
        discard;
    }
    float2 guest = position.xy * depthMap.z;
    float4 ndc = float4((guest - viewport.yw) / viewport.xz, (position.z - depthMap.y) / depthMap.x, 1.0);
    float4 previous = float4(dot(r0, ndc), dot(r1, ndc), dot(r2, ndc), dot(r3, ndc));
    if (abs(previous.w) < 1e-6)
    {
        o.motion = float2(0.0, 0.0);
        return o;
    }
    float2 previousGuest = previous.xy / previous.w * viewport.xz + viewport.yw;
    float2 motion = previousGuest / depthMap.z - position.xy;
    o.motion = size.z != 0.0 ? abs(motion) * 0.1 + 0.02 : motion;
    return o;
}
