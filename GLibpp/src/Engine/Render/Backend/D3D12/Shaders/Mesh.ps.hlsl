// Barva pixelu meshe: vsechny shadery materialu a mlha, vybira konstanta
// spolecna celemu kresleni. Uroven textury vybira a vzorkuje karta (na DIB
// RIP-mapy).
#include "MeshCommon.hlsli"

Texture2D<float4> image : register(t5);
Texture2D<float> shadowMap : register(t7);
Texture2D<float> pointShadowMap : register(t8);

struct PointLight   // PointLightData
{
    float4 at;      // poloha ve svete, dosah
    float4 color;   // w = slot stinu, -1 bez nej
};

StructuredBuffer<PointLight> pointLights : register(t9);
SamplerState filtered : register(s0);
SamplerState level0 : register(s1);

int4 levels(float4 c)
{
    return int4(c * 255.0 + 0.5);
}

// nejblizsi texel nejpodrobnejsi urovne
int4 nearestTexel(float2 uv)
{
    int2 size;
    image.GetDimensions(size.x, size.y);
    return levels(image.Load(int3(min(int2(frac(uv) * float2(size)), size - 1), 0)));
}

// barva krat barva vrcholu, i alfa (ShaderTexturedLitColored.h)
int4 tinted(int4 c, float4 tint)
{
    return int4(float4(c) * saturate(tint) + 0.5);
}

// Kolik svetla ze smeru dopadne na bod p (prostor kamery) s jednotkovou
// normalou n: 1 = zadny stin. Rozlozeni konstant viz ShadowMap::constants.
float lightReaching(float3 p, float3 n)
{
    if (u[21].x == 0.0 || dot(n, u[1].xyz) <= 0.0)
    {
        return 1.0;   // odvracena plocha svetlo ze smeru nema
    }
    float fade = clamp((-p.z / u[21].w - 0.9) * 10.0, 0.0, 1.0);   // ke konci dosahu se stin ztraci
    if (fade >= 1.0)
    {
        return 1.0;
    }

    float3 at = float3(dot(u[14].xyz, p), dot(u[15].xyz, p), dot(u[16].xyz, p));
    float3 side = float3(dot(u[14].xyz, n), dot(u[15].xyz, n), dot(u[16].xyz, n));
    float size = u[21].z;
    for (int i = 0; i < int(u[21].x); ++i)
    {
        float4 band = u[17 + i];
        float texel = 2.0 * band.w / size;
        // posun po normale a ke svetlu, at plocha nestini sama sebe
        float3 q = at + side * (1.5 * texel) - band.xyz;
        float2 ndc = q.xy / band.w;
        if (max(abs(ndc.x), abs(ndc.y)) > 1.0 - 8.0 / size)
        {
            continue;   // ShadowMap::kEdgeTexels
        }
        float depth = 0.5 - (q.z + texel) * u[21].y;
        // 4 x 4 texely s vahami, ktere se s bodem posouvaji plynule
        float2 t = float2(0.5 + 0.5 * ndc.x, 0.5 - 0.5 * ndc.y) * size - 0.5;
        float2 whole = floor(t), part = t - whole;
        int2 corner = int2(whole) - 1 + int2(i % 2, i / 2) * int(size);
        float lit = 0.0;
        for (int y = 0; y < 4; ++y)
        {
            for (int x = 0; x < 4; ++x)
            {
                float2 weight = float2(x == 0 ? 1.0 - part.x : x == 3 ? part.x : 1.0, y == 0 ? 1.0 - part.y : y == 3 ? part.y : 1.0);
                if (shadowMap.Load(int3(corner + int2(x, y), 0)) >= depth)
                {
                    lit += weight.x * weight.y;
                }
            }
        }
        return lerp(lit / 9.0, 1.0, fade);
    }
    return 1.0;
}

