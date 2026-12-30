#version 460 core
#extension GL_GOOGLE_include_directive : require
#include "MeshCommon.glsl"

// Barvy se pocitaji v celych urovnich 0..255 jako na DIB. Rozdil je jen ve
// filtraci: misto RIP-map vybira uroven a vzorkuje sama karta.

layout(binding = 0) uniform sampler2D image;
layout(binding = 1) uniform sampler2D shadowMap;
layout(binding = 2) uniform sampler2D pointShadowMap;

struct PointLight   // PointLightData
{
    vec4 at;      // poloha ve svete, dosah
    vec4 color;   // w = slot stinu, -1 bez nej
};

layout(std430, binding = 6) readonly buffer PointLightList
{
    PointLight pointLights[];
};

flat in vec4 vColor;
flat in vec3 vIntensity;
in vec3 vNormal;
in vec2 vUv;
in vec3 vView;
in vec4 vTint;
layout(location = 0) out vec4 color;

ivec4 levels(vec4 c)
{
    return ivec4(c * 255.0 + 0.5);
}

// nejblizsi texel nejpodrobnejsi urovne
ivec4 nearestTexel()
{
    ivec2 size = textureSize(image, 0);
    return levels(texelFetch(image, min(ivec2(fract(vUv) * vec2(size)), size - 1), 0));
}

// barva krat barva vrcholu, i alfa (ShaderTexturedLitColored.h)
ivec4 tinted(ivec4 c)
{
    return ivec4(vec4(c) * clamp(vTint, 0.0, 1.0) + 0.5);
}

// Kolik svetla ze smeru dopadne na bod p (prostor kamery) s jednotkovou
// normalou n: 1 = zadny stin. Rozlozeni konstant viz ShadowMap::constants.
float lightReaching(vec3 p, vec3 n)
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

    vec3 at = vec3(dot(u[14].xyz, p), dot(u[15].xyz, p), dot(u[16].xyz, p));
    vec3 side = vec3(dot(u[14].xyz, n), dot(u[15].xyz, n), dot(u[16].xyz, n));
    float size = u[21].z;
    for (int i = 0; i < int(u[21].x); ++i)
    {
        vec4 band = u[17 + i];
        float texel = 2.0 * band.w / size;
        // posun po normale a ke svetlu, at plocha nestini sama sebe
        vec3 q = at + side * (1.5 * texel) - band.xyz;
        vec2 ndc = q.xy / band.w;
        if (max(abs(ndc.x), abs(ndc.y)) > 1.0 - 8.0 / size)
        {
            continue;   // ShadowMap::kEdgeTexels
        }
        float depth = 0.5 - (q.z + texel) * u[21].y;
        // 4 x 4 texely s vahami, ktere se s bodem posouvaji plynule
        vec2 t = vec2(0.5 + 0.5 * ndc.x, 0.5 - 0.5 * ndc.y) * size - 0.5;
        vec2 whole = floor(t), part = t - whole;
        ivec2 corner = ivec2(whole) - 1 + ivec2(i % 2, i / 2) * int(size);
        float lit = 0.0;
        for (int y = 0; y < 4; ++y)
        {
            for (int x = 0; x < 4; ++x)
            {
                vec2 weight = vec2(x == 0 ? 1.0 - part.x : x == 3 ? part.x : 1.0, y == 0 ? 1.0 - part.y : y == 3 ? part.y : 1.0);
                if (texelFetch(shadowMap, corner + ivec2(x, y), 0).r >= depth)
                {
                    lit += weight.x * weight.y;
                }
            }
        }
        return mix(lit / 9.0, 1.0, fade);
    }
    return 1.0;
}

// Kolik svetla bodoveho svetla projde k bodu, q = od svetla k bodu v osach
// sveta: 1 = zadny stin. Steny krychle viz PointShadowFace.
float pointReaching(vec3 q, float range, int slot)
{
    vec3 size3 = abs(q);
    int axis = size3.x >= size3.y && size3.x >= size3.z ? 0 : size3.y >= size3.z ? 1 : 2;
    float ahead = size3[axis];
    float size = u[22].y;
    float close = min(0.05, 0.5 * range);   // kNear
    float m = max(ahead - 2.0 * ahead / size, close);
    float depth = range * (m - close) / ((range - close) * m);
    vec2 ndc = vec2(q[(axis + 1) % 3], q[(axis + 2) % 3]) / max(ahead, 1e-6) * u[22].z;
    int tile = slot * 6 + axis * 2 + (q[axis] < 0.0 ? 1 : 0);
    vec2 t = vec2(0.5 + 0.5 * ndc.x, 0.5 - 0.5 * ndc.y) * size - 0.5;
    vec2 whole = floor(t), part = t - whole;
    ivec2 corner = ivec2(whole) - 1 + ivec2(tile % int(u[22].w), tile / int(u[22].w)) * int(size);
    float lit = 0.0;
    for (int y = 0; y < 4; ++y)
    {
        for (int x = 0; x < 4; ++x)
        {
            vec2 weight = vec2(x == 0 ? 1.0 - part.x : x == 3 ? part.x : 1.0, y == 0 ? 1.0 - part.y : y == 3 ? part.y : 1.0);
            if (texelFetch(pointShadowMap, corner + ivec2(x, y), 0).r >= depth)
            {
                lit += weight.x * weight.y;
            }
        }
    }
    return lit / 9.0;
}

