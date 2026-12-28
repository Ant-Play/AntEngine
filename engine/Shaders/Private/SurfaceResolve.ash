#define ANT_STANDARD_SURFACE 1
#define ANT_RESOLVE_SURFACE 1
#include "BasePass.ash"

Texture2D<float4> SurfaceHeader : register(t10);
Texture2D<float4> SurfacePosition : register(t11);
Texture2D<float4> SurfaceGeometricNormal : register(t12);
Texture2D<float4> SurfaceNormal : register(t13);
Texture2D<float4> SurfaceColor : register(t14);
ByteAddressBuffer SurfaceMaterials : register(t15);

float4 PSResolve(float4 pixel : SV_Position) : SV_Target
{
    const int3 at = int3(int2(pixel.xy), 0);
    const float4 header = SurfaceHeader.Load(at);
    // Preserve sky and forward materials (including negative tissue tags).
    // This pass binds the table length in the same lane used for the
    // material row by the store pass. Root buffer views have no bounds.
    [branch] if (header.a != -65504.0f || !(header.x >= 0 && header.x < BoundsOrigin.w))
        return header;

    const float4 world = SurfacePosition.Load(at);
    const float4 face = SurfaceGeometricNormal.Load(at);
    const float4 normal = SurfaceNormal.Load(at);
    const float4 color = SurfaceColor.Load(at);
    const uint material = uint(header.x) * 32u;
    const float4 specular = asfloat(SurfaceMaterials.Load4(material));
    const float3 emission = asfloat(SurfaceMaterials.Load3(material + 16u));
    const float3 emissive = max(emission, 0.0f) * (1.0f + LocalLightBufferOrigin.w);
    ResolvedIds = uint4(0,0,header.z > 0 ? 512u : 0u,0);
    PSInput input = (PSInput)0;
    input.WorldPosition = world.xyz;
    input.Position = pixel;
    const float3 view = SafeNormalize(CameraWorldPosition.xyz-world.xyz, normal.xyz);
    float4 diffuse = 0.0f;
    float2 mask = 1.0f;
    if (LightingOptions.w & 128u)
        mask = ReadScreenVisibility(pixel.xy, mul(float4(world.xyz, 1), View).z, diffuse);
    return LightSurface(input, face.xyz, normal.xyz, view, color.rgb, color.a, normal.w, min(face.w, mask.x),
        diffuse, min(world.w, mask.y), emissive, specular, 0, header.y, 0u);
}
