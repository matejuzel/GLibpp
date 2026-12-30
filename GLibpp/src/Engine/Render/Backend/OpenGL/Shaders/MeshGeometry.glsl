// Vrcholy meshe: spolecne pro kresleni a pocitani trojuhelniku. Za timhle
// souborem musi nasledovat VertexProgram.glsl.

// matice po radcich, barva 0..255
struct Instance
{
    vec4 mvp[4];
    vec4 modelView[4];
    vec4 color;
};

layout(std430, binding = 0) readonly buffer Positions
{
    vec4 positions[];
};

layout(std430, binding = 1) readonly buffer Indices
{
    uint indices[];
};

layout(std430, binding = 4) readonly buffer Instances
{
    Instance instances[];
};

// vlastni hodnoty vrcholu, u[33].z cisel na vrchol (MeshData::custom)
layout(std430, binding = 7) readonly buffer Custom
{
    float customs[];
};

struct Vertex
{
    vec4 clip;
    vec3 view;
    float opacity;   // nasobi alfu (TexturedLitColored), 1 = beze zmeny
};

vec4 transform(vec4 m[4], vec4 p)
{
    return vec4(dot(m[0], p), dot(m[1], p), dot(m[2], p), dot(m[3], p));
}

// i-ta ctverice Block vertex shaderu materialu (Assets/VertexShader.h)
vec4 block(int i)
{
    return u[11 + i];
}

Vertex transformed(vec4 p, uint instance)
{
    Vertex v;
    v.clip = transform(instances[instance].mvp, p);
    vec4 view = transform(instances[instance].modelView, p);
    v.opacity = 1.0;
    v.view = view.w != 1.0 ? view.xyz / view.w : view.xyz;
    return v;
}

// poloha vrcholu podle vertex shaderu materialu (VertexProgram.glsl)
Vertex vertexPosition(vec4 p, vec4 custom, uint instance);

vec4 customAt(uint vertex)
{
    int count = int(u[33].z);
    vec4 custom = vec4(0.0);
    uint first = vertex * uint(count);
    // po slozkach: promenny index do vektoru zpomali cely shader (AMD)
    if (count > 0)
    {
        custom.x = customs[first];
    }
    if (count > 1)
    {
        custom.y = customs[first + 1u];
    }
    if (count > 2)
    {
        custom.z = customs[first + 2u];
    }
    if (count > 3)
    {
        custom.w = customs[first + 3u];
    }
    return custom;
}

Vertex vertexAt(uint instance, uint corner)
{
    uint vertex = indices[corner];
    return vertexPosition(positions[vertex], customAt(vertex), instance);
}
