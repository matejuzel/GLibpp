// DepthPanel.ps.hlsl pro hloubku s vic vzorky na pixel (bere prvni)
#include "DepthPanel.hlsli"

Texture2DMS<float> depth : register(t0);

float gray(int2 texel)
{
    return distanceGray(depth.Load(texel, 0));
}

float4 main(float4 position : SV_Position) : SV_Target
{
    return panel(position.xy);
}
