// gbmp: contrast adaptive sharpening on the game's final picture, before its HUD (video.cpp,
// RunPostEffects). After AMD FidelityFX CAS (MIT): a sharpening cross (the four neighbours with a
// negative weight) whose weight is scaled down where the 3x3 neighbourhood already has strong
// contrast or sits near black or white, so edges don't ring and flat areas don't get noisy. Written
// here from its description. Param: sharpness 0-1.
struct PushConstants
{
    uint TextureIndex;
    uint SamplerIndex;
    float InvWidth;
    float InvHeight;
    float Param;
    uint Pad;
};

[[vk::push_constant]] ConstantBuffer<PushConstants> g_PushConstants;

Texture2D<float4> g_Texture2DDescriptorHeap[] : register(t0, space0);

float4 main(in float4 position : SV_Position) : SV_Target
{
    Texture2D<float4> source = g_Texture2DDescriptorHeap[g_PushConstants.TextureIndex];
    int2 t = int2(position.xy);
    uint width, height;
    source.GetDimensions(width, height);
    int2 last = int2(width, height) - 1;
    // a b c
    // d e f
    // g h i
    float3 a = source.Load(int3(clamp(t + int2(-1, -1), 0, last), 0)).rgb;
    float3 b = source.Load(int3(clamp(t + int2(0, -1), 0, last), 0)).rgb;
    float3 c = source.Load(int3(clamp(t + int2(1, -1), 0, last), 0)).rgb;
    float3 d = source.Load(int3(clamp(t + int2(-1, 0), 0, last), 0)).rgb;
    float4 center = source.Load(int3(t, 0));
    float3 e = center.rgb;
    float3 f = source.Load(int3(clamp(t + int2(1, 0), 0, last), 0)).rgb;
    float3 g = source.Load(int3(clamp(t + int2(-1, 1), 0, last), 0)).rgb;
    float3 h = source.Load(int3(clamp(t + int2(0, 1), 0, last), 0)).rgb;
    float3 i = source.Load(int3(clamp(t + int2(1, 1), 0, last), 0)).rgb;

    // Soft min / max: the cross's plus the whole 3x3's (range 0-2).
    float3 minCross = min(min(min(d, e), min(f, b)), h);
    float3 minAll = min(minCross, min(min(a, c), min(g, i)));
    float3 maxCross = max(max(max(d, e), max(f, b)), h);
    float3 maxAll = max(maxCross, max(max(a, c), max(g, i)));
    float3 minRgb = minCross + minAll;
    float3 maxRgb = maxCross + maxAll;

    // How much room there is to sharpen: small near black / white and where contrast is high (none
    // where the picture is above 1: 2 - max goes negative).
    float3 amp = saturate(min(minRgb, 2.0 - maxRgb) / max(maxRgb, 1e-5));
    amp = sqrt(amp);
    float sharpness = saturate(g_PushConstants.Param);
    float peak = -1.0 / lerp(8.0, 5.0, sharpness);
    float3 w = amp * peak;
    float3 result = (b * w + d * w + f * w + h * w + e) / (1.0 + 4.0 * w);
    // No clamp to 1: the final picture is HDR (R16G16B16A16_FLOAT, the game's 7e3), its glow around
    // lights above 1 until the present; a saturate here cut the bloom off.
    return float4(max(result, 0.0), center.a);
}
