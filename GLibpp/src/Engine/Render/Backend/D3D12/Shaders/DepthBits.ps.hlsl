// Hloubka beze ztraty v barevnem targetu: jeji 32 bitu rozdelenych do kanalu
// (BGRA8, v pameti 0xAARRGGBB). Procesor je pak cte jako float (BackendD3D12::targetRead).
Texture2D<float> depth : register(t0);

float4 main(float4 position : SV_Position) : SV_Target
{
    uint bits = asuint(depth.Load(int3(position.xy, 0)));
    return float4((bits >> 16) & 255, (bits >> 8) & 255, bits & 255, bits >> 24) / 255.0;
}
