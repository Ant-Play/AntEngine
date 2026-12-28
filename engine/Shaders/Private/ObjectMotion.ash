#include "Foliage.ash"

cbuffer MotionTransform : register(b0)
{
    row_major float4x4 CurrentModel;
    row_major float4x4 PreviousModel;
    row_major float4x4 CurrentProjection;
    row_major float4x4 PreviousProjection;
    float4 WindNow;
    float4 WindBefore;
    float4 MotionControl; // jitter in pixels, history status, thin glass
};
#if ANT_SKINNED_MESH
cbuffer PoseNow : register(b1) { row_major float4x4 JointNow[64]; };
cbuffer PoseBefore : register(b2) { row_major float4x4 JointBefore[64]; };
#endif
Texture2D<float> MotionDepth : register(t0);

struct MotionInput
{
    float3 Position : POSITION;
#if ANT_SKINNED_MESH
    uint Joints01 : BLENDINDICES0;
    uint Joints23 : BLENDINDICES1;
    float4 Weights : BLENDWEIGHT0;
#else
    float2 UV : TEXCOORD0;
#endif
};

struct MotionVertex
{
    float4 Position : SV_POSITION;
    float4 Previous : TEXCOORD0;
    nointerpolation float4 Settings : TEXCOORD1;
};

MotionVertex VSMotion(MotionInput input)
{
    MotionVertex output;
#if ANT_SKINNED_MESH
    const uint4 joints = uint4(input.Joints01 & 65535u,input.Joints01 >> 16u,
                              input.Joints23 & 65535u,input.Joints23 >> 16u);
    float3 current = 0, previous = 0;
    [unroll] for (uint i=0;i<4;++i)
    {
        current += mul(float4(input.Position,1), JointNow[joints[i]]).xyz * input.Weights[i];
        previous += mul(float4(input.Position,1), JointBefore[joints[i]]).xyz * input.Weights[i];
    }
    const float4 p = mul(float4(current,1), CurrentModel);
    const float4 q = mul(float4(previous,1), PreviousModel);
#else
    const float4 p = ApplyFoliageBend(mul(float4(input.Position,1), CurrentModel), input.UV, WindNow.xyz);
    const float4 q = ApplyFoliageBend(mul(float4(input.Position,1), PreviousModel), input.UV, WindBefore.xyz);
#endif
    output.Position = mul(p, CurrentProjection);
    output.Previous = mul(q, PreviousProjection);
    output.Settings = MotionControl;
    return output;
}

// A zero alpha is reserved for the camera-only path. A negative value
// invalidates history. Thin glass retains the depth of the surface behind it.
float4 PSMotion(MotionVertex input) : SV_TARGET
{
    const uint2 pixel = uint2(input.Position.xy);
    const float depth = MotionDepth.Load(int3(pixel,0));
    const bool glass = input.Settings.w > 0.0f;
    const float gap = input.Position.z - depth;
    // Match the exact visibility of the alpha-tested, jittered base pass.
    // Do not write wind motion into holes between blades or behind opaque walls.
    if (glass ? gap > .0000005f : (depth >= 1 || abs(gap) > .0000005f)) discard;
    if (input.Previous.w <= .001f || input.Settings.z < 0) return float4(0,0,0,-1);
    uint width,height;
    MotionDepth.GetDimensions(width,height);
    const float2 oldUV = input.Previous.xy / input.Previous.w * float2(.5f,-.5f) + .5f;
    const float2 displacement = oldUV * float2(width,height) - input.Position.xy + input.Settings.xy;
    return float4(clamp(displacement,-65000.f,65000.f), min(input.Previous.w,65000.f), glass ? .5f : 1.0f);
}
