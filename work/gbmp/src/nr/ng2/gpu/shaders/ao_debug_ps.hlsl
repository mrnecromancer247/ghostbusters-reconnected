// gbmp: ambient occlusion, stage 1 (GBMP_NR_AO_DEBUG): the scene's depth turned into view-space
// positions with the projection taken from the game's own draws, shown over the scene.
// Mode 1: distance (white near, dark far, sky blue). Mode 2: normals rebuilt from the depth.
struct PushConstants
{
    uint64_t Params;  // AoParams below, in an upload buffer
    uint DepthIndex;  // the scene's resolved depth (R32_FLOAT, host pixels)
    uint Pad;
};

[[vk::push_constant]] ConstantBuffer<PushConstants> g_PushConstants;

Texture2D<float> g_Texture2DDescriptorHeap[] : register(t0, space0);

struct AoParams
{
    float4 Projection;  // xs, ys, cx, cy: x_clip = xs * x + cx * w (w: distance along the view)
    float4 Depth;       // k, m, zScale, zOffset: z_clip = k * w + m, depth = zScale * ndc + zOffset
    float4 Viewport;    // guest pixels = scale * ndc + offset: xScale, xOffset, yScale, yOffset
    float4 Misc;        // guest pixels per host pixel, mode, depth width, depth height
};

AoParams LoadParams()
{
    AoParams p;
    p.Projection = vk::RawBufferLoad<float4>(g_PushConstants.Params + 0, 16);
    p.Depth = vk::RawBufferLoad<float4>(g_PushConstants.Params + 16, 16);
    p.Viewport = vk::RawBufferLoad<float4>(g_PushConstants.Params + 32, 16);
    p.Misc = vk::RawBufferLoad<float4>(g_PushConstants.Params + 48, 16);
    return p;
}

float LoadDepth(AoParams p, int2 texel)
{
    texel = clamp(texel, int2(0, 0), int2(p.Misc.zw) - 1);
    return g_Texture2DDescriptorHeap[g_PushConstants.DepthIndex].Load(int3(texel, 0));
}

// Sky (cleared, reversed Z) has depth 0.
bool IsSky(float depth)
{
    return depth <= 1e-7;
}

float3 ViewPosition(AoParams p, int2 texel, float depth)
{
    float ndcZ = (depth - p.Depth.w) / p.Depth.z;
    float w = p.Depth.y / (ndcZ - p.Depth.x);
    float2 guest = (float2(texel) + 0.5) * p.Misc.x;
    float2 ndc = (guest - p.Viewport.yw) / p.Viewport.xz;
    return float3((ndc.x - p.Projection.z) * w / p.Projection.x,
                  (ndc.y - p.Projection.w) * w / p.Projection.y, w);
}

float3 ViewPositionAt(AoParams p, int2 texel)
{
    return ViewPosition(p, texel, LoadDepth(p, texel));
}

// From the neighbours on the nearer side each way (no smearing across silhouettes), facing the camera.
float3 ViewNormal(AoParams p, int2 texel, float3 center)
{
    float3 left = ViewPositionAt(p, texel - int2(1, 0));
    float3 right = ViewPositionAt(p, texel + int2(1, 0));
    float3 up = ViewPositionAt(p, texel - int2(0, 1));
    float3 down = ViewPositionAt(p, texel + int2(0, 1));
    float3 dx = abs(right.z - center.z) < abs(center.z - left.z) ? right - center : center - left;
    float3 dy = abs(down.z - center.z) < abs(center.z - up.z) ? down - center : center - up;
    float3 n = normalize(cross(dx, dy));
    return dot(n, center) > 0 ? -n : n;
}

float4 main(in float4 position : SV_Position) : SV_Target
{
    AoParams p = LoadParams();
    int2 texel = int2(position.xy);
    float depth = LoadDepth(p, texel);
    if (IsSky(depth))
    {
        return float4(0.2, 0.3, 0.6, 1.0);
    }
    float3 center = ViewPosition(p, texel, depth);
    if (p.Misc.y < 1.5)
    {
        // Distance: 1 m (or unit) white, ~16 half grey, far dark; bands each power of two.
        float g = 1.0 / (1.0 + center.z / 16.0);
        float band = frac(log2(max(center.z, 1e-3)));
        return float4(g.xxx * (0.85 + 0.15 * band), 1.0);
    }
    float3 n = ViewNormal(p, texel, center);
    return float4(n * 0.5 + 0.5, 1.0);
}
