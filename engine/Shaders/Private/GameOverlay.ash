// DirectWrite/Direct2D supply premultiplied display-space pixels at client resolution.
Texture2D<float4> OverlayPixels : register(t0);
float4 PSMain(float4 position : SV_POSITION) : SV_TARGET
{
    return OverlayPixels.Load(int3(int2(position.xy),0));
}
