// DepthBits.ps.hlsl pro hloubku s vic vzorky na pixel (bere prvni).
Texture2DMS<float> depth : register(t0);

float4 main(float4 position : SV_Position) : SV_Target
{
    uint bits = asuint(depth.Load(int2(position.xy), 0));
    return float4((bits >> 16) & 255, (bits >> 8) & 255, bits & 255, bits >> 24) / 255.0;
}
