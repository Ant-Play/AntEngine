cbuffer vertexBuffer : register(b0)
{
    column_major float4x4 ProjectionMatrix;
};

struct VSInput
{
    float2 Position : POSITION;
    float4 Color : COLOR0;
    float2 UV : TEXCOORD0;
};

struct PSInput
{
    float4 Position : SV_POSITION;
    float4 Color : COLOR0;
    float2 UV : TEXCOORD0;
};

SamplerState sampler0 : register(s0);
Texture2D texture0 : register(t0);

PSInput VSMain(VSInput input)
{
    PSInput output;
    output.Position = mul(ProjectionMatrix, float4(input.Position, 0.0f, 1.0f));
    output.Color = input.Color;
    output.UV = input.UV;
    return output;
}

float4 PSMain(PSInput input) : SV_TARGET
{
    return input.Color * texture0.Sample(sampler0, input.UV);
}
