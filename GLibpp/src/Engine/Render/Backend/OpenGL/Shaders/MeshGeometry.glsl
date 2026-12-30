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

struct Vertex
{
    vec4 clip;
    vec3 view;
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
    v.view = view.w != 1.0 ? view.xyz / view.w : view.xyz;
    return v;
}

// poloha vrcholu podle vertex shaderu materialu (VertexProgram.glsl)
Vertex vertexPosition(vec4 p, uint instance);

Vertex vertexAt(uint instance, uint corner)
{
    return vertexPosition(positions[indices[corner]], instance);
}
