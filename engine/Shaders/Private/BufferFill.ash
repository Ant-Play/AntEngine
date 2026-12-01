RWByteAddressBuffer Output : register(u0);

cbuffer FillData : register(b0)
{
    uint4 FillRange;
};

[numthreads(64, 1, 1)]
void CSMain(uint3 threadId : SV_DispatchThreadID)
{
    if (threadId.x < FillRange.z)
    {
        Output.Store((FillRange.y + threadId.x) * 4u, FillRange.x);
    }
}
