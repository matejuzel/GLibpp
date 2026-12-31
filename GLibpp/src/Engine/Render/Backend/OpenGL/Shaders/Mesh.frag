#version 460 core
#extension GL_GOOGLE_include_directive : require
#include "MeshCommon.glsl"

// Barvy se pocitaji v celych urovnich 0..255 jako na DIB. Rozdil je jen ve
// filtraci: misto RIP-map vybira uroven a vzorkuje sama karta.

layout(binding = 0) uniform sampler2D image;
layout(binding = 1) uniform sampler2D shadowMap;
layout(binding = 2) uniform sampler2D pointShadowMap;
layout(binding = 3) uniform sampler2D normalMap;
layout(binding = 4) uniform sampler2D sceneDepth;
layout(binding = 5) uniform sampler2DMS sceneDepthSamples;
layout(binding = 6) uniform sampler2D pictureBehind;

struct PointLight   // PointLightData
{
    vec4 at;      // poloha ve svete, dosah
    vec4 color;   // w = slot stinu, -1 bez nej
    vec4 look;    // prumer svetla (0 = bez mekkeho okraje), nejsirsi okraj, bias, close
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

// Mekky stin (PCSS): smer, kterym v tomto pixelu zacina spirala vzorku.
vec2 firstTurn()
{
    // sum bez viditelneho vzoru (interleaved gradient noise), v kazdem pixelu jiny
    float turn = 6.2831853 * fract(52.9829189 * fract(dot(floor(gl_FragCoord.xy), vec2(0.06711056, 0.00583715))));
    return vec2(cos(turn), sin(turn));
}

// dalsi smer spiraly: o zlaty uhel dal
vec2 turned(vec2 d)
{
    return vec2(-0.7373688 * d.x - 0.6754903 * d.y, 0.6754903 * d.x - 0.7373688 * d.y);
}

// Nejblizsi texel, ktery ma v bloku 3 x 3 poradi k % 9. Kazdych devet cteni tak
// vystrida cely vzorek poloprusvitneho stinu (sieveOpen) a zrno z nej neni.
ivec2 phased(ivec2 texel, int k)
{
    return texel + (ivec2(k % 3, k / 3 % 3) - texel % 3 + 4) % 3 - 1;
}

// Kolik ze ctyr texelu od at je dal nez depth, s vahami podle polohy mezi nimi.
float openOf4(sampler2D map, ivec2 at, vec2 part, float depth)
{
    vec4 open = step(vec4(depth, depth, depth, depth), textureGather(map, vec2(at + 1) / vec2(textureSize(map, 0))));
    vec2 rest = 1.0 - part;
    return dot(open, vec4(rest.x * part.y, part.x * part.y, part.x * rest.y, rest.x * rest.y));
}

// Mekky stin svetla ze smeru: nejdriv prumerna vyska prekazek nad plochou, z ni
// sirka okraje. t = misto v pasmu v texelech, corner = roh pasma, side =
// normala v osach svetla, texel = jeho strana ve svete.
float sunSoft(vec2 t, ivec2 corner, float depth, vec3 side, float texel)
{
    float scale = texel * u[27].y;   // hloubka na jeden texel vzdalenosti
    // plocha je naklonena: o kolik je v sousednim texelu dal od svetla
    vec2 slope = clamp(vec2(side.x, -side.y) / max(side.z, 0.1), -4.0, 4.0) * scale;
    float limit = u[28].y / texel;
    int count = int(u[10].w);
    vec2 d = firstTurn();
    float blocked = 0.0, height = 0.0;
    for (int k = 0; k < count; ++k)
    {
        ivec2 cell = ivec2(floor(t + 0.5 + d * (limit * float(k) / float(count))));
        vec2 o = vec2(cell) - t;
        float over = depth + dot(slope, o) - 0.1 * length(o) * scale - texelFetch(shadowMap, corner + cell, 0).r;
        if (over > 0.0)
        {
            blocked += 1.0;
            height += over;
        }
        d = turned(d);
    }
    if (blocked == 0.0)
    {
        return 1.0;
    }
    float radius = min(0.5 * u[28].x * height / (blocked * scale), limit);
    vec2 whole = floor(t), part = t - whole;
    float lit = 0.0;
    for (int j = 0; j < count; ++j)
    {
        vec2 away = floor(d * (radius * sqrt((float(j) + 0.5) / float(count))) + 0.5);
        ivec2 cell = phased(corner + ivec2(whole + away), j);
        vec2 o = vec2(cell - corner) - whole;
        lit += openOf4(shadowMap, cell, part, depth + dot(slope, o) - 0.1 * length(o) * scale);
        d = turned(d);
    }
    return lit / float(count);
}

// Kolik svetla ze smeru dopadne na bod p (prostor kamery) s jednotkovou
// normalou n: 1 = zadny stin. Rozlozeni konstant viz ShadowMap::constants.
float lightReaching(vec3 p, vec3 n)
{
    if (u[27].x == 0.0 || dot(n, u[1].xyz) <= 0.0)
    {
        return 1.0;   // odvracena plocha svetlo ze smeru nema
    }
    float fade = clamp((-p.z / u[27].w - 1.0 + u[28].w) / u[28].w, 0.0, 1.0);   // ke konci dosahu se stin ztraci
    if (fade >= 1.0)
    {
        return 1.0;
    }

    float size = u[27].z;
    for (int i = 0; i < int(u[27].x); ++i)
    {
        vec4 right = u[14 + 3 * i], up = u[15 + 3 * i], toward = u[16 + 3 * i];
        vec3 side = vec3(dot(right.xyz, n), dot(up.xyz, n), dot(toward.xyz, n));
        vec3 at = vec3(dot(right.xyz, p) + right.w, dot(up.xyz, p) + up.w, dot(toward.xyz, p) + toward.w);
        // podminkou, ne u[26][i]: vektor s promennym indexem je na karte pomaly
        float radius = i == 0 ? u[26].x : i == 1 ? u[26].y : i == 2 ? u[26].z : u[26].w;
        float texel = 2.0 * radius / size;
        // posun po normale a ke svetlu, at plocha nestini sama sebe
        vec3 q = at + side * (1.5 * texel * u[28].z);
        vec2 ndc = q.xy / radius;
        if (max(abs(ndc.x), abs(ndc.y)) > 1.0 - 8.0 / size - u[28].y / radius)
        {
            continue;   // ShadowMap::kEdgeTexels a misto na mekky okraj
        }
        float depth = 0.5 - (q.z + texel * u[28].z) * u[27].y;
        vec2 t = vec2(0.5 + 0.5 * ndc.x, 0.5 - 0.5 * ndc.y) * size - 0.5;
        ivec2 cornerOfBand = ivec2(i % 2, i / 2) * int(size);
        if (u[28].x > 0.0)
        {
            return mix(sunSoft(t, cornerOfBand, depth, side, texel), 1.0, fade);
        }
        // 4 x 4 texely s vahami, ktere se s bodem posouvaji plynule
        vec2 whole = floor(t), part = t - whole;
        ivec2 corner = ivec2(whole) - 1 + cornerOfBand;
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

// Kam do mapy patri smer v od svetla: stena krychle (PointShadowFace), misto v
// ni v texelech a delka v podel jeji osy.
void faceOf(vec3 v, out int face, out vec2 t, out float ahead)
{
    // slozky vybrane podminkou, ne v[osa]: pole s promennym indexem je na karte pomale
    vec3 size3 = abs(v);
    bool x = size3.x >= size3.y && size3.x >= size3.z, y = !x && size3.y >= size3.z;
    float along = x ? v.x : y ? v.y : v.z;
    float across = x ? v.y : y ? v.z : v.x;
    float down = x ? v.z : y ? v.x : v.y;
    ahead = max(abs(along), 1e-6);
    face = (x ? 0 : y ? 2 : 4) + (along < 0.0 ? 1 : 0);
    vec2 ndc = vec2(across, down) / ahead * u[29].z;
    t = vec2(0.5 + 0.5 * ndc.x, 0.5 - 0.5 * ndc.y) * u[29].y - 0.5;
}

ivec2 cornerOf(int tile)
{
    return ivec2(tile % int(u[29].w), tile / int(u[29].w)) * int(u[29].y);
}

// Mekky stin bodoveho svetla, postup jako sunSoft. Vzorky se rozbihaji kolem
// smeru q a kazdy si najde svou stenu, takze na hranach krychle nic nechybi.
float pointSoft(vec3 q, vec3 n, float range, int slot, vec4 look)
{
    float away = length(q);
    vec3 dir = q / away;
    vec3 a = normalize(cross(dir, abs(dir.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
    vec3 b = cross(dir, a);
    float facing = min(dot(dir, n), -1e-4);
    float close = min(look.w, 0.5 * range), keep = 1.0 - 2.0 * look.z / u[29].y;
    float limit = min(look.y / away, 0.5);
    int count = int(u[10].w);
    vec2 d = firstTurn();
    float blocked = 0.0, spread = 0.0, ahead;
    int face;
    vec2 t;
    for (int k = 0; k < count; ++k)
    {
        float r = limit * float(k) / float(count);
        vec3 v = dir + (a * d.x + b * d.y) * r;
        // jak daleko ve smeru v lezi plocha a jak daleko prekazka
        float surface = away * (clamp(facing / min(dot(v, n), -1e-4), 0.6, 1.6) * keep - 0.1 * r);
        faceOf(v, face, t, ahead);
        ivec2 cell = cornerOf(slot * 6 + face) + ivec2(floor(t + 0.5));
        float blocker = range * close / (range - texelFetch(pointShadowMap, cell, 0).r * (range - close)) / ahead;
        if (surface > blocker)
        {
            blocked += 1.0;
            spread += (surface - blocker) / blocker;
        }
        d = turned(d);
    }
    if (blocked == 0.0)
    {
        return 1.0;
    }
    float radius = min(0.5 * look.x * spread / (blocked * away), limit);
    int home;
    vec2 center;
    faceOf(dir, home, center, ahead);
    float lit = 0.0;
    for (int j = 0; j < count; ++j)
    {
        float r = radius * sqrt((float(j) + 0.5) / float(count));
        vec3 v = dir + (a * d.x + b * d.y) * r;
        float surface = away * (clamp(facing / min(dot(v, n), -1e-4), 0.6, 1.6) * keep - 0.1 * r);
        faceOf(v, face, t, ahead);
        if (face == home)
        {
            t = center + floor(t - center + 0.5);   // stejna vaha ve vsech ctenich, viz phased
        }
        vec2 whole = floor(t);
        float m = max(surface * ahead, close);
        lit += openOf4(pointShadowMap, phased(cornerOf(slot * 6 + face) + ivec2(whole), j), t - whole, range * (m - close) / ((range - close) * m));
        d = turned(d);
    }
    return lit / float(count);
}

// Kolik svetla bodoveho svetla projde k bodu, q = od svetla k bodu v osach
// sveta: 1 = zadny stin. Steny krychle viz PointShadowFace.
float pointReaching(vec3 q, float range, int slot, vec4 look)
{
    int face;
    vec2 t;
    float ahead;
    faceOf(q, face, t, ahead);
    float close = min(look.w, 0.5 * range);   // PointLight::shadowNear
    float m = max(ahead - 2.0 * look.z * ahead / u[29].y, close);
    float depth = range * (m - close) / ((range - close) * m);
    vec2 whole = floor(t), part = t - whole;
    ivec2 corner = ivec2(whole) - 1 + cornerOf(slot * 6 + face);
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

// Normala povrchu n pootocena normalovou mapou (Material::normalMap). Kudy na
// povrchu bezi textura, plyne z toho, jak se mezi sousednimi pixely meni poloha
// p a UV; tangenty ve vrcholech proto mesh mit nemusi. w = delka zprumerovane
// normaly z mapy: 1 = hladko, min = nerovnosti jsou mensi nez pixel.
vec4 bumped(vec3 n, vec3 p, vec2 uv, vec2 dx, vec2 dy)
{
    vec3 across = dFdx(p), down = dFdy(p);
    vec3 fromDown = cross(down, n), fromAcross = cross(n, across);
    vec3 right = fromDown * dx.x + fromAcross * dy.x;
    vec3 below = fromDown * dx.y + fromAcross * dy.y;
    float size = max(dot(right, right), dot(below, below));
    if (!(size > 0.0))
    {
        return vec4(n, 1.0);   // mesh bez UV
    }
    vec3 map = (textureGrad(normalMap, uv, dx, dy).rgb * 255.0 - 128.0) / 127.0;
    float smoothness = length(map);
    if (u[37].x != 0.0)
    {
        vec3 second = (textureGrad(normalMap, uv * u[37].x + u[37].yz, dx * u[37].x, dy * u[37].x).rgb * 255.0 - 128.0) / 127.0;
        smoothness *= length(second);
        map = vec3(map.xy + second.xy, map.z * second.z);   // rovna vrstva nemeni nic
    }
    // slabsi mapa ma i mensi rozptyl normal; 0.008 = zaokrouhleni v texture
    float even = clamp(1.0 - (1.0 - min(smoothness + 0.008, 1.0)) * u[1].w * u[1].w, 0.02, 1.0);
    map.xy *= u[1].w * (dot(across, fromDown) < 0.0 ? -1.0 : 1.0) / sqrt(size);
    vec3 turned = right * map.x - below * map.y + n * map.z;
    float len = length(turned);
    return vec4(len > 0.0 ? turned / len : n, even);
}

// Nerovnost odrazi nejvys tolikrat vic svetla nez povrch pod ni: na strane
// odvracene od svetla se tak nic nerozsviti a prechod do stinu je plynuly. Rovna
// mapa nemeni nic.
const float kEdgeOn = 8.0;

// Odlesk (Material::specular): kolik ze svetla na povrchu miri do kamery
// (Blinn-Phong, ktery s ostrosti neprida energii, a Fresnel podle Schlicka).
// relief = normala s nerovnostmi, n = normala povrchu, toLight a toEye
// jednotkove, vse v tomtez prostoru. Z rubu odlesk neni.
float glint(vec3 relief, vec3 n, vec3 toLight, vec3 toEye, float power)
{
    vec3 middle = toLight + toEye;
    middle /= max(length(middle), 0.0001);
    float grazing = 1.0 - clamp(dot(toEye, middle), 0.0, 1.0);
    float mirror = u[33].x + (1.0 - u[33].x) * grazing * grazing * grazing * grazing * grazing;
    float peak = pow(max(dot(relief, middle), 0.0001), power) * (power + 8.0) / 8.0;
    return mirror * peak * clamp(kEdgeOn * dot(n, toEye), 0.0, 1.0);
}

// Odlesk gleam (0..1 a vic) pres hotovou barvu povrchu c. Pri michani ho alfa
// zeslabi s povrchem: kde vrstva terenu konci, nesmi se lesknout.
ivec4 gleaming(ivec4 c, vec3 gleam)
{
    if (u[33].x == 0.0)
    {
        return c;
    }
    return ivec4(ivec3(min(vec3(c.rgb) + gleam * 255.0, 255.0)), c.a);
}

// Soucet bodovych svetel v bode p s jednotkovou normalou povrchu n; relief =
// taz normala s nerovnostmi (prostor kamery). K odlesku gleam pricte jejich.
vec3 pointLight(vec3 p, vec3 n, vec3 relief, float power, inout vec3 gleam)
{
    vec3 sum = vec3(0.0, 0.0, 0.0);
    // vsechno ve svete
    p = vec3(dot(u[30].xyz, p) + u[30].w, dot(u[31].xyz, p) + u[31].w, dot(u[32].xyz, p) + u[32].w);
    n = vec3(dot(u[30].xyz, n), dot(u[31].xyz, n), dot(u[32].xyz, n));
    if (u[1].w != 0.0 || u[33].x != 0.0)
    {
        relief = vec3(dot(u[30].xyz, relief), dot(u[31].xyz, relief), dot(u[32].xyz, relief));
    }
    vec3 toEye = vec3(0.0, 0.0, 0.0);
    if (u[33].x != 0.0)
    {
        toEye = normalize(vec3(u[30].w, u[31].w, u[32].w) - p);
    }
    for (int i = 0; i < int(u[29].x); ++i)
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
        if (u[1].w != 0.0)
        {
            facing = min(max(-dot(away, relief), 0.0), kEdgeOn * facing);
        }
        float s2 = distance2 / (at.w * at.w);
        float level = (1.0 - s2) * (1.0 - s2) / (1.0 + 12.0 * s2) * facing / sqrt(distance2);   // PointLight::falloff
        if (color.w >= 0.0)
        {
            // posun po normale, at plocha nestini sama sebe
            vec4 look = pointLights[i].look;
            vec3 q = away + n * (5.0 * look.z * sqrt(distance2) / u[29].y);
            level *= look.x > 0.0 ? pointSoft(q, n, at.w, int(color.w), look) : pointReaching(q, at.w, int(color.w), look);
        }
        sum += color.rgb * level;
        if (u[33].x != 0.0)
        {
            gleam += color.rgb * level * glint(relief, n, -away / sqrt(distance2), toEye, power);
        }
    }
    return sum;
}

// osvetleni full (lambert) se zakrytym svetlem ze smeru a s bodovymi svetly;
// n = normala povrchu (stiny), relief = i s nerovnostmi (svetlo), w viz bumped;
// sun = kolik svetla ze smeru dopada na relief, gleam = odlesk vsech svetel
vec3 shaded(vec3 full, float sun, vec3 p, vec3 n, vec4 relief, out vec3 gleam)
{
    gleam = vec3(0.0, 0.0, 0.0);
    float reaching = lightReaching(p, n);
    vec3 light = reaching >= 1.0 ? full : mix(min(u[10].rgb, vec3(1.0)), full, reaching);
    // slite nerovnosti odlesk rozsiri (Toksvig)
    float power = 1.0;
    if (u[33].x != 0.0)
    {
        power = u[33].y * relief.w / (relief.w + u[33].y * (1.0 - relief.w));
        gleam = u[9].rgb * (sun * reaching * glint(relief.xyz, n, u[1].xyz, -normalize(p), power));
    }
    if (u[29].x == 0.0)
    {
        return light;
    }
    // nad plnou barvu se ztlumi cele, ne po slozkach: ohen by u sebe zezelenal
    light += pointLight(p, n, relief.xyz, power, gleam);
    return light / max(1.0, max(light.r, max(light.g, light.b)));
}

ivec4 surface()
{
    // derivace UV se musi vzit mimo vetveni
    vec2 dx = dFdx(vUv), dy = dFdy(vUv);
    int id = shaderId();
    ivec4 base = ivec4(vColor);
    if (id == kUvDebug)
    {
        return ivec4(ivec2(gl_FragCoord.xy * u[5].xy * 255.0) & 255, 0, 255);
    }
    // osvetleni: plocha normala, hladka (kSmooth), nebo s nerovnostmi z mapy
    vec3 n = vNormal, full = vIntensity;
    float sun = 0.0;
    if (id == kSmooth || u[1].w != 0.0 || u[33].x != 0.0)
    {
        float len = length(n);
        n = len > 0.0 ? n / len : vec3(0.0);
        full = lambert(n);
        sun = clamp(dot(n, u[1].xyz), 0.0, 1.0);
    }
    vec4 relief = vec4(n, 1.0);
    if (u[1].w != 0.0)
    {
        relief = bumped(n, vView, vUv, dx, dy);
        sun = min(clamp(dot(relief.xyz, u[1].xyz), 0.0, 1.0), max(kEdgeOn * dot(n, u[1].xyz), 0.0));
        full = min(u[10].rgb + sun * u[9].rgb, vec3(1.0));
    }
    vec3 gleam;
    if (id == kLambert || id == kSmooth)
    {
        ivec4 lit = ivec4(vColor.rgb * shaded(full, sun, vView, n, relief, gleam), base.a);
        return gleaming(lit, gleam);
    }
    if (u[5].z == 0.0)
    {
        if (id != kTexturedLit && id != kTexturedLitColored)
        {
            return base;
        }
        ivec4 lit = ivec4(vColor.rgb * shaded(full, sun, vView, n, relief, gleam), base.a);
        return gleaming(id == kTexturedLit ? lit : tinted(lit), gleam);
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
        ivec3 lit = (texel.rgb * ivec3(shaded(full, sun, vView, n, relief, gleam) * 256.0)) >> 8;
        lit = (lit * (ivec3(u[6].rgb) + 1)) >> 8;
        return gleaming(id == kTexturedLit ? ivec4(lit, 255) : tinted(ivec4(lit, texel.a)), gleam);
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

// Prah alfy pro prolozenou texturu: tesne nad zadanou urovni (na kraji opakovane
// textury se primicha protejsi), ale uplne nepruhledny bod projde vzdy.
float alphaCut()
{
    return min((u[4].z + 2.05) / 255.0, 0.998);
}

// Alfa test s vic vzorky na pixel: tvar z textury (uroven 0) se rozhodne v miste
// kazdeho vzorku zvlast (prah alphaCut), okraj listu je pak vyhlazeny jako hrana trojuhelniku.
int alphaCoverage()
{
    int mask = 0;
    for (int i = 0; i < samples(); ++i)
    {
        if (textureLod(image, interpolateAtSample(vUv, i), 0.0).a > alphaCut())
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

// hloubka toho, co uz je nakreslene
float depthBehind(ivec2 at)
{
    return samples() > 1 ? texelFetch(sceneDepthSamples, at, 0).r : texelFetch(sceneDepth, at, 0).r;
}

// Kolik z pruhledneho povrchu zbude: bliz nez u[34].x pred tim, co je za nim,
// mizi k nule. Vzdalenost obou bodu se pocita z hloubky stejne.
float softEdge()
{
    float behind = depthBehind(ivec2(gl_FragCoord.xy));
    vec2 ndc = 2.0 * vec2(behind, gl_FragCoord.z) - 1.0;
    vec2 away = u[34].z / (ndc + u[34].y);
    return clamp((away.x - away.y) / u[34].x, 0.0, 1.0);
}

// Ztraceni u kamery (Material::nearFadeStart): kolik z povrchu zbude, 0 az 1.
float nearFade(vec3 view)
{
    return clamp((length(view) - u[33].w) / (abs(u[34].w) - u[33].w), 0.0, 1.0);
}

// Ktere vzorky pixelu z nepruhledneho povrchu zbudou, kdyz ho ma zbyt amount:
// kazdy pixel ctverce 4 x 4 ma jiny prah a vzorky pixelu jsou rovnomerne mezi nimi.
int fadeCoverage(vec2 position, float amount)
{
    const int order[16] = int[16](0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5);
    ivec2 cell = ivec2(position) % 4;
    float threshold = (float(order[cell.x + 4 * cell.y]) + 0.5) / 16.0;
    int mask = 0;
    for (int i = 0; i < samples(); ++i)
    {
        if (amount > fract(threshold + float(i) / float(samples())))
        {
            mask |= 1 << i;
        }
    }
    return mask;
}

// Zkresleni (Material::distortion): o kolik pixelu posunout obraz za povrchem.
vec2 bend()
{
    float len = length(vNormal);
    vec3 n = len > 0.0 ? vNormal / len : vec3(0.0, 0.0, 0.0);
    vec4 relief = bumped(n, vView, vUv, dFdx(vUv), dFdy(vUv));
    return (relief.xy - n.xy) * u[35].xy * gl_FragCoord.w;
}

// Obraz za povrchem posunuty o shift, vaha amount 0..1 posun zmensi. Alfa: kde
// posun mizi, prejde povrch do toho, co je pod nim, bez hrany.
vec4 distorted(vec2 shift, float amount)
{
    vec2 at = clamp(gl_FragCoord.xy + shift * amount, u[36].xy, u[36].zw);
    if (u[35].z != 0.0 && depthBehind(ivec2(at)) < gl_FragCoord.z)
    {
        at = gl_FragCoord.xy;   // tam je neco pred povrchem
    }
    vec2 size = vec2(textureSize(pictureBehind, 0));
    return vec4(textureLod(pictureBehind, at / size, 0.0).rgb, clamp(8.0 * amount, 0.0, 1.0));
}

void main()
{
    gl_SampleMask[0] = ~0;
    if (samples() == 0)
    {
        // Mapa stinu: jen hloubka. Drobne listi je mensi nez jeji texel, nejblizsi
        // bod textury by se s kazdym posunem trefil jinam a stin by blikal.
        if (u[4].z != 0.0 && u[5].z != 0.0 && texture(image, vUv).a < u[4].z / 320.0)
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
    vec2 shift = vec2(0.0, 0.0);
    if (u[35].x != 0.0)
    {
        shift = bend();   // derivace UV musi byt pred discard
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
        else if (float(nearestTexel().a) < u[4].z)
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
    if (u[34].x > 0.0)
    {
        color.a *= softEdge();
    }
    if (u[34].w != 0.0)
    {
        float amount = nearFade(vView);
        if (u[34].w < 0.0)
        {
            color.a *= amount;
        }
        else
        {
            gl_SampleMask[0] &= fadeCoverage(gl_FragCoord.xy, amount);
        }
        if (amount <= 0.0 || gl_SampleMask[0] == 0)
        {
            discard;
        }
    }
    if (u[35].x != 0.0)
    {
        color = distorted(shift, color.a);
    }
}
