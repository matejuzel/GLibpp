#pragma once

#include "FragmentShaderId.h"
#include "VertexProgram.h"

#include <string>

namespace GLibpp::Render {

    // Shadery backendu OpenGL (GLSL 4.60). Prepis spolecnych shaderu z
    // Backend/Common/Shaders a mlhy z Fog.h - pri zmene tam se musi zmenit i
    // tady; shodu s DIB hlida test_opengl.cpp.
    //
    // Jeden program umi vsechny shadery materialu a mlhu; vybira uniform, ktery
    // je pro cele kresleni stejny, takze vetveni nic nestoji.
    //
    // Vrcholy se ctou z bufferu podle gl_VertexID, bez vertex array: kazdy roh
    // vidi cely trojuhelnik, takze plocha normala i osvetleni vyjdou jednou na
    // trojuhelnik jako v ShaderLambert::setup, bez derivaci a geometry shaderu.

    // u: 0 viewport -> target (meritko xy, posun zw), 1 smer ke svetlu + ambient,
    // 2 invFalloff, cameraLevel, cameraExp, groundBend, 3 rise0, riseDX, riseDY,
    // 4 x = shader, y = drateny model, w = mesh ma normaly,
    // 5 xy = 1 / rozmer viewportu, z = je textura,
    // 6 ladici odstin 0..255, 7 barva mlhy 0..255 + hustota,
    // 8 paprsek pixelu (rayX0, rayDX, rayY0, rayDY),
    // 9 az 11 Block vertex shaderu (Assets::VertexBlock).
    inline constexpr int kVertexBlockRowGL = 9;
    inline constexpr int kMeshUniformCountGL = 12;
    static_assert(sizeof(Assets::VertexBlock) == (kMeshUniformCountGL - kVertexBlockRowGL) * 4 * sizeof(float));

    // cisla shaderu v kMeshCommonGL
    static_assert(int(Assets::FragmentShaderId::Solid) == 0 && int(Assets::FragmentShaderId::Lambert) == 1
        && int(Assets::FragmentShaderId::UvDebug) == 2 && int(Assets::FragmentShaderId::Textured) == 3
        && int(Assets::FragmentShaderId::TexturedBilinear) == 4 && int(Assets::FragmentShaderId::TexturedAniso) == 5
        && int(Assets::FragmentShaderId::TexturedLit) == 6 && int(Assets::FragmentShaderId::SmoothLambert) == 7
        && int(Assets::FragmentShaderId::Count) == 8, "novy shader: doplnit do GLSL");

    // zacatek vsech shaderu meshe
    inline constexpr const char* kMeshCommonGL = R"glsl(#version 460 core
layout(location = 0) uniform vec4 u[12];

const int kLambert = 1, kUvDebug = 2, kTextured = 3, kBilinear = 4, kAniso = 5, kTexturedLit = 6, kSmooth = 7;
int shaderId() { return int(u[4].x); }

float lambert(vec3 n) { return u[1].w + clamp(dot(n, u[1].xyz), 0.0, 1.0) * (1.0 - u[1].w); }
)glsl";

    // vrcholy meshe: vertex shader a pocitani trojuhelniku
    inline constexpr const char* kMeshGeometryGL = R"glsl(
struct Instance { vec4 mvp[4]; vec4 modelView[4]; vec4 color; };   // matice po radcich, barva 0..255

layout(std430, binding = 0) readonly buffer Positions { vec4 positions[]; };
layout(std430, binding = 1) readonly buffer Indices { uint indices[]; };
layout(std430, binding = 4) readonly buffer Instances { Instance instances[]; };

struct Vertex { vec4 clip; vec3 view; };

vec4 transform(vec4 m[4], vec4 p) { return vec4(dot(m[0], p), dot(m[1], p), dot(m[2], p), dot(m[3], p)); }

// pro vertex shader materialu (Assets/VertexShader.h); ten nasleduje
vec4 block(int i) { return u[9 + i]; }

Vertex transformed(vec4 p, uint instance)
{
    Vertex v;
    v.clip = transform(instances[instance].mvp, p);
    vec4 view = transform(instances[instance].modelView, p);
    v.view = view.w != 1.0 ? view.xyz / view.w : view.xyz;
    return v;
}
)glsl";

    // za vertex shaderem materialu (Vertex vertexPosition(vec4 p, uint instance))
    inline constexpr const char* kMeshVertexAtGL = R"glsl(
