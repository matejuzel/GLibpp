// Panely rozdeleneho pohledu (SplitView.h). Kdo vklada, doda
// float gray(int2 texel).
cbuffer Panel : register(b0)
{
    float4 u[3];   // 0 image, 1 source (x, y, sirka, vyska), 2 near, far, stupnice (DepthPanel::Constants)
};

float gray(int2 texel);

// DistanceGray (DepthRange.h): logaritmicka stupnice vzdalenosti, near bila
float distanceGray(float depth)
{
    float d = saturate(depth);
    float far01 = u[2].z > 0.0 ? log(u[2].y / (u[2].y - d * (u[2].y - u[2].x))) * u[2].z : d;
    return saturate(1.0 - far01);
}

float4 panel(float2 position)
{
    float2 inside = (position - u[0].xy) / max(u[0].zw, 1.0);
    if (u[0].z < 1.0 || any(inside < 0.0) || any(inside >= 1.0))
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    // prumer 4 x 4 mist pixelu, at zmenseny obrazek nezrni
    int2 first = int2(u[1].xy), last = first + int2(u[1].zw) - 1;
    float sum = 0.0;
    for (int i = 0; i < 16; ++i)
    {
        float2 at = inside + (float2(i % 4, i / 4) - 1.5) / (4.0 * u[0].zw);
        sum += gray(clamp(int2(u[1].xy + at * u[1].zw), first, last));
    }
    return float4((sum / 16.0).xxx, 1.0);
}
