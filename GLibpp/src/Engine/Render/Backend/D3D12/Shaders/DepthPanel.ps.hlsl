// hloubka kamery jako obrazek v casti obrazu
#include "DepthPanel.hlsli"

Texture2D<float> depth : register(t0);

float gray(int2 texel)
{
    return distanceGray(depth.Load(int3(texel, 0)));
}

float4 main(float4 position : SV_Position) : SV_Target
{
    return panel(position.xy);
}