Vertex vertexAt(uint instance, uint corner) { return vertexPosition(positions[indices[corner]], instance); }
)glsl";

    // spolecny zacatek vertex shaderu meshe a pocitani trojuhelniku; shader musi mit kGlsl
    inline std::string meshGeometrySourceGL(const Assets::VertexProgram& shader)
    {
        return std::string(kMeshCommonGL) + kMeshGeometryGL + shader.glsl + kMeshVertexAtGL;
    }

    inline constexpr const char* kMeshVertexShaderGL = R"glsl(
layout(std430, binding = 2) readonly buffer Uvs { vec2 uvs[]; };
layout(std430, binding = 3) readonly buffer Normals { float normals[]; };

flat out vec4 vColor;
flat out float vIntensity;   // ploche osvetleni
out vec3 vNormal;            // jen SmoothLambert; delka neni jednotkova
out vec2 vUv;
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

bool inside(vec4 c) { return all(lessThanEqual(abs(c.xyz), vec3(c.w))); }

void main()
{
    uint id = uint(gl_VertexID);
    uint first = id - id % 3u;
    uint instance = uint(gl_InstanceID);
    Vertex a = vertexAt(instance, first), b = vertexAt(instance, first + 1u), c = vertexAt(instance, first + 2u);

    vec3 n = cross(b.view - a.view, c.view - a.view);
    float len = length(n);
    if (len > 0.00001) n /= len;

    vColor = instances[gl_InstanceID].color;
    vIntensity = lambert(n);
    vUv = uvs[indices[id]];
    vNormal = n;
    if (shaderId() == kSmooth && u[4].w != 0.0) {
        vec3 own = normalAt(id);
        if (own != vec3(0.0)) vNormal = own;
    }

    // jedno misto v kodu pro vsechny rohy: sousedni trojuhelniky dostanou
    // tentyz vrchol na bit a nevznikne prasklina
    vec4 clip = vertexAt(instance, id).clip;
    clip.xy = clip.xy * u[0].xy + clip.w * u[0].zw;
    // co se kreslit nema, jde cele za far rovinu; drat trcici ze zaberu se
    // nekresli vubec (jako DIB)
    if (outside(a.clip, b.clip, c.clip)
        || (u[4].y != 0.0 && !(inside(a.clip) && inside(b.clip) && inside(c.clip))))
        clip = vec4(0.0, 0.0, 2.0, 1.0);
    gl_Position = clip;
}
)glsl";

    // Barvy se pocitaji v celych urovnich 0..255 jako na DIB. Rozdil je jen ve
    // filtraci: misto RIP-map vybira uroven a vzorkuje sama karta.
    inline constexpr const char* kMeshFragmentShaderGL = R"glsl(
layout(binding = 0) uniform sampler2D image;

flat in vec4 vColor;
flat in float vIntensity;
in vec3 vNormal;
in vec2 vUv;
layout(location = 0) out vec4 color;

ivec4 levels(vec4 c) { return ivec4(c * 255.0 + 0.5); }

ivec4 surface()
{
    int id = shaderId();
    ivec4 base = ivec4(vColor);
    if (id == kUvDebug) return ivec4(ivec2(gl_FragCoord.xy * u[5].xy * 255.0) & 255, 0, 255);
    if (id == kLambert) return ivec4(vColor.rgb * vIntensity, base.a);
    if (id == kSmooth) {
        float len = length(vNormal);
        return ivec4(vColor.rgb * lambert(len > 0.0 ? vNormal / len : vec3(0.0)), base.a);
    }
    if (u[5].z == 0.0) return id == kTexturedLit ? ivec4(vColor.rgb * vIntensity, base.a) : base;

    if (id == kTextured) {
        ivec2 size = textureSize(image, 0);
        return levels(texelFetch(image, min(ivec2(fract(vUv) * vec2(size)), size - 1), 0));
    }
    if (id == kBilinear) return levels(textureLod(image, vUv, 0.0));
    if (id == kAniso) return levels(texture(image, vUv));
    if (id == kTexturedLit) {
        ivec3 lit = (levels(texture(image, vUv)).rgb * int(vIntensity * 256.0)) >> 8;
        return ivec4((lit * (ivec3(u[6].rgb) + 1)) >> 8, 255);
    }
    return base;
}

