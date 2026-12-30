// Vitr ve stromech, tyz vypocet jako position ve VertexWind.h.
// block(0) = smer vetru ve view space a poloha kamery podel nej, block(1) =
// smer v clip space, block(2) = sila a faze poryvu, naklonu a vetvi.
Vertex vertexPosition(float4 p, uint instance)
{
    Vertex v = transformed(p, instance);
    float3 wind = block(0).xyz;
    float along = block(0).w + dot(v.view, wind);
    float height = max(p.y, 0.0);
    float outward = length(p.xz);
    float place = p.x * 0.9 + p.y * 0.5 + p.z * 1.1;
    float gust = 0.65 + 0.35 * sin(block(2).y - along * 0.05);
    float sway = 0.55 + 0.45 * sin(block(2).z - along * 0.12);
    float branch = 0.5 + 0.5 * sin(block(2).w + place);
    float flutter = 0.5 + 0.5 * sin(block(2).w * 3.0 + place * 4.0);
    float bend = height * height * 0.0035 * sway + outward * (0.05 * branch + 0.015 * flutter);
    float push = block(2).x * gust * min(bend, 1.6);
    v.view += wind * push;
    v.clip += block(1) * push;
    return v;
}