// Soucet bodovych svetel v bode p s jednotkovou normalou n (prostor kamery).
vec3 pointLight(vec3 p, vec3 n)
{
    vec3 sum = vec3(0.0, 0.0, 0.0);
    // vsechno ve svete
    p = vec3(dot(u[23].xyz, p) + u[23].w, dot(u[24].xyz, p) + u[24].w, dot(u[25].xyz, p) + u[25].w);
    n = vec3(dot(u[23].xyz, n), dot(u[24].xyz, n), dot(u[25].xyz, n));
    for (int i = 0; i < int(u[22].x); ++i)
    {
        vec4 at = pointLights[i].at;
        vec4 color = pointLights[i].color;
        vec3 away = p - at.xyz;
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
vec3 shaded(vec3 full, vec3 p, vec3 n)
{
    float reaching = lightReaching(p, n);
    vec3 light = reaching >= 1.0 ? full : mix(min(u[10].rgb, vec3(1.0)), full, reaching);
    if (u[22].x == 0.0)
    {
        return light;
    }
    // nad plnou barvu se ztlumi cele, ne po slozkach: ohen by u sebe zezelenal
    light += pointLight(p, n);
    return light / max(1.0, max(light.r, max(light.g, light.b)));
}

ivec4 surface()
{
    int id = shaderId();
    ivec4 base = ivec4(vColor);
    if (id == kUvDebug)
    {
        return ivec4(ivec2(gl_FragCoord.xy * u[5].xy * 255.0) & 255, 0, 255);
    }
    if (id == kLambert)
    {
        return ivec4(vColor.rgb * shaded(vIntensity, vView, vNormal), base.a);
    }
    if (id == kSmooth)
    {
        float len = length(vNormal);
        vec3 n = len > 0.0 ? vNormal / len : vec3(0.0);
        return ivec4(vColor.rgb * shaded(lambert(n), vView, n), base.a);
    }
    if (u[5].z == 0.0)
    {
        if (id != kTexturedLit && id != kTexturedLitColored)
        {
            return base;
        }
        ivec4 lit = ivec4(vColor.rgb * shaded(vIntensity, vView, vNormal), base.a);
        return id == kTexturedLit ? lit : tinted(lit);
    }

    if (id == kTextured)
    {
        return nearestTexel();
    }
    if (id == kBilinear)
    {
        return levels(textureLod(image, vUv, 0.0));
    }
    if (id == kAniso)
    {
        return levels(texture(image, vUv));
    }
    if (id == kTexturedLit || id == kTexturedLitColored)
    {
        ivec4 texel = levels(texture(image, vUv));
        ivec3 lit = (texel.rgb * ivec3(shaded(vIntensity, vView, vNormal) * 256.0)) >> 8;
        lit = (lit * (ivec3(u[6].rgb) + 1)) >> 8;
        return id == kTexturedLit ? ivec4(lit, 255) : tinted(ivec4(lit, texel.a));
    }
    return base;
}

float fogLevel(float level)
{
    return max(level, -60.0);
}

// fogAmount (Fog.h)
float fogAmount()
{
    vec2 p = floor(gl_FragCoord.xy);
    vec2 ray = u[8].xz + p * u[8].yw;
    float w = 1.0 / gl_FragCoord.w;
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
int alphaCoverage()
{
    int mask = 0;
    for (int i = 0; i < samples(); ++i)
    {
        if (textureLod(image, interpolateAtSample(vUv, i), 0.0).a > 0.51)
        {
            mask |= 1 << i;
        }
    }
    return mask;
}

// Mapa stinu, Material::shadowOpacity: propusti tento texel svetlo? Z kazdych
// 3 x 3 texelu jich zakryje opacity * 9; cteni mapy prumeruje prave 3 x 3
// texely, takze ve stinu zadny vzorek videt neni. shift = posun poradi texelu.
bool sieveOpen(vec2 position, float opacity, float shift)
{
    const int order[9] = int[9](0, 3, 6, 7, 1, 4, 5, 8, 2);
    ivec2 cell = ivec2(position) % 3;
    int rank = (order[cell.x + 3 * cell.y] + int(shift + 0.5)) % 9;
    return float(rank) + 0.5 > opacity * 9.0;
}

void main()
{
    gl_SampleMask[0] = ~0;
    if (samples() == 0)
    {
        // Mapa stinu: jen hloubka. Drobne listi je mensi nez jeji texel, nejblizsi
        // bod textury by se s kazdym posunem trefil jinam a stin by blikal.
        if (u[4].z != 0.0 && u[5].z != 0.0 && texture(image, vUv).a < 0.4)
        {
            discard;
        }
        if (u[9].x < 1.0 && sieveOpen(gl_FragCoord.xy, u[9].x, vIntensity.x))
        {
            discard;
        }
        color = vec4(0.0);
        return;
    }
    ivec4 c = surface();
    // alfa test az po surface, derivace UV musi byt drive
    if (u[4].z != 0.0 && u[5].z != 0.0)
    {
        if (samples() > 1)
        {
            gl_SampleMask[0] = alphaCoverage();
            if (gl_SampleMask[0] == 0)
            {
                discard;
            }
        }
        else if (nearestTexel().a < 128)
        {
            discard;   // AlphaTested.h
        }
    }
    if (u[7].w > 0.0)
    {
        int weight = int(fogAmount() * 256.0 + 0.5);
        c.rgb = (c.rgb * (256 - weight) + ivec3(u[7].rgb) * weight) >> 8;
    }
    color = vec4(c) / 255.0;
}
