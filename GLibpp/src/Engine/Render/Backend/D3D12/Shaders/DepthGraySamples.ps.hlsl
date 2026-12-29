// DepthGray.ps.hlsl pro hloubku s vic vzorky na pixel (bere prvni).
// convertDepthToGrayScalar (DepthToGray.h); karta uklada hloubku 0..1 misto
// NDC -1..1, takze (1 - z) / 2 je tady 1 - hloubka
Texture2DMS<float> depth : register(t0);

float4 main(float4 position : SV_Position) : SV_Target
{
    float t = saturate(1.0 - depth.Load(int2(position.xy), 0));
    return float4((floor(sqrt(sqrt(t)) * 255.0) / 255.0).xxx, 1.0);
}
