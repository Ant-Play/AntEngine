// Editor-only construction plane. Composite over the display color, outside
// lighting, auto-exposure and temporal accumulation.
Texture2D<float> GridDepth : register(t0);
cbuffer GridView : register(b0)
{
    float4 GridEye;        // XY origin modulo 25 cells, height, cell size
    float4 GridRight;      // horizontal half-frustum, 2 / width
    float4 GridUp;         // vertical half-frustum, 2 / height
    float4 GridForward;    // forward, depth scale
    float4 GridProjection; // depth offset, axis origin XY, pixel scale
    float4 GridStyle;      // opacity and distance fade range
};

float coverage(float2 cells, float2 footprint, float radius)
{
    float2 dist = abs(frac(cells + .5) - .5) / footprint;
    float2 ink = saturate(radius + .5 - dist) * (1 - smoothstep(.12, .36, footprint));
    return max(ink.x, ink.y);
}

float4 PSGrid(float4 p : SV_POSITION) : SV_TARGET
{
    const float2 screen = float2(p.x * GridRight.w - 1, 1 - p.y * GridUp.w);
    const float3 ray = GridForward.xyz + screen.x * GridRight.xyz + screen.y * GridUp.xyz;
    const float viewZ = -GridEye.z / (abs(ray.z) > 1e-6 ? ray.z : 1e-6);
    const float2 offset = ray.xy * viewZ;
    const float2 cells = (GridEye.xy + offset) / GridEye.w;
    const float2 footprint = max(fwidth(cells), 1e-6);
    const float px = GridProjection.w;
    const float minor = coverage(cells, footprint, .48 * px);
    const float major = coverage(cells / 5, footprint / 5, .65 * px);
    const float coarse = coverage(cells / 25, footprint / 25, .78 * px);
    const float2 axisDistance = abs(offset + GridProjection.yz) / (footprint * GridEye.w);
    const float2 axis = saturate(.5 + .90 * px - axisDistance);
    const float radius = max(abs(GridEye.z), GridEye.w * 2);
    const float fade = 1 - smoothstep(GridStyle.y, GridStyle.z, length(offset) / radius);
    const float depth = GridForward.w + GridProjection.x / max(1e-6, viewZ);
    const float scene = GridDepth.Load(int3(int2(p.xy),0));
    if(viewZ <= 0 || depth < 0 || depth > 1 || depth > scene + 0.0000007 || abs(ray.z) <= 1e-6) discard;

    float strength = max(.21 * minor, max(.40 * major, .50 * coarse));
    float3 color = lerp(float3(.115,.148,.21), float3(.08,.108,.16), major);
    const float main = max(axis.x,axis.y);
    color = lerp(color, axis.y > axis.x ? float3(.96,.26,.21) : float3(.21,.84,.46), main);
    strength = saturate(max(strength, main*.83) * fade * GridStyle.x);
    return float4(color * strength,strength);
}
