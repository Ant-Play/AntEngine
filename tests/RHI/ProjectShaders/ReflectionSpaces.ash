ByteAddressBuffer InputValues : register(t7, space2);
RWStructuredBuffer<uint> OutputValues : register(u1, space4);

cbuffer Settings : register(b4, space3)
{
    uint4 Offset;
    uint4 Scale;
};

[numthreads(1, 1, 1)]
void CSMain()
{
    OutputValues[Offset.y] = InputValues.Load(Offset.x) * Scale.z;
}
