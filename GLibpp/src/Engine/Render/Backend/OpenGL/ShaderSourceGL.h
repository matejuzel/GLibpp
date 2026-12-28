#pragma once

namespace GLibpp::Render {

    // Shadery backendu OpenGL (GLSL 4.60). Prepis spolecnych shaderu z
    // Backend/Common/Shaders - pri zmene tam se musi zmenit i tady; shodu
    // s DIB hlida test_opengl.cpp.
    //
    // Vrcholy se ctou z bufferu podle gl_VertexID, bez vertex array: kazdy roh
    // vidi cely trojuhelnik, takze plocha normala i osvetleni vyjdou jednou na
    // trojuhelnik jako v ShaderLambert::setup, bez derivaci a geometry shaderu.
    //
    // u: 0-3 mvp a 4-7 model-view po radcich, 8 viewport -> target (meritko xy,
    // posun zw), 9 smer ke svetlu + ambient, 10 barva 0..255, 11 smer nahoru ve
    // view + zakriveni Zeme (bend), 12 smer nahoru v clip space,
    // 13 x = osvetlit, y = drateny model.
    inline constexpr int kMeshUniformCountGL = 14;

    inline constexpr const char* kMeshVertexShaderGL = R"glsl(#version 460 core
layout(std430, binding = 0) readonly buffer Positions { vec4 positions[]; };
layout(std430, binding = 1) readonly buffer Indices { uint indices[]; };
layout(location = 0) uniform vec4 u[14];

flat out vec4 vColor;
invariant gl_Position;

struct Vertex { vec4 clip; vec3 view; };

// VertexTransform + VertexEarthCurvature (bend 0 = beze zmeny)
Vertex vertexAt(uint corner)
{
    vec4 p = positions[indices[corner]];
    Vertex v;
    v.clip = vec4(dot(u[0], p), dot(u[1], p), dot(u[2], p), dot(u[3], p));
    v.view = vec3(dot(u[4], p), dot(u[5], p), dot(u[6], p));
    float w = dot(u[7], p);
    if (w != 1.0) v.view /= w;
    if (u[11].w != 0.0) {
        float height = dot(v.view, u[11].xyz);
        float drop = u[11].w * (dot(v.view, v.view) - height * height);
        v.view -= u[11].xyz * drop;
        v.clip -= u[12] * drop;
    }
    return v;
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

bool inside(vec4 c) { return all(lessThanEqual(abs(c.xyz), vec3(c.w))); }

void main()
{
    uint id = uint(gl_VertexID);
    uint first = id - id % 3u;
    Vertex a = vertexAt(first), b = vertexAt(first + 1u), c = vertexAt(first + 2u);

    float intensity = 1.0;
    if (u[13].x != 0.0) {
        vec3 n = cross(b.view - a.view, c.view - a.view);
        float len = length(n);
        if (len > 0.00001) n /= len;
        intensity = u[9].w + clamp(dot(n, u[9].xyz), 0.0, 1.0) * (1.0 - u[9].w);
    }
    vColor = vec4(floor(u[10].rgb * intensity), u[10].a) / 255.0;

    // jedno misto v kodu pro vsechny rohy: sousedni trojuhelniky dostanou
    // tentyz vrchol na bit a nevznikne prasklina
    vec4 clip = vertexAt(id).clip;
    clip.xy = clip.xy * u[8].xy + clip.w * u[8].zw;
    // co se kreslit nema, jde cele za far rovinu; drat trcici ze zaberu se
    // nekresli vubec (jako DIB)
    if (outside(a.clip, b.clip, c.clip)
        || (u[13].y != 0.0 && !(inside(a.clip) && inside(b.clip) && inside(c.clip))))
        clip = vec4(0.0, 0.0, 2.0, 1.0);
    gl_Position = clip;
}
)glsl";

    // ladici osy: usecky z pocatku, u 0-3 mvp, 4 viewport -> target
    inline constexpr int kAxisUniformCountGL = 5;

    inline constexpr const char* kAxisVertexShaderGL = R"glsl(#version 460 core
layout(location = 0) uniform vec4 u[5];
flat out vec4 vColor;
void main()
{
    vec3 axis = vec3(equal(ivec3(gl_VertexID / 2), ivec3(0, 1, 2)));
    vec4 p = vec4(axis * float(gl_VertexID % 2), 1.0);
    vec4 clip = vec4(dot(u[0], p), dot(u[1], p), dot(u[2], p), dot(u[3], p));
    clip.xy = clip.xy * u[4].xy + clip.w * u[4].zw;
    gl_Position = clip;
    vColor = vec4(axis, 1.0);
}
)glsl";

    inline constexpr const char* kColorFragmentShaderGL = R"glsl(#version 460 core
flat in vec4 vColor;
layout(location = 0) out vec4 color;
void main() { color = vColor; }
)glsl";

}
