#version 460 core
#extension GL_GOOGLE_include_directive : require
#include "MeshCommon.glsl"
#include "MeshGeometry.glsl"
#include "VertexProgram.glsl"   // backend sem da vertex shader materialu

layout(std430, binding = 2) readonly buffer Uvs
{
    vec2 uvs[];
};

layout(std430, binding = 3) readonly buffer Normals
{
    float normals[];
};

// ARGB
layout(std430, binding = 5) readonly buffer Colors
{
    uint colors[];
};

flat out vec4 vColor;
flat out vec3 vIntensity;   // ploche osvetleni
out vec3 vNormal;            // SmoothLambert a normalova mapa hladka (delka neni jednotkova), jinak plocha
out vec2 vUv;
out vec3 vView;              // poloha v prostoru kamery (stiny)
out vec4 vTint;              // barva vrcholu 0..1 (TexturedLitColored)
invariant gl_Position;

// transformNormal (VertexShader.h): matice kofaktoru; nulova = vrchol normalu nema
vec3 normalAt(uint corner)
{
    uint i = 3u * indices[corner];
    vec3 n = vec3(normals[i], normals[i + 1u], normals[i + 2u]);
    vec3 a = instances[gl_InstanceID].modelView[0].xyz;
    vec3 b = instances[gl_InstanceID].modelView[1].xyz;
    vec3 c = instances[gl_InstanceID].modelView[2].xyz;
    n = vec3(dot(cross(b, c), n), dot(cross(c, a), n), dot(cross(a, b), n));
    float length2 = dot(n, n);
    return length2 > 0.0 ? n / sqrt(length2) : vec3(0.0);
}

// cely trojuhelnik za jednou bocni rovinou zaberu (jako outcode v DIB); jinak by
// se pri viewportu mensim nez target ukazal vedle nej
bool outside(vec4 a, vec4 b, vec4 c)
{
    bvec2 low = lessThan(a.xy, vec2(-a.w)), high = greaterThan(a.xy, vec2(a.w));
    low = bvec2(uvec2(low) & uvec2(lessThan(b.xy, vec2(-b.w))) & uvec2(lessThan(c.xy, vec2(-c.w))));
    high = bvec2(uvec2(high) & uvec2(greaterThan(b.xy, vec2(b.w))) & uvec2(greaterThan(c.xy, vec2(c.w))));
    return any(low) || any(high);
}

bool inside(vec4 c)
{
    return all(lessThanEqual(abs(c.xyz), vec3(c.w)));
}

void main()
{
    uint id = uint(gl_VertexID);
    uint first = id - id % 3u;
    uint instance = uint(gl_InstanceID);
    Vertex a = vertexAt(instance, first), b = vertexAt(instance, first + 1u), c = vertexAt(instance, first + 2u);

    vec3 n = cross(b.view - a.view, c.view - a.view);
    float len = length(n);
    if (len > 0.00001)
    {
        n /= len;
    }

    vColor = instances[gl_InstanceID].color;
    vIntensity = lambert(n);
    if (samples() == 0)
    {
        // mapa stinu osvetleni nema: posun sita, pro kazdy obdelnik meshe jiny
        vIntensity = vec3(instances[gl_InstanceID].color.w + float(id / 6u % 9u * 4u));
    }
    vUv = uvs[indices[id]] + vec2(u[3].w, u[6].w);   // posun textury v case
    vNormal = n;
    if ((shaderId() == kSmooth || u[1].w != 0.0 || u[33].x != 0.0) && u[4].w != 0.0)
    {
        vec3 own = normalAt(id);
        if (own != vec3(0.0))
        {
            vNormal = own;
        }
    }

    vView = id == first ? a.view : id == first + 1u ? b.view : c.view;
    vTint = shaderId() == kTexturedLitColored && u[5].w != 0.0 ? unpackUnorm4x8(colors[indices[id]]).bgra : vec4(1.0);

    // jedno misto v kodu pro vsechny rohy: sousedni trojuhelniky dostanou
    // tentyz vrchol na bit a nevznikne prasklina
    Vertex corner = vertexAt(instance, id);
    vTint.a *= corner.opacity;
    vec4 clip = corner.clip;
    clip.xy = clip.xy * u[0].xy + clip.w * u[0].zw;
    // co se kreslit nema, jde cele za far rovinu; drat trcici ze zaberu se
    // nekresli vubec (jako DIB)
    if (outside(a.clip, b.clip, c.clip)
        || (u[4].y != 0.0 && !(inside(a.clip) && inside(b.clip) && inside(c.clip))))
    {
        clip = vec4(0.0, 0.0, 2.0, 1.0);
    }
    gl_Position = clip;
}
