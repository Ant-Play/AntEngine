// Selection is evaluated at the same jittered camera depth as the scene.
// The final stroke is composited after tone mapping, outside the history.
Texture2D<float> SelectionDepth : register(t0);
Texture2D<float4> SelectionMask : register(t1);

// Keep VSMotion's full interface. Removing the previous-position semantic
// would shift TEXCOORD1 to another hardware register in the pixel shader.
float4 PSSelection(float4 p : SV_POSITION, float4 previous : TEXCOORD0,
                   nointerpolation float4 settings : TEXCOORD1) : SV_TARGET
{
    const float depth = SelectionDepth.Load(int3(int2(p.xy), 0));
    const float gap = p.z - depth;
    const bool translucent = settings.w > 0;
    if (translucent ? gap > .0000005f : depth >= 1 || abs(gap) > .0000005f) discard;
    return settings.z > 1.5f ? float4(1,0,0,1) : float4(0,1,0,1);
}

float4 PSOutline(float4 p : SV_POSITION) : SV_TARGET
{
    const int2 at = int2(p.xy);
    const float2 center = SelectionMask.Load(int3(at,0)).rg;
    float2 edge = 0;
    // One solid pixel and a softer outer shoulder. The edge is outside the
    // object, so small meshes retain their original shading and texture.
    [unroll] for (int k=0; k<4; ++k)
    {
        const int2 axis = k==0 ? int2(1,0) : k==1 ? int2(0,1) : k==2 ? int2(-1,0) : int2(0,-1);
        edge = max(edge,SelectionMask.Load(int3(at+axis,0)).rg);
        edge = max(edge,SelectionMask.Load(int3(at+int2(axis.x-axis.y,axis.x+axis.y),0)).rg * .84f);
        edge = max(edge,SelectionMask.Load(int3(at+axis*2,0)).rg * .46f);
    }
    const float2 coverage = max(edge-center,0);
    const bool primary = coverage.x>=coverage.y;
    const float opacity = max(coverage.x,coverage.y);
    const float3 tint = primary ? float3(1,.64f,.095f) : float3(.13f,.71f,1.f);
    return float4(tint*opacity,opacity);
}
