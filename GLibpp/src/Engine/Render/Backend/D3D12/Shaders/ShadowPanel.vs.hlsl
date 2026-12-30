// Mapa stinu jako obrazek: jeden trojuhelnik a rozsah hloubky kazdeho ze
// ctyr pasem. Korenova signatura plati pro vsechny panely.
#define ROOT "CBV(b0), DescriptorTable(SRV(t0))"

cbuffer Panel : register(b0)
{
    float4 u[3];
};

Texture2D<float> depth : register(t0);

struct Varyings
{
    float4 position : SV_Position;
    nointerpolation float4 nearest : NEAREST;
    nointerpolation float4 farthest : FARTHEST;
};

[RootSignature(ROOT)]
Varyings main(uint id : SV_VertexID)
{
    Varyings v;
    v.position = float4(id == 1 ? 3.0 : -1.0, id == 2 ? 3.0 : -1.0, 0.0, 1.0);
    v.nearest = 1.0;
    v.farthest = 0.0;
    if (u[0].z < 1.0 || u[2].y > 0.0)   // bodova svetla rozsah nepotrebuji
    {
        return v;
    }
    // kazdy nekolikaty texel staci; pasma jsou 2 x 2 (ShadowMap::tile)
    const int kSteps = 64;
    int2 size = int2(u[1].zw) / 2;
    for (int i = 0; i < 4; ++i)
    {
        float low = 1.0, high = 0.0;
        for (int j = 0; j < kSteps * kSteps; ++j)
        {
            int2 texel = int2(i % 2, i / 2) * size + int2(j % kSteps, j / kSteps) * size / kSteps;
            float d = depth.Load(int3(texel, 0));
            if (d < 1.0)
            {
                low = min(low, d);
                high = max(high, d);
            }
        }
        v.nearest[i] = low;
        v.farthest[i] = high;
    }
    return v;
}
