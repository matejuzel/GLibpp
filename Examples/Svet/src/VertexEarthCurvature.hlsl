// Zakriveni Zeme, tyz vypocet jako position ve VertexEarthCurvature.h.
// block(0) = bend a smer nahoru ve view space, block(1) = smer nahoru v clip space,
// block(2) = odkud se meri vzdalenost.
Vertex vertexPosition(float4 p, float4 custom, uint instance)
{
    Vertex v = transformed(p, instance);
    float3 up = block(0).yzw;
    float3 away = v.view - block(2).xyz;
    float height = dot(away, up);
    float drop = block(0).x * (dot(away, away) - height * height);
    v.view -= up * drop;
    v.clip -= block(1) * drop;
    return v;
}
