// Castice, tyz vypocet jako position ve VertexParticles.h (tam je popis).
// custom = roh obdelniku v metrech, faze zivota, nahodne cislo castice.
// block(0) = cas v zivotech, delka zivota, meritka projekce x a y; block(1) =
// rychlost a jeji nahodna cast; block(2) = zrychleni nahoru, rust, otaceni, dohled.
Vertex vertexPosition(float4 p, float4 custom, uint instance)
{
    float age = frac(block(0).x + custom.z);
    float seconds = age * block(0).y;
    float3 random = 2.0 * frac(custom.w * float3(113.1, 271.7, 419.3)) - 1.0;
    float3 velocity = block(1).xyz + random * block(1).w * float3(1.0, 0.4, 1.0);
    p.xyz += velocity * seconds;
    p.y += 0.5 * block(2).x * seconds * seconds;

    Vertex v = transformed(p, instance);
    float distance = -v.view.z;
    float size = length(custom.xy);
    v.opacity = saturate(age * 4.0) * saturate((1.0 - age) * 2.0)
        * saturate((distance - 0.4) / (1.0 + size)) * saturate((block(2).w - distance) / (0.3 * block(2).w));

    float angle = random.y * 3.14159 + random.x * block(2).z * seconds;
    float s = sin(angle * step(0.0001, block(2).z));
    float c = cos(angle * step(0.0001, block(2).z));
    float2 corner = float2(custom.x * c - custom.y * s, custom.x * s + custom.y * c) * lerp(1.0, block(2).y, age);
    corner *= step(0.002, v.opacity);   // neviditelna se nekresli
    v.view.xy += corner;
    v.clip.xy += block(0).zw * corner;
    return v;
}
