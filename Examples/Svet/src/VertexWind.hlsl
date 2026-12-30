// Vitr, tyz vypocet jako position ve VertexWind.h.
// custom = naklon a houpani v metrech, faze.
// block(0) = smer vetru ve view space a poloha kamery podel nej, block(1) =
// smer v clip space, block(2) = sila a faze poryvu, naklonu a vetvi.
Vertex vertexPosition(float4 p, float4 custom, uint instance)
{
    Vertex v = transformed(p, instance);
    float3 wind = block(0).xyz;
    float along = block(0).w + dot(v.view, wind);
    float place = custom.z;
    float gust = 0.65 + 0.35 * sin(block(2).y - along * 0.05);
    float sway = 0.55 + 0.45 * sin(block(2).z - along * 0.12);
    float branch = 0.5 + 0.5 * sin(block(2).w + place);
    float flutter = 0.5 + 0.5 * sin(block(2).w * 3.0 + place * 4.0);
    float bend = custom.x * sway + custom.y * (branch + 0.3 * flutter);
    float push = block(2).x * gust * clamp(bend, 0.0, 1.6);
    v.view += wind * push;
    v.clip += block(1) * push;
    return v;
}
