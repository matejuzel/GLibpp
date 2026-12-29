// Barva pixelu meshe: vsechny shadery materialu a mlha, vybira konstanta
// spolecna celemu kresleni. Uroven textury vybira a vzorkuje karta (na DIB
// RIP-mapy).
#include "MeshCommon.hlsli"

Texture2D<float4> image : register(t5);
SamplerState filtered : register(s0);
SamplerState level0 : register(s1);

int4 levels(float4 c) { return int4(c * 255.0 + 0.5); }

// nejblizsi texel nejpodrobnejsi urovne
int4 nearestTexel(float2 uv)
{
    int2 size;
    image.GetDimensions(size.x, size.y);
    return levels(image.Load(int3(min(int2(frac(uv) * float2(size)), size - 1), 0)));
}

// barva krat barva vrcholu, i alfa (ShaderTexturedLitColored.h)
int4 tinted(int4 c, float4 tint) { return int4(float4(c) * saturate(tint) + 0.5); }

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
    if (u[5].z == 0.0)
    {
        int4 lit = int4(int3(v.color.rgb * v.intensity), base.a);
        if (id == kTexturedLitColored) return tinted(lit, v.tint);
        return id == kTexturedLit ? lit : base;
    }

    if (id == kTextured) return nearestTexel(v.uv);
    if (id == kBilinear) return levels(image.SampleLevel(level0, v.uv, 0.0));
    if (id == kAniso) return levels(image.SampleGrad(filtered, v.uv, dx, dy));
    if (id == kTexturedLit || id == kTexturedLitColored)
    {
        int4 texel = levels(image.SampleGrad(filtered, v.uv, dx, dy));
        int3 lit = (texel.rgb * int3(v.intensity * 256.0)) >> 8;
        lit = (lit * (int3(u[6].rgb) + 1)) >> 8;
        if (id == kTexturedLit) return int4(lit, 255);
        return tinted(int4(lit, texel.a), v.tint);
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

// Alfa test s vic vzorky na pixel: tvar z textury (uroven 0) se rozhodne v miste
// kazdeho vzorku zvlast (prah tesne nad pulkou: na kraji opakovane textury se primicha protejsi), okraj listu je pak vyhlazeny jako hrana trojuhelniku.
uint alphaCoverage(Varyings v)
{
    uint mask = 0;
    for (int i = 0; i < samples(); ++i)
        if (image.SampleLevel(level0, EvaluateAttributeAtSample(v.uv, i), 0.0).a > 0.51) mask |= 1u << i;
    return mask;
}

float4 main(Varyings v, out uint coverage : SV_Coverage) : SV_Target
{
    int4 c = surface(v);
    coverage = ~0u;
    if (u[4].z != 0.0 && u[5].z != 0.0)
    {
        if (samples() > 1)
        {
            coverage = alphaCoverage(v);
            if (coverage == 0) discard;
        }
        else if (nearestTexel(v.uv).a < 128) discard;   // AlphaTested.h
    }
    if (u[7].w > 0.0)
    {
        int weight = int(fogAmount(v.position) * 256.0 + 0.5);
        c.rgb = (c.rgb * (256 - weight) + int3(u[7].rgb) * weight) >> 8;
    }
    return float4(c) / 255.0;
}