// Kolik svetla bodoveho svetla projde k bodu, q = od svetla k bodu v osach
// sveta: 1 = zadny stin. Steny krychle viz PointShadowFace.
float pointReaching(float3 q, float range, int slot)
{
    float3 size3 = abs(q);
    int axis = size3.x >= size3.y && size3.x >= size3.z ? 0 : size3.y >= size3.z ? 1 : 2;
    float ahead = size3[axis];
    float size = u[22].y;
    float close = min(0.05, 0.5 * range);   // kNear
    float m = max(ahead - 2.0 * ahead / size, close);
    float depth = range * (m - close) / ((range - close) * m);
    float2 ndc = float2(q[(axis + 1) % 3], q[(axis + 2) % 3]) / max(ahead, 1e-6) * u[22].z;
    int tile = slot * 6 + axis * 2 + (q[axis] < 0.0 ? 1 : 0);
    float2 t = float2(0.5 + 0.5 * ndc.x, 0.5 - 0.5 * ndc.y) * size - 0.5;
    float2 whole = floor(t), part = t - whole;
    int2 corner = int2(whole) - 1 + int2(tile % int(u[22].w), tile / int(u[22].w)) * int(size);
    float lit = 0.0;
    for (int y = 0; y < 4; ++y)
    {
        for (int x = 0; x < 4; ++x)
        {
            float2 weight = float2(x == 0 ? 1.0 - part.x : x == 3 ? part.x : 1.0, y == 0 ? 1.0 - part.y : y == 3 ? part.y : 1.0);
            if (pointShadowMap.Load(int3(corner + int2(x, y), 0)) >= depth)
            {
                lit += weight.x * weight.y;
            }
        }
    }
    return lit / 9.0;
}

// Soucet bodovych svetel v bode p s jednotkovou normalou n (prostor kamery).
float3 pointLight(float3 p, float3 n)
{
    float3 sum = float3(0.0, 0.0, 0.0);
    // vsechno ve svete
    p = float3(dot(u[23].xyz, p) + u[23].w, dot(u[24].xyz, p) + u[24].w, dot(u[25].xyz, p) + u[25].w);
    n = float3(dot(u[23].xyz, n), dot(u[24].xyz, n), dot(u[25].xyz, n));
    for (int i = 0; i < int(u[22].x); ++i)
    {
        float4 at = pointLights[i].at;
        float4 color = pointLights[i].color;
        float3 away = p - at.xyz;
        float distance2 = dot(away, away);
        float facing = -dot(away, n);
        if (facing <= 0.0 || distance2 >= at.w * at.w)
        {
            continue;
        }
        float s2 = distance2 / (at.w * at.w);
        float level = (1.0 - s2) * (1.0 - s2) / (1.0 + 12.0 * s2) * facing / sqrt(distance2);   // PointLight::falloff
        if (color.w >= 0.0)
        {
            // posun po normale, at plocha nestini sama sebe
            level *= pointReaching(away + n * (5.0 * sqrt(distance2) / u[22].y), at.w, int(color.w));
        }
        sum += color.rgb * level;
    }
    return sum;
}

// osvetleni full (lambert) se zakrytym svetlem ze smeru a s bodovymi svetly
float3 shaded(float3 full, float3 p, float3 n)
{
    float reaching = lightReaching(p, n);
    float3 light = reaching >= 1.0 ? full : lerp(min(u[10].rgb, 1.0), full, reaching);
    if (u[22].x == 0.0)
    {
        return light;
    }
    // nad plnou barvu se ztlumi cele, ne po slozkach: ohen by u sebe zezelenal
    light += pointLight(p, n);
    return light / max(1.0, max(light.r, max(light.g, light.b)));
}

