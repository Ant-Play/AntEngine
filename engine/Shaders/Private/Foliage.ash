// Phase is computed in double precision about each view's own world origin.
// The same function must cover color, camera depth and both motion endpoints.
float4 ApplyFoliageBend(float4 world, float2 uv, float3 wind)
{
    [branch] if (wind.z > 0)
    {
        const float phase = dot(world.xyz, float3(.57f, .36f, .18f)) + wind.x;
        const float ripple = dot(world.xyz, float3(2.15f, -.94f, 1.22f)) + wind.y;
        // Integer harmonics preserve continuity at either wrapped phase.
        // Keep the root fixed. A stiffer base yields gradually, while the
        // tips lag behind the main gust and flutter across it.
        const float tip = saturate(1.0f - uv.y);
        const float gust = sin(phase - .43f*tip);
        const float flutter = sin(ripple + 1.12f*gust - tip);
        const float envelope = .80f + .20f*cos(4.0f*phase - ripple);
        const float travel = wind.z * tip * tip * (1.34f - .34f*tip) * envelope;
        const float2 motion = float2(.72f*gust + .17f*flutter, .33f*gust - .195f*flutter);
        world.xyz += float3(motion, -.173f*dot(motion,motion) + .07f*flutter) * travel;
    }
    return world;
}
