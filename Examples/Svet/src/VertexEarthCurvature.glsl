// Zakriveni Zeme, tyz vypocet jako position ve VertexEarthCurvature.h.
// block(0) = bend a smer nahoru ve view space, block(1) = smer nahoru v clip space.
Vertex vertexPosition(vec4 p, vec4 custom, uint instance)
{
    Vertex v = transformed(p, instance);
    vec3 up = block(0).yzw;
    float height = dot(v.view, up);
    float drop = block(0).x * (dot(v.view, v.view) - height * height);
    v.view -= up * drop;
    v.clip -= block(1) * drop;
    return v;
}
