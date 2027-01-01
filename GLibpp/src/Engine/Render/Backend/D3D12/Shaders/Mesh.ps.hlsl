// Barva pixelu meshe: vsechny shadery materialu a mlha, vybira konstanta
// spolecna celemu kresleni. Uroven textury vybira a vzorkuje karta (na DIB
// RIP-mapy).
#include "MeshCommon.hlsli"

Texture2D<float4> image : register(t5);
Texture2D<float> shadowMap : register(t7);
Texture2D<float> pointShadowMap : register(t8);
Texture2D<float4> normalMap : register(t10);
#ifdef DEPTH_SAMPLES
Texture2DMS<float> sceneDepth : register(t12);
#else
Texture2D<float> sceneDepth : register(t12);
#endif

Texture2D<float4> pictureBehind : register(t13);

struct PointLight   // PointLightData
{
    float4 at;      // poloha ve svete, dosah
    float4 color;   // w = slot stinu, -1 bez nej
    float4 look;    // prumer svetla (0 = bez mekkeho okraje), nejsirsi okraj, bias, close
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

static float2 pixel = float2(0.0, 0.0);   // SV_Position, pro firstTurn

// Mekky stin (PCSS): smer, kterym v tomto pixelu zacina spirala vzorku.
float2 firstTurn()
{
    // sum bez viditelneho vzoru (interleaved gradient noise), v kazdem pixelu jiny
    float turn = 6.2831853 * frac(52.9829189 * frac(dot(floor(pixel), float2(0.06711056, 0.00583715))));
    return float2(cos(turn), sin(turn));
}

// dalsi smer spiraly: o zlaty uhel dal
float2 turned(float2 d)
{
    return float2(-0.7373688 * d.x - 0.6754903 * d.y, 0.6754903 * d.x - 0.7373688 * d.y);
}

// Nejblizsi texel, ktery ma v bloku 3 x 3 poradi k % 9. Kazdych devet cteni tak
// vystrida cely vzorek poloprusvitneho stinu (sieveOpen) a zrno z nej neni.
int2 phased(int2 texel, int k)
{
    return texel + (int2(k % 3, k / 3 % 3) - texel % 3 + 4) % 3 - 1;
}

// Kolik ze ctyr texelu od at je dal nez depth, s vahami podle polohy mezi nimi.
float openOf4(Texture2D<float> map, int2 at, float2 part, float depth)
{
    float2 mapSize;
    map.GetDimensions(mapSize.x, mapSize.y);
    float4 open = step(float4(depth, depth, depth, depth), map.Gather(level0, float2(at + 1) / mapSize));
    float2 rest = 1.0 - part;
    return dot(open, float4(rest.x * part.y, part.x * part.y, part.x * rest.y, rest.x * rest.y));
}

// Mekky stin svetla ze smeru: nejdriv prumerna vyska prekazek nad plochou, z ni
// sirka okraje. t = misto v pasmu v texelech, corner = roh pasma, side =
// normala v osach svetla, texel = jeho strana ve svete.
float sunSoft(float2 t, int2 corner, float depth, float3 side, float texel)
{
    float scale = texel * u[27].y;   // hloubka na jeden texel vzdalenosti
    // plocha je naklonena: o kolik je v sousednim texelu dal od svetla
    float2 slope = clamp(float2(side.x, -side.y) / max(side.z, 0.1), -4.0, 4.0) * scale;
    float limit = u[28].y / texel;
    int count = int(u[10].w);
    float2 d = firstTurn();
    float blocked = 0.0, height = 0.0;
    for (int k = 0; k < count; ++k)
    {
        int2 cell = int2(floor(t + 0.5 + d * (limit * float(k) / float(count))));
        float2 o = float2(cell) - t;
        float over = depth + dot(slope, o) - 0.1 * length(o) * scale - shadowMap.Load(int3(corner + cell, 0));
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
    float2 whole = floor(t), part = t - whole;
    float lit = 0.0;
    for (int j = 0; j < count; ++j)
    {
        float2 away = floor(d * (radius * sqrt((float(j) + 0.5) / float(count))) + 0.5);
        int2 cell = phased(corner + int2(whole + away), j);
        float2 o = float2(cell - corner) - whole;
        lit += openOf4(shadowMap, cell, part, depth + dot(slope, o) - 0.1 * length(o) * scale);
        d = turned(d);
    }
    return lit / float(count);
}

// Kolik svetla ze smeru dopadne na bod p (prostor kamery) s jednotkovou
// normalou n: 1 = zadny stin. Rozlozeni konstant viz ShadowMap::constants.
float lightReaching(float3 p, float3 n)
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
        float4 right = u[14 + 3 * i], up = u[15 + 3 * i], toward = u[16 + 3 * i];
        float3 side = float3(dot(right.xyz, n), dot(up.xyz, n), dot(toward.xyz, n));
        float3 at = float3(dot(right.xyz, p) + right.w, dot(up.xyz, p) + up.w, dot(toward.xyz, p) + toward.w);
        // podminkou, ne u[26][i]: vektor s promennym indexem je na karte pomaly
        float radius = i == 0 ? u[26].x : i == 1 ? u[26].y : i == 2 ? u[26].z : u[26].w;
        float texel = 2.0 * radius / size;
        // posun po normale a ke svetlu, at plocha nestini sama sebe
        float3 q = at + side * (1.5 * texel * u[28].z);
        float2 ndc = q.xy / radius;
        if (max(abs(ndc.x), abs(ndc.y)) > 1.0 - 8.0 / size - u[28].y / radius)
        {
            continue;   // ShadowMap::kEdgeTexels a misto na mekky okraj
        }
        float depth = 0.5 - (q.z + texel * u[28].z) * u[27].y;
        float2 t = float2(0.5 + 0.5 * ndc.x, 0.5 - 0.5 * ndc.y) * size - 0.5;
        int2 cornerOfBand = int2(i % 2, i / 2) * int(size);
        if (u[28].x > 0.0)
        {
            return lerp(sunSoft(t, cornerOfBand, depth, side, texel), 1.0, fade);
        }
        // 4 x 4 texely s vahami, ktere se s bodem posouvaji plynule
        float2 whole = floor(t), part = t - whole;
        int2 corner = int2(whole) - 1 + cornerOfBand;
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

// Kam do mapy patri smer v od svetla: stena krychle (PointShadowFace), misto v
// ni v texelech a delka v podel jeji osy.
void faceOf(float3 v, out int face, out float2 t, out float ahead)
{
    // slozky vybrane podminkou, ne v[osa]: pole s promennym indexem je na karte pomale
    float3 size3 = abs(v);
    bool x = size3.x >= size3.y && size3.x >= size3.z, y = !x && size3.y >= size3.z;
    float along = x ? v.x : y ? v.y : v.z;
    float across = x ? v.y : y ? v.z : v.x;
    float down = x ? v.z : y ? v.x : v.y;
    ahead = max(abs(along), 1e-6);
    face = (x ? 0 : y ? 2 : 4) + (along < 0.0 ? 1 : 0);
    float2 ndc = float2(across, down) / ahead * u[29].z;
    t = float2(0.5 + 0.5 * ndc.x, 0.5 - 0.5 * ndc.y) * u[29].y - 0.5;
}

int2 cornerOf(int tile)
{
    return int2(tile % int(u[29].w), tile / int(u[29].w)) * int(u[29].y);
}

// Mekky stin bodoveho svetla, postup jako sunSoft. Vzorky se rozbihaji kolem
// smeru q a kazdy si najde svou stenu, takze na hranach krychle nic nechybi.
float pointSoft(float3 q, float3 n, float range, int slot, float4 look)
{
    float away = length(q);
    float3 dir = q / away;
    float3 a = normalize(cross(dir, abs(dir.y) < 0.9 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0)));
    float3 b = cross(dir, a);
    float facing = min(dot(dir, n), -1e-4);
    float close = min(look.w, 0.5 * range), keep = 1.0 - 2.0 * look.z / u[29].y;
    float limit = min(look.y / away, 0.5);
    int count = int(u[10].w);
    float2 d = firstTurn();
    float blocked = 0.0, spread = 0.0, ahead;
    int face;
    float2 t;
    for (int k = 0; k < count; ++k)
    {
        float r = limit * float(k) / float(count);
        float3 v = dir + (a * d.x + b * d.y) * r;
        // jak daleko ve smeru v lezi plocha a jak daleko prekazka
        float surface = away * (clamp(facing / min(dot(v, n), -1e-4), 0.6, 1.6) * keep - 0.1 * r);
        faceOf(v, face, t, ahead);
        int2 cell = cornerOf(slot * 6 + face) + int2(floor(t + 0.5));
        float blocker = range * close / (range - pointShadowMap.Load(int3(cell, 0)) * (range - close)) / ahead;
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
    float2 center;
    faceOf(dir, home, center, ahead);
    float lit = 0.0;
    for (int j = 0; j < count; ++j)
    {
        float r = radius * sqrt((float(j) + 0.5) / float(count));
        float3 v = dir + (a * d.x + b * d.y) * r;
        float surface = away * (clamp(facing / min(dot(v, n), -1e-4), 0.6, 1.6) * keep - 0.1 * r);
        faceOf(v, face, t, ahead);
        if (face == home)
        {
            t = center + floor(t - center + 0.5);   // stejna vaha ve vsech ctenich, viz phased
        }
        float2 whole = floor(t);
        float m = max(surface * ahead, close);
        lit += openOf4(pointShadowMap, phased(cornerOf(slot * 6 + face) + int2(whole), j), t - whole, range * (m - close) / ((range - close) * m));
        d = turned(d);
    }
    return lit / float(count);
}

// Kolik svetla bodoveho svetla projde k bodu, q = od svetla k bodu v osach
// sveta: 1 = zadny stin. Steny krychle viz PointShadowFace.
float pointReaching(float3 q, float range, int slot, float4 look)
{
    int face;
    float2 t;
    float ahead;
    faceOf(q, face, t, ahead);
    float close = min(look.w, 0.5 * range);   // PointLight::shadowNear
    float m = max(ahead - 2.0 * look.z * ahead / u[29].y, close);
    float depth = range * (m - close) / ((range - close) * m);
    float2 whole = floor(t), part = t - whole;
    int2 corner = int2(whole) - 1 + cornerOf(slot * 6 + face);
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

// Normala povrchu n pootocena normalovou mapou (Material::normalMap). Kudy na
// povrchu bezi textura, plyne z toho, jak se mezi sousednimi pixely meni poloha
// p a UV; tangenty ve vrcholech proto mesh mit nemusi. w = delka zprumerovane
// normaly z mapy: 1 = hladko, min = nerovnosti jsou mensi nez pixel.
float4 bumped(float3 n, float3 p, float2 uv, float2 dx, float2 dy)
{
    float3 across = ddx(p), down = ddy(p);
    float3 fromDown = cross(down, n), fromAcross = cross(n, across);
    float3 right = fromDown * dx.x + fromAcross * dy.x;
    float3 below = fromDown * dx.y + fromAcross * dy.y;
    float size = max(dot(right, right), dot(below, below));
    if (!(size > 0.0))
    {
        return float4(n, 1.0);   // mesh bez UV
    }
    float3 map = (normalMap.SampleGrad(filtered, uv, dx, dy).rgb * 255.0 - 128.0) / 127.0;
    float smoothness = length(map);
    if (u[37].x != 0.0)
    {
        float3 second = (normalMap.SampleGrad(filtered, uv * u[37].x + u[37].yz, dx * u[37].x, dy * u[37].x).rgb * 255.0 - 128.0) / 127.0;
        smoothness *= length(second);
        map = float3(map.xy + second.xy, map.z * second.z);   // rovna vrstva nemeni nic
    }
    // slabsi mapa ma i mensi rozptyl normal; 0.008 = zaokrouhleni v texture
    float even = clamp(1.0 - (1.0 - min(smoothness + 0.008, 1.0)) * u[1].w * u[1].w, 0.02, 1.0);
    map.xy *= u[1].w * (dot(across, fromDown) < 0.0 ? -1.0 : 1.0) / sqrt(size);
    float3 turned = right * map.x - below * map.y + n * map.z;
    float len = length(turned);
    return float4(len > 0.0 ? turned / len : n, even);
}

// UV mista, ktere je v bode p povrchu opravdu videt, kdyz ma povrch hloubku
// (Material::parallaxDepth): paprsek od kamery pokracuje pod povrch, dokud
// nenarazi na vysku z alfy normalove mapy. n = normala povrchu.
float2 parallax(float3 n, float3 p, float2 uv, float2 dx, float2 dy)
{
    float3 across = ddx(p), down = ddy(p);
    float3 look = u[37].w > 0.0 ? normalize(p) : float3(0.0, 0.0, -1.0);   // bez perspektivy jsou paprsky rovnobezne
    float facing = -dot(look, n);
    // kudy a jak rychle na povrchu roste u a v (jako v bumped)
    float3 fromDown = cross(down, n), fromAcross = cross(n, across);
    float area = dot(across, fromDown);
    if (facing <= 0.0 || area == 0.0)
    {
        return uv;
    }
    float3 alongU = (fromDown * dx.x + fromAcross * dy.x) / area;
    float3 alongV = (fromDown * dx.y + fromAcross * dy.y) / area;
    float widths = length(alongU);   // kolik sirek textury je na jednotku sveta
    if (!(widths > 0.0))
    {
        return uv;   // mesh bez UV
    }
    float depth = abs(u[37].w) / widths;   // v jednotkach sveta
    float pixelSize = sqrt(min(dot(across, across), dot(down, down)));
    depth *= saturate(depth / pixelSize - 1.0);   // pod pixel plynule mizi
    if (depth <= 0.0)
    {
        return uv;
    }
    // kam az paprsek dojde, nez klesne o celou hloubku; pod ostrym uhlem min, jinak se vzor roztece
    float3 slide = (look + n * facing) * (depth / max(facing, 0.25));
    float2 reach = float2(dot(alongU, slide), dot(alongV, slide));

    // uroven textury podle kratsi strany pixelu; SampleGrad by v kazdem kroku cetl az 16krat
    float2 size;
    normalMap.GetDimensions(size.x, size.y);
    float2 texelsX = dx * size, texelsY = dy * size;
    float level = 0.5 * log2(max(min(dot(texelsX, texelsX), dot(texelsY, texelsY)), 1.0));

    int steps = int(lerp(24.0, 8.0, facing));
    float before = 0.0;   // jak hluboko je paprsek v predchozim kroku
    float gapBefore = 1.0 - normalMap.SampleLevel(filtered, uv, level).a;   // a jak daleko pod nim je povrch
    for (int i = 1; i <= steps; ++i)
    {
        float ray = float(i) / float(steps);
        float gap = 1.0 - normalMap.SampleLevel(filtered, uv + reach * ray, level).a - ray;
        if (gap <= 0.0)
        {
            // mezi dvema kroky je povrch temer rovny
            float part = gapBefore > 0.0 ? gapBefore / (gapBefore - gap) : 0.0;
            return uv + reach * lerp(before, ray, part);
        }
        before = ray;
        gapBefore = gap;
    }
    return uv + reach;
}

// Nerovnost odrazi nejvys tolikrat vic svetla nez povrch pod ni: na strane
// odvracene od svetla se tak nic nerozsviti a prechod do stinu je plynuly. Rovna
// mapa nemeni nic.
static const float kEdgeOn = 8.0;

// Odlesk (Material::specular): kolik ze svetla na povrchu miri do kamery
// (Blinn-Phong, ktery s ostrosti neprida energii, a Fresnel podle Schlicka).
// relief = normala s nerovnostmi, n = normala povrchu, toLight a toEye
// jednotkove, vse v tomtez prostoru. Z rubu odlesk neni.
float glint(float3 relief, float3 n, float3 toLight, float3 toEye, float power)
{
    float3 middle = toLight + toEye;
    middle /= max(length(middle), 0.0001);
    float grazing = 1.0 - saturate(dot(toEye, middle));
    float mirror = u[33].x + (1.0 - u[33].x) * grazing * grazing * grazing * grazing * grazing;
    float peak = pow(max(dot(relief, middle), 0.0001), power) * (power + 8.0) / 8.0;
    return mirror * peak * saturate(kEdgeOn * dot(n, toEye));
}

// Odlesk gleam (0..1 a vic) pres hotovou barvu povrchu c. Pri michani ho alfa
// zeslabi s povrchem: kde vrstva terenu konci, nesmi se lesknout.
int4 gleaming(int4 c, float3 gleam)
{
    if (u[33].x == 0.0)
    {
        return c;
    }
    return int4(int3(min(float3(c.rgb) + gleam * 255.0, 255.0)), c.a);
}

// Soucet bodovych svetel v bode p s jednotkovou normalou povrchu n; relief =
// taz normala s nerovnostmi (prostor kamery). K odlesku gleam pricte jejich.
float3 pointLight(float3 p, float3 n, float3 relief, float power, inout float3 gleam)
{
    float3 sum = float3(0.0, 0.0, 0.0);
    // vsechno ve svete
    p = float3(dot(u[30].xyz, p) + u[30].w, dot(u[31].xyz, p) + u[31].w, dot(u[32].xyz, p) + u[32].w);
    n = float3(dot(u[30].xyz, n), dot(u[31].xyz, n), dot(u[32].xyz, n));
    if (u[1].w != 0.0 || u[33].x != 0.0)
    {
        relief = float3(dot(u[30].xyz, relief), dot(u[31].xyz, relief), dot(u[32].xyz, relief));
    }
    float3 toEye = float3(0.0, 0.0, 0.0);
    if (u[33].x != 0.0)
    {
        toEye = normalize(float3(u[30].w, u[31].w, u[32].w) - p);
    }
    for (int i = 0; i < int(u[29].x); ++i)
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
        if (u[1].w != 0.0)
        {
            facing = min(max(-dot(away, relief), 0.0), kEdgeOn * facing);
        }
        float s2 = distance2 / (at.w * at.w);
        float level = (1.0 - s2) * (1.0 - s2) / (1.0 + 12.0 * s2) * facing / sqrt(distance2);   // PointLight::falloff
        if (color.w >= 0.0)
        {
            // posun po normale, at plocha nestini sama sebe
            float4 look = pointLights[i].look;
            float3 q = away + n * (5.0 * look.z * sqrt(distance2) / u[29].y);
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
float3 shaded(float3 full, float sun, float3 p, float3 n, float4 relief, out float3 gleam)
{
    gleam = float3(0.0, 0.0, 0.0);
    float reaching = lightReaching(p, n);
    float3 light = reaching >= 1.0 ? full : lerp(min(u[10].rgb, 1.0), full, reaching);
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
    // osvetleni: plocha normala, hladka (kSmooth), nebo s nerovnostmi z mapy
    float3 n = v.normal, full = v.intensity;
    float sun = 0.0;
    if (id == kSmooth || u[1].w != 0.0 || u[33].x != 0.0)
    {
        float len = length(n);
        n = len > 0.0 ? n / len : float3(0.0, 0.0, 0.0);
        full = lambert(n);
        sun = saturate(dot(n, u[1].xyz));
    }
    float4 relief = float4(n, 1.0);
    if (u[37].w != 0.0)
    {
        v.uv = parallax(n, v.view, v.uv, dx, dy);
    }
    if (u[1].w != 0.0)
    {
        relief = bumped(n, v.view, v.uv, dx, dy);
        sun = min(saturate(dot(relief.xyz, u[1].xyz)), max(kEdgeOn * dot(n, u[1].xyz), 0.0));
        full = min(u[10].rgb + sun * u[9].rgb, 1.0);
    }
    float3 gleam;
    if (id == kLambert || id == kSmooth)
    {
        int4 lit = int4(int3(v.color.rgb * shaded(full, sun, v.view, n, relief, gleam)), base.a);
        return gleaming(lit, gleam);
    }
    if (u[5].z == 0.0)
    {
        if (id != kTexturedLit && id != kTexturedLitColored)
        {
            return base;
        }
        int4 lit = int4(int3(v.color.rgb * shaded(full, sun, v.view, n, relief, gleam)), base.a);
        if (id == kTexturedLitColored)
        {
            return gleaming(tinted(lit, v.tint), gleam);
        }
        return gleaming(lit, gleam);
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
        int3 lit = (texel.rgb * int3(shaded(full, sun, v.view, n, relief, gleam) * 256.0)) >> 8;
        lit = (lit * (int3(u[6].rgb) + 1)) >> 8;
        if (id == kTexturedLit)
        {
            return gleaming(int4(lit, 255), gleam);
        }
        return gleaming(tinted(int4(lit, texel.a), v.tint), gleam);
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

// Prah alfy pro prolozenou texturu: tesne nad zadanou urovni (na kraji opakovane
// textury se primicha protejsi), ale uplne nepruhledny bod projde vzdy.
float alphaCut()
{
    return min((u[4].z + 2.05) / 255.0, 0.998);
}

// Alfa test s vic vzorky na pixel: tvar z textury (uroven 0) se rozhodne v miste
// kazdeho vzorku zvlast (prah alphaCut), okraj listu je pak vyhlazeny jako hrana trojuhelniku.
uint alphaCoverage(Varyings v)
{
    uint mask = 0;
    for (int i = 0; i < samples(); ++i)
    {
        if (image.SampleLevel(level0, EvaluateAttributeAtSample(v.uv, i), 0.0).a > alphaCut())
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

// hloubka toho, co uz je nakreslene
float depthBehind(int2 at)
{
#ifdef DEPTH_SAMPLES
    return sceneDepth.Load(at, 0);
#else
    return sceneDepth.Load(int3(at, 0));
#endif
}

// Kolik z pruhledneho povrchu zbude: bliz nez u[34].x pred tim, co je za nim,
// mizi k nule. Vzdalenost obou bodu se pocita z hloubky stejne.
float softEdge(float4 position)
{
    float behind = depthBehind(int2(position.xy));
    float2 ndc = 2.0 * float2(behind, position.z) - 1.0;
    float2 away = u[34].z / (ndc + u[34].y);
    return saturate((away.x - away.y) / u[34].x);
}

// Ztraceni u kamery (Material::nearFadeStart): kolik z povrchu zbude, 0 az 1.
float nearFade(float3 view)
{
    return saturate((length(view) - u[33].w) / (abs(u[34].w) - u[33].w));
}

// Ktere vzorky pixelu z nepruhledneho povrchu zbudou, kdyz ho ma zbyt amount:
// kazdy pixel ctverce 4 x 4 ma jiny prah a vzorky pixelu jsou rovnomerne mezi nimi.
uint fadeCoverage(float2 position, float amount)
{
    static const int order[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
    int2 cell = int2(position) % 4;
    float threshold = (float(order[cell.x + 4 * cell.y]) + 0.5) / 16.0;
    uint mask = 0;
    for (int i = 0; i < samples(); ++i)
    {
        if (amount > frac(threshold + float(i) / float(samples())))
        {
            mask |= 1u << i;
        }
    }
    return mask;
}

// Zkresleni (Material::distortion): o kolik pixelu posunout obraz za povrchem.
float2 bend(Varyings v)
{
    float len = length(v.normal);
    float3 n = len > 0.0 ? v.normal / len : float3(0.0, 0.0, 0.0);
    float4 relief = bumped(n, v.view, v.uv, ddx(v.uv), ddy(v.uv));
    return (relief.xy - n.xy) * u[35].xy / v.position.w;
}

// Obraz za povrchem posunuty o shift, vaha amount 0..1 posun zmensi. Alfa: kde
// posun mizi, prejde povrch do toho, co je pod nim, bez hrany.
float4 distorted(float2 shift, float amount, float4 position)
{
    float2 at = clamp(position.xy + shift * amount, u[36].xy, u[36].zw);
    if (u[35].z != 0.0 && depthBehind(int2(at)) < position.z)
    {
        at = position.xy;   // tam je neco pred povrchem
    }
    float2 size;
    pictureBehind.GetDimensions(size.x, size.y);
    return float4(pictureBehind.SampleLevel(level0, at / size, 0.0).rgb, saturate(8.0 * amount));
}

float4 main(Varyings v, out uint coverage : SV_Coverage) : SV_Target
{
    coverage = ~0u;
    if (samples() == 0)
    {
        // Mapa stinu: jen hloubka. Drobne listi je mensi nez jeji texel, nejblizsi
        // bod textury by se s kazdym posunem trefil jinam a stin by blikal.
        if (u[4].z != 0.0 && u[5].z != 0.0 && image.Sample(filtered, v.uv).a < u[4].z / 320.0)
        {
            discard;
        }
        if (u[9].x < 1.0 && sieveOpen(v.position.xy, u[9].x, v.intensity.x))
        {
            discard;
        }
        return 0.0;
    }
    pixel = v.position.xy;
    float2 shift = float2(0.0, 0.0);
    if (u[35].x != 0.0)
    {
        shift = bend(v);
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
        else if (float(nearestTexel(v.uv).a) < u[4].z)
        {
            discard;   // AlphaTested.h
        }
    }
    if (u[7].w > 0.0)
    {
        int weight = int(fogAmount(v.position) * 256.0 + 0.5);
        c.rgb = (c.rgb * (256 - weight) + int3(u[7].rgb) * weight) >> 8;
    }
    float4 color = float4(c) / 255.0;
    if (u[34].x > 0.0)
    {
        color.a *= softEdge(v.position);
    }
    if (u[34].w != 0.0)
    {
        float amount = nearFade(v.view);
        if (u[34].w < 0.0)
        {
            color.a *= amount;
        }
        else
        {
            coverage &= fadeCoverage(v.position.xy, amount);
        }
        if (amount <= 0.0 || coverage == 0)
        {
            discard;
        }
    }
    if (u[35].x != 0.0)
    {
        color = distorted(shift, color.a, v.position);
    }
    return color;
}
