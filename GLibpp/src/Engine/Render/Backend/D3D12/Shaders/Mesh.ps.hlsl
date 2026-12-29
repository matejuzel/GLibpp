// Barva pixelu meshe: vsechny shadery materialu a mlha, vybira konstanta
// spolecna celemu kresleni. Uroven textury vybira a vzorkuje karta (na DIB
// RIP-mapy).
#include "MeshCommon.hlsli"

Texture2D<float4> image : register(t5);
SamplerState filtered : register(s0);
SamplerState level0 : register(s1);

int4 levels(float4 c) { return int4(c * 255.0 + 0.5); }

int4 surface(Varyings v)
{
    // derivace UV se musi vzit mimo vetveni
    float2 dx = ddx(v.uv), dy = ddy(v.uv);
    int id = shaderId();
    int4 base = int4(v.color);
    if (id == kUvDebug) return int4(int2(v.position.xy * u[5].xy * 255.0) & 255, 0, 255);
    if (id == kLambert) return int4(int3(v.color.rgb * v.intensity), base.a);
    if (id == kSmooth)
    {
        float len = length(v.normal);
        return int4(int3(v.color.rgb * lambert(len > 0.0 ? v.normal / len : float3(0.0, 0.0, 0.0))), base.a);
    }
    if (u[5].z == 0.0) return id == kTexturedLit ? int4(int3(v.color.rgb * v.intensity), base.a) : base;

    if (id == kTextured)
    {
        int2 size;
        image.GetDimensions(size.x, size.y);
        return levels(image.Load(int3(min(int2(frac(v.uv) * float2(size)), size - 1), 0)));
    }
    if (id == kBilinear) return levels(image.SampleLevel(level0, v.uv, 0.0));
    if (id == kAniso) return levels(image.SampleGrad(filtered, v.uv, dx, dy));
    if (id == kTexturedLit)
    {
        int3 lit = (levels(image.SampleGrad(filtered, v.uv, dx, dy)).rgb * int(v.intensity * 256.0)) >> 8;
        return int4((lit * (int3(u[6].rgb) + 1)) >> 8, 255);
    }
    return base;
}

float fogLevel(float level) { return max(level, -60.0); }

// fogAmount (Fog.h)
float fogAmount(float4 position)
{
    float2 p = floor(position.xy);
    float2 ray = u[8].xz + p * u[8].yw;
    float w = position.w;   // v pixel shaderu primo w, ne 1/w jako v GLSL
    float ray2 = 1.0 + dot(ray, ray);
    float thickness = u[7].w * w * sqrt(ray2);
    if (u[2].x > 0.0)
    {
        float rise = w * (u[3].x + dot(p, u[3].yz));
        rise += u[2].w * (w * w * ray2 - rise * rise);
        float pointLevel = fogLevel(u[2].y + rise * u[2].x);
        float stepLevel = pointLevel - fogLevel(u[2].y);
        float pointExp = exp(-pointLevel);
        thickness *= abs(stepLevel) < 0.02 ? 0.5 * (u[2].z + pointExp) : (u[2].z - pointExp) / stepLevel;
    }
    float amount = 1.0 - exp(-thickness);
    return amount > 0.0 ? amount : 0.0;   // NaN = bez mlhy, jako Fog.h
}

float4 main(Varyings v) : SV_Target
{
    int4 c = surface(v);
    if (u[7].w > 0.0)
    {
        int weight = int(fogAmount(v.position) * 256.0 + 0.5);
        c.rgb = (c.rgb * (256 - weight) + int3(u[7].rgb) * weight) >> 8;
    }
    return float4(c) / 255.0;
}
