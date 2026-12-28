#include "InteractionReticlePalette.ash"
#include "InteractionReticleVaryings.ash"

float CrossDistance(float2 offsetPixels, float arm, float thickness)
{
    const float horizontal = max(offsetPixels.x - arm, offsetPixels.y - thickness);
    const float vertical = max(offsetPixels.x - thickness, offsetPixels.y - arm);
    return min(horizontal, vertical);
}

float4 PSMain(ReticleVaryings input) : SV_Target
{
    const float2 pixels = abs(input.UV - 0.5f) / max(fwidth(input.UV), float2(0.000001f, 0.000001f));
    clip(-CrossDistance(pixels, 4.5f, 1.5f));
    const float centerWeight = saturate(0.5f - CrossDistance(pixels, 3.5f, 0.68f));
    return float4(lerp(InteractionReticleOutline, InteractionReticleCenter, centerWeight), 1.0f);
}
