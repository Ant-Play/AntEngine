// Independent static-light study. The scene geometry is the authored Redbird
// dining room in its local Blender coordinates, in metres. No production PSO
// or DXR requirement is introduced for the game.
RaytracingAccelerationStructure Scene : register(t0);
StructuredBuffer<float3> Vertices : register(t1);
StructuredBuffer<uint> Indices : register(t2);
struct Surface { float3 Point; float Valid; float3 Normal; float Depth; };
RWStructuredBuffer<Surface> Primary : register(u0);
RWStructuredBuffer<float> Faces : register(u1);
RWStructuredBuffer<float> Images : register(u2);
cbuffer Study : register(b0)
{
    uint Mode, Count, Slice, View;
};

static const uint Width = 640, Height = 360, Tile = 260;
static const float Range = 4.27f, Radius = .20f;
static const uint4 LightingOptions = uint4(0,0,1,256);
static const float4 SunShadowParameters = 0;
static const uint ShadowSampler = 0;
float3 Lamp() { return float3(2.17f, View == 0 ? 1.60f : 4.10f, 2.36f); }

struct StudyMap
{
    uint Unused;
    void GetDimensions(out uint width, out uint height)
    {
        width = Tile * 24;
        height = Tile * 5 / 4;
    }
    float Load(int3 at)
    {
        // A static study has no moving casters in the lower strip.
        if (any(at.xy < 0) || at.y >= Tile || at.x >= Tile * 6) return 1;
        return Faces[at.y*Tile*6 + at.x];
    }
    float SampleCmpLevelZero(uint ignored, float2 uv, float receiver)
    {
        float2 pixel = uv * float2(Tile*24, Tile*5/4) - .5f;
        int2 base = int2(floor(pixel));
        float4 v;
        [unroll] for (int i = 0; i < 4; ++i)
            v[i] = receiver <= Load(int3(base+int2(i&1,i>>1),0)) ? 1 : 0;
        float2 f = frac(pixel);
        return lerp(lerp(v.x,v.y,f.x),lerp(v.z,v.w,f.x),f.y);
    }
};
static StudyMap LocalShadowDepth = (StudyMap)0;
#define ANT_LOCAL_SHADOW_CUSTOM_MAP 1
#include "LocalShadow.ash"

bool Inspect(RayDesc ray, out float distance, out uint triangleId)
{
    RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> query;
    query.TraceRayInline(Scene, RAY_FLAG_NONE, 255, ray);
    while (query.Proceed()) {}
    distance = 0;
    triangleId = 0;
    if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return false;
    distance = query.CommittedRayT();
    triangleId = query.CommittedPrimitiveIndex();
    return true;
}

void FillFace(uint2 pixel)
{
    uint face = pixel.x / Tile;
    float2 uv = (float2(pixel.x % Tile, pixel.y) + .5f - .5f*Tile) * float2(2,-2) / (Tile-4);
    float sign = face % 2 == 0 ? 1 : -1;
    float3 direction = face < 2 ? float3(sign,sign*uv.x,uv.y) :
        (face < 4 ? float3(-sign*uv.x,sign,uv.y) : float3(sign*uv.x,uv.y,sign));
    const float nearZ = min(.12f, .055f * Range);
    RayDesc ray = {Lamp(),nearZ,direction,Range};
    float d; uint tri;
    bool hit = Inspect(ray,d,tri);
    Faces[pixel.y*6*Tile+pixel.x] = hit ? Range/(Range-nearZ)*(1-nearZ/d) : 1;
}

void TraceCamera(uint2 pixel, uint address)
{
    const float3 eye = View == 0 ? float3(2.02f,2.68f,1.665f) : float3(2.18f,4.00f,1.68f);
    const float3 aim = View == 0 ? float3(3.196f,2.092f,1.312f) : float3(3.163f,4.656f,1.22f);
    const float3 forward = normalize(aim - eye);
    const float3 right = normalize(cross(forward, float3(0,0,1)));
    const float3 up = cross(right,forward);
    const float2 delta = (float2(pixel)+.5f-.5f*float2(Width,Height)) * float2(1,-1) * (.736f/Height);
    const float3 direction = normalize(forward + delta.x*right + delta.y*up);
    RayDesc ray = {eye,.025f,direction,10.f};
    float t; uint tri;
    Surface s = (Surface)0;
    if (Inspect(ray,t,tri))
    {
        float3 a = Vertices[Indices[tri*3]], b = Vertices[Indices[tri*3+1]], c = Vertices[Indices[tri*3+2]];
        const float3 normal = normalize(cross(b-a,c-a));
        s.Point = eye + t*direction;
        s.Normal = dot(normal,direction)>0 ? -normal : normal;
        s.Depth = t;
        const float3 v = Lamp() - s.Point;
        s.Valid = dot(v,s.Normal)>.001f && length(v)<Range && normalize(v).z>.08f ? 1 : 0;
    }
    Primary[address]=s;
}

float Visible(float3 origin, float3 direction)
{
    RayDesc ray = {origin, .0004f, direction, .99975f};
    RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q;
    q.TraceRayInline(Scene, RAY_FLAG_NONE,255,ray);
    while (q.Proceed()) {}
    return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? 0 : 1;
}

[numthreads(8,8,1)]
void Main(uint3 thread : SV_DispatchThreadID)
{
    uint2 pixel = thread.xy;
    if (Mode == 0)
    {
        if (pixel.x < 6*Tile && pixel.y < Tile) FillFace(pixel);
        return;
    }
    if (pixel.x >= Width || pixel.y >= Height) return;
    const uint index = pixel.y*Width+pixel.x;
    if (Mode == 1) { TraceCamera(pixel,index); return; }
    const Surface s = Primary[index];
    float value = -1;
    if (s.Valid>0)
    {
        if (Mode==2)
            value = LocalVisibility(0, s.Point-Lamp(), Range, s.Normal, Radius);
        else
        {
            value = 0;
            const float3 origin = s.Point + s.Normal*.001f;
            [loop] for (uint i=0; i<Count; ++i)
            {
                const float angle = float(i) * 2.39996323f + (Count == 128 ? .75487766f : 0);
                const float radius = Count==1 ? 0 : Radius*sqrt((i+.5f)/float(Count));
                const float2 disk = radius * float2(cos(angle),sin(angle));
                value += Visible(origin, Lamp() + float3(disk,0) - origin);
            }
            value /= Count;
        }
    }
    Images[(View*5+Slice)*Width*Height+index] = value;
}