float fogLevel(float level) { return max(level, -60.0); }

// fogAmount (Fog.h)
float fogAmount()
{
    vec2 p = floor(gl_FragCoord.xy);
    vec2 ray = u[8].xz + p * u[8].yw;
    float w = 1.0 / gl_FragCoord.w;
    float ray2 = 1.0 + dot(ray, ray);
    float thickness = u[7].w * w * sqrt(ray2);
    if (u[2].x > 0.0) {
        float rise = w * (u[3].x + dot(p, u[3].yz));
        rise += u[2].w * (w * w * ray2 - rise * rise);
        float pointLevel = fogLevel(u[2].y + rise * u[2].x);
        float stepLevel = pointLevel - fogLevel(u[2].y);
        float pointExp = exp(-pointLevel);
        thickness *= abs(stepLevel) < 0.02 ? 0.5 * (u[2].z + pointExp) : (u[2].z - pointExp) / stepLevel;
    }
    float amount = 1.0 - exp(-thickness);
    return amount > 0.0 ? amount : 0.0;   // NaN = bez mlhy, jako Fog.h
}

void main()
{
    ivec4 c = surface();
    if (u[7].w > 0.0) {
        int weight = int(fogAmount() * 256.0 + 0.5);
        c.rgb = (c.rgb * (256 - weight) + ivec3(u[7].rgb) * weight) >> 8;
    }
    color = vec4(c) / 255.0;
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

    inline constexpr const char* kAxisFragmentShaderGL = R"glsl(#version 460 core
flat in vec4 vColor;
layout(location = 0) out vec4 color;
void main() { color = vColor; }
)glsl";

    // Statistika trojuhelniku: kolik jich neodpadne testem zaberu (outcode a
    // pravidla ve FrameStats.h). Skupina = instance (y) a cast trojuhelniku (x);
    // z = dalsi serie skupin meshe, ktery se do jedne nevejde.
    inline constexpr uint32_t kTrianglesPerGroupGL = 64;
    inline constexpr uint32_t kMaxGroupsGL = 65535;   // tolik zarucuje norma

    inline constexpr const char* kTriangleCountShaderGL = R"glsl(
layout(local_size_x = 64) in;
layout(std430, binding = 5) buffer Counter { uint drawn; };

// clipOutcode (ClipTriangle.h)
uint outcode(vec4 c)
{
    uint o = c.w > 1e-5 && c.w <= 1e30 ? 0u : 64u;
    for (int i = 0; i < 3; ++i) {
        if (!(c[i] >= -c.w)) o |= 1u << (2 * i);
        if (!(c[i] <= c.w)) o |= 2u << (2 * i);
    }
    return o;
}

void main()
{
    uint first = 3u * (gl_GlobalInvocationID.x + gl_WorkGroupID.z * 65535u * 64u);
    if (first >= uint(indices.length())) return;
    uint instance = gl_WorkGroupID.y;
    uint a = outcode(vertexAt(instance, first).clip);
    uint b = outcode(vertexAt(instance, first + 1u).clip);
    uint c = outcode(vertexAt(instance, first + 2u).clip);
    if ((a & b & c) == 0u && (u[4].y == 0.0 || (a | b | c) == 0u)) atomicAdd(drawn, 1u);
}
)glsl";

    // jeden trojuhelnik pres cely target
    inline constexpr const char* kFullscreenVertexShaderGL = R"glsl(#version 460 core
void main() { gl_Position = vec4(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0, 0.0, 1.0); }
)glsl";

    // convertDepthToGrayScalar (DepthToGray.h); karta uklada hloubku 0..1 misto
    // NDC -1..1, takze (1 - z) / 2 je tady 1 - hloubka
    inline constexpr const char* kDepthGrayFragmentShaderGL = R"glsl(#version 460 core
layout(binding = 0) uniform sampler2D depth;
layout(location = 0) out vec4 color;
void main()
{
    float t = clamp(1.0 - texelFetch(depth, ivec2(gl_FragCoord.xy), 0).r, 0.0, 1.0);
    color = vec4(vec3(floor(sqrt(sqrt(t)) * 255.0)) / 255.0, 1.0);
}
)glsl";

}
