// gbmp: the effects' mask for the upscaler (video.cpp, RunFsr): where the scene's translucent effects
// (dust in the light, smoke, sparks: drawn after the depth resolve) changed the picture, the scene's colour
// against its copy from before them, both tonemapped. Blended (max) into the characters' mask, which DLSS
// takes as its bias-current-colour mask and FSR as its transparency-and-composition mask: there the
// upscaler trusts this frame more than its history, so that small moving particles are not averaged away.
struct PushConstants
{
    uint64_t Params;    // threshold, gain, largest value, radius; width, height
    uint ColorIndex;    // the scene's colour with its effects
    uint OpaqueIndex;   // the same before them
    uint Pad0;
    uint Pad1;
};

[[vk::push_constant]] ConstantBuffer<PushConstants> g_PushConstants;

Texture2D<float4> g_Texture2DDescriptorHeap[] : register(t0, space0);

float3 Tonemap(float3 c)
{
    c = max(c, 0.0);
    return c / (1.0 + max(max(c.r, c.g), c.b));
}

float Change(int2 texel, int2 size)
{
    int3 t = int3(clamp(texel, int2(0, 0), size - 1), 0);
    float3 color = Tonemap(g_Texture2DDescriptorHeap[g_PushConstants.ColorIndex].Load(t).rgb);
    float3 opaque = Tonemap(g_Texture2DDescriptorHeap[g_PushConstants.OpaqueIndex].Load(t).rgb);
    float3 d = abs(color - opaque);
    return max(max(d.r, d.g), d.b);
}

// Only small specks (dust, sparks): the change here less the largest one a few pixels around in eight
// directions, and no line through it. A large translucent surface (window glass, a light shaft) and its edges against the frames
// in it give nothing (glass on the other side of a bar), so the upscaler still smooths those edges.
float main(in float4 position : SV_Position) : SV_Target
{
    float4 p = vk::RawBufferLoad<float4>(g_PushConstants.Params, 16);       // threshold, gain, max, radius
    float4 q = vk::RawBufferLoad<float4>(g_PushConstants.Params + 16, 16);  // width, height
    int2 size = int2(q.xy);
    int2 texel = int2(position.xy);
    float change = Change(texel, size);
    if (change <= p.x)
    {
        return 0.0;
    }
    // A line (a window's or the dome's frame, a light's edge) through here: the change as large on both sides
    // two pixels away along some axis.
    const int2 axes[4] = {int2(2, 0), int2(0, 2), int2(2, 2), int2(2, -2)};
    [unroll] for (int i = 0; i < 4; i++)
    {
        if (min(Change(texel + axes[i], size), Change(texel - axes[i], size)) > change * 0.5)
        {
            return 0.0;
        }
    }
    int r = int(p.w);
    float around = 0.0;
    around = max(around, Change(texel + int2(r, 0), size));
    around = max(around, Change(texel + int2(-r, 0), size));
    around = max(around, Change(texel + int2(0, r), size));
    around = max(around, Change(texel + int2(0, -r), size));
    around = max(around, Change(texel + int2(r, r), size));
    around = max(around, Change(texel + int2(-r, r), size));
    around = max(around, Change(texel + int2(r, -r), size));
    around = max(around, Change(texel + int2(-r, -r), size));
    return min(saturate((change - around - p.x) * p.y), p.z);
}
