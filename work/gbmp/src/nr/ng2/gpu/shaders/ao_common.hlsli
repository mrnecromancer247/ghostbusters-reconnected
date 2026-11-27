// gbmp: ambient occlusion, shared by ao_debug_ps, ao_ps and ao_apply_ps.
// The scene's depth (the game's own resolve, R32_FLOAT in host pixels, reversed Z) turned into
// view-space positions with the projection solved from the game's draws (video.cpp,
// CaptureAoProjection). View space: x right, y up, z = distance along the view (> 0).
struct PushConstants
{
    uint64_t Params;  // AoParams below, in an upload buffer
    uint DepthIndex;  // the scene's resolved depth (R32_FLOAT, host pixels)
    uint AoIndex;     // the AO texture (R16G16_FLOAT: visibility, view z), for the apply pass
    uint Pad0;
    uint Pad1;
};

[[vk::push_constant]] ConstantBuffer<PushConstants> g_PushConstants;

// (one heap for both: R32_FLOAT depth reads in .x, the R16G16_FLOAT AO in .xy)
Texture2D<float4> g_Texture2DDescriptorHeap[] : register(t0, space0);

struct AoParams
{
    float4 Projection;  // xs, ys, cx, cy: x_clip = xs * x + cx * w
    float4 Depth;       // k, m, zScale, zOffset: z_clip = k * w + m, depth = zScale * ndc + zOffset
    float4 Viewport;    // guest pixels = scale * ndc + offset: xScale, xOffset, yScale, yOffset
    float4 Misc;        // guest pixels per host pixel, mode, depth width, depth height
    float4 Radius;      // radius (view units), falloff mul, falloff add, final power
    float4 Sampling;    // host pixels per AO texel, slices, steps per side, strength
    float4 Ao;          // AO width, AO height, largest radius in host pixels, smallest in host pixels
};

AoParams LoadParams()
{
    AoParams p;
    uint64_t a = g_PushConstants.Params;
    p.Projection = vk::RawBufferLoad<float4>(a + 0, 16);
    p.Depth = vk::RawBufferLoad<float4>(a + 16, 16);
    p.Viewport = vk::RawBufferLoad<float4>(a + 32, 16);
    p.Misc = vk::RawBufferLoad<float4>(a + 48, 16);
    p.Radius = vk::RawBufferLoad<float4>(a + 64, 16);
    p.Sampling = vk::RawBufferLoad<float4>(a + 80, 16);
    p.Ao = vk::RawBufferLoad<float4>(a + 96, 16);
    return p;
}

float LoadDepth(AoParams p, int2 texel)
{
    texel = clamp(texel, int2(0, 0), int2(p.Misc.zw) - 1);
    return g_Texture2DDescriptorHeap[g_PushConstants.DepthIndex].Load(int3(texel, 0)).x;
}

// Sky (cleared, reversed Z) has depth 0.
bool IsSky(float depth)
{
    return depth <= 1e-7;
}

float ViewZ(AoParams p, float depth)
{
    float ndcZ = (depth - p.Depth.w) / p.Depth.z;
    return p.Depth.y / (ndcZ - p.Depth.x);
}

// At a host pixel position (texel centre = texel + 0.5).
float3 ViewPositionAtPixel(AoParams p, float2 pixel, float depth)
{
    float w = ViewZ(p, depth);
    float2 guest = pixel * p.Misc.x;
    float2 ndc = (guest - p.Viewport.yw) / p.Viewport.xz;
    return float3((ndc.x - p.Projection.z) * w / p.Projection.x,
                  (ndc.y - p.Projection.w) * w / p.Projection.y, w);
}

float3 ViewPosition(AoParams p, int2 texel, float depth)
{
    return ViewPositionAtPixel(p, float2(texel) + 0.5, depth);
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

// Host pixels per view-space unit at distance z (along x).
float PixelsPerUnit(AoParams p, float z)
{
    return p.Projection.x * abs(p.Viewport.x) / (z * p.Misc.x);
}
