#ifndef ANT_ENVIRONMENT_MAP
#define ANT_ENVIRONMENT_MAP

// Ant world uses +Z up. Positive yaw rotates the photograph toward +Y.
float2 EnvironmentMapUv(float3 direction, float yawTurns)
{
    const float pi = 3.14159265f;
    const float longitude = abs(direction.x) + abs(direction.y) > 1e-7f ? atan2(direction.y, direction.x) : 0.0f;
    return float2(frac(longitude / (2.0f * pi) + 0.5f - yawTurns),
        acos(clamp(direction.z, -1.0f, 1.0f)) / pi);
}

#endif
