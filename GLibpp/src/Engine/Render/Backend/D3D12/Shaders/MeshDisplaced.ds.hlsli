// Vrchol vznikly delenim: posune se podle mapy vysek a dostane normalu posunuteho povrchu.
#include "MeshDisplaced.hlsli"

Texture2D<float4> heights : register(t14);   // vyska v alfe, 0.5 = puvodni povrch
Texture2D<float4> survey : register(t15);    // namereny povrch: normala v rgb, vyska v alfe
SamplerState repeated : register(s2);
SamplerState held : register(s3);            // za okrajem krajni hodnota

// Vyska v miste p: mapa promitnuta ze tri stran, podle toho, kam povrch miri.
float heightAt(float3 p, float3 sides, float level)
{
    float3 at = p * u[38].y;
    return sides.x * heights.SampleLevel(repeated, at.zy, level).a
        + sides.y * heights.SampleLevel(repeated, at.xz, level).a
        + sides.z * heights.SampleLevel(repeated, at.xy, level).a;
}

// Bod mapy namereneho povrchu.
float4 surveyedAt(float3 p, float level)
{
    float2 at = (p.xz - u[40].xy) * u[40].zw;
    return survey.SampleLevel(held, at, level);
}

[domain("tri")]
Varyings main(Division d, float3 at : SV_DomainLocation, const OutputPatch<Corner, 3> corners)
{
    // na spolecne hrane je jedna vaha nula a zbyle dva scitance maji sousede prohozene: soucet je stejny
    precise float3 p = corners[0].position * at.x + corners[1].position * at.y + corners[2].position * at.z;
    precise float3 push = corners[0].push * at.x + corners[1].push * at.y + corners[2].push * at.z;
    uint instance = corners[0].instance;

    Varyings v;
    v.color = corners[0].color;
    v.intensity = corners[0].intensity;
    v.normal = corners[0].normal * at.x + corners[1].normal * at.y + corners[2].normal * at.z;
    v.uv = corners[0].uv * at.x + corners[1].uv * at.y + corners[2].uv * at.z;
    v.tint = corners[0].tint * at.x + corners[1].tint * at.y + corners[2].tint * at.z;

    float4 rows[4] = instances[instance].modelView;
    float4 custom = float4(push, 0.0);
    float distance = viewerDistance(vertexPosition(float4(p, 1.0), custom, instance).view);
    float shown = fading(distance);
    float scale = length(float3(rows[0].x, rows[1].x, rows[2].x));
    float step = partLength(distance) / max(scale, 1e-6);   // v jednotkach meshe
    float3 original = p;   // mapu reliefu urcuje misto na puvodnim povrchu
    float width;
    float height;
    if (shown > 0.0 && measures())
    {
        survey.GetDimensions(width, height);
        float level = max(log2(step * u[40].z * width), 0.0);   // mapa stejne hruba jako deleni
        float4 surveyed = surveyedAt(original, level);
        float3 up = surveyed.rgb * 2.0 - 1.0;
        if (samples() != 0 && dot(up, up) > 0.1)
        {
            float3 measured = float3(dot(rows[0].xyz, up), dot(rows[1].xyz, up), dot(rows[2].xyz, up));
            float3 drawn = v.normal / max(length(v.normal), 1e-6);
            v.normal = normalize(lerp(drawn, normalize(measured), shown));
            v.intensity = lambert(v.normal);
        }
        p.y += u[41].x * shown * (surveyed.a - 0.5);
    }
    float amount = u[38].x * shown;
    if (amount > 0.0 && any(push))
    {
        float3 sides = push * push;
        sides *= sides;
        sides /= max(sides.x + sides.y + sides.z, 1e-30);

        heights.GetDimensions(width, height);
        float level = max(log2(step * u[38].y * width), 0.0);   // mapa stejne hruba jako deleni
        float here = heightAt(original, sides, level);
        if (samples() != 0)
        {
            // Povrch p + push * amount * (h - 0.5) se naklani proti sklonu vysky.
            float3 slope = float3(
                heightAt(original + float3(step, 0.0, 0.0), sides, level),
                heightAt(original + float3(0.0, step, 0.0), sides, level),
                heightAt(original + float3(0.0, 0.0, step), sides, level)) - here;
            slope *= amount * length(push) / step;
            float3 tilt = float3(dot(rows[0].xyz, slope), dot(rows[1].xyz, slope), dot(rows[2].xyz, slope)) / max(scale, 1e-6);
            float3 n = v.normal / max(length(v.normal), 1e-6);   // zborceny trojuhelnik normalu nema
            v.normal = normalize(n - (tilt - n * dot(n, tilt)));
            v.intensity = lambert(v.normal);
        }
        p += push * (amount * (here - 0.5));
    }

    Vertex placed = vertexPosition(float4(p, 1.0), custom, instance);
    v.view = placed.view;
    float4 clip = placed.clip;
    clip.xy = clip.xy * u[0].xy + clip.w * u[0].zw;
    clip.z = 0.5 * (clip.z + clip.w);   // jako MeshVertex.hlsli
    v.position = clip;
    return v;
}
