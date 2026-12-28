ByteAddressBuffer Values : register(t3);
RWByteAddressBuffer Histogram : register(u4);
RWByteAddressBuffer DrawArguments : register(u5);

cbuffer HistogramConstants : register(b2)
{
    uint ValueCount;
};

[numthreads(16, 1, 1)]
void CSMain(uint index : SV_DispatchThreadID)
{
    if (index == 0)
        DrawArguments.Store4(0, uint4(3, 1, 0, 0));
    if (index >= ValueCount)
        return;
    uint previous;
    Histogram.InterlockedAdd(4 * Values.Load(index * 4), 1, previous);
}