int4 surface(Varyings v)
{
    // derivace UV se musi vzit mimo vetveni
    float2 dx = ddx(v.uv), dy = ddy(v.uv);
    int id = shaderId();
    int4 base = int4(v.color);
    if (id == kUvDebug)
    {
        return int4(int2(v.position.xy * u[5].xy * 255.0) & 255, 0, 255);
    }
    if (id == kLambert)
    {
        return int4(int3(v.color.rgb * shaded(v.intensity, v.view, v.normal)), base.a);
    }
    if (id == kSmooth)
    {
        float len = length(v.normal);
        float3 n = len > 0.0 ? v.normal / len : float3(0.0, 0.0, 0.0);
        return int4(int3(v.color.rgb * shaded(lambert(n), v.view, n)), base.a);
    }
    if (u[5].z == 0.0)
    {
        if (id != kTexturedLit && id != kTexturedLitColored)
        {
            return base;
        }
        int4 lit = int4(int3(v.color.rgb * shaded(v.intensity, v.view, v.normal)), base.a);
        if (id == kTexturedLitColored)
        {
            return tinted(lit, v.tint);
        }
        return lit;
    }

    if (id == kTextured)
    {
        return nearestTexel(v.uv);
    }
    if (id == kBilinear)
    {
        return levels(image.SampleLevel(level0, v.uv, 0.0));
    }
    if (id == kAniso)
    {
        return levels(image.SampleGrad(filtered, v.uv, dx, dy));
    }
    if (id == kTexturedLit || id == kTexturedLitColored)
    {
        int4 texel = levels(image.SampleGrad(filtered, v.uv, dx, dy));
        int3 lit = (texel.rgb * int3(shaded(v.intensity, v.view, v.normal) * 256.0)) >> 8;
        lit = (lit * (int3(u[6].rgb) + 1)) >> 8;
        if (id == kTexturedLit)
        {
            return int4(lit, 255);
        }
        return tinted(int4(lit, texel.a), v.tint);
    }
    return base;
}

float fogLevel(float level)
{
    return max(level, -60.0);
}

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
    {
        if (image.SampleLevel(level0, EvaluateAttributeAtSample(v.uv, i), 0.0).a > 0.51)
        {
            mask |= 1u << i;
        }
    }
    return mask;
}

// Mapa stinu, Material::shadowOpacity: propusti tento texel svetlo? Z kazdych
// 3 x 3 texelu jich zakryje opacity * 9; cteni mapy prumeruje prave 3 x 3
// texely, takze ve stinu zadny vzorek videt neni. shift = posun poradi texelu.
bool sieveOpen(float2 position, float opacity, float shift)
{
    const int order[9] = { 0, 3, 6, 7, 1, 4, 5, 8, 2 };
    int2 cell = int2(position) % 3;
    int rank = (order[cell.x + 3 * cell.y] + int(shift + 0.5)) % 9;
    return float(rank) + 0.5 > opacity * 9.0;
}

float4 main(Varyings v, out uint coverage : SV_Coverage) : SV_Target
{
    coverage = ~0u;
    if (samples() == 0)
    {
        // Mapa stinu: jen hloubka. Drobne listi je mensi nez jeji texel, nejblizsi
        // bod textury by se s kazdym posunem trefil jinam a stin by blikal.
        if (u[4].z != 0.0 && u[5].z != 0.0 && image.Sample(filtered, v.uv).a < 0.4)
        {
            discard;
        }
        if (u[9].x < 1.0 && sieveOpen(v.position.xy, u[9].x, v.intensity.x))
        {
            discard;
        }
        return 0.0;
    }
    int4 c = surface(v);
    if (u[4].z != 0.0 && u[5].z != 0.0)
    {
        if (samples() > 1)
        {
            coverage = alphaCoverage(v);
            if (coverage == 0)
            {
                discard;
            }
        }
        else if (nearestTexel(v.uv).a < 128)
        {
            discard;   // AlphaTested.h
        }
    }
    if (u[7].w > 0.0)
    {
        int weight = int(fogAmount(v.position) * 256.0 + 0.5);
        c.rgb = (c.rgb * (256 - weight) + int3(u[7].rgb) * weight) >> 8;
    }
    return float4(c) / 255.0;
}
