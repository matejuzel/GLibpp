// mapa stinu jako obrazek: nejbliz svetlu bila, nejdal tmava, prazdno cerne
#include "DepthPanel.hlsli"

Texture2D<float> depth : register(t0);
static float4 low, high;   // rozsah pasem z ShadowPanel.vs.hlsl

float gray(int2 texel)
{
    float d = depth.Load(int3(texel, 0));
    if (d >= 1.0)
    {
        return 0.0;
    }
    if (u[2].y > 0.0)
    {
        // bodova svetla: vzdalenost od svetla ku dosahu (DepthRange::distance)
        return 1.0 - 0.9 * saturate(u[2].x / (u[2].y - d * (u[2].y - u[2].x)));
    }
    int2 tile = texel / (int2(u[1].zw) / 2);
    int i = tile.x + 2 * tile.y;
    float span = high[i] - low[i];
    float far01 = span > 0.0 ? saturate((d - low[i]) / span) : 0.0;
    return 1.0 - 0.9 * far01;
}

float4 main(float4 position : SV_Position, nointerpolation float4 nearest : NEAREST, nointerpolation float4 farthest : FARTHEST) : SV_Target
{
    low = nearest;
    high = farthest;
    return panel(position.xy);
}
