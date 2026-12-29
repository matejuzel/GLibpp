// Vertex shader meshe. Vrcholy cte z bufferu podle SV_VertexID: kazdy roh vidi
// cely trojuhelnik, takze plocha normala i osvetleni vyjdou jednou na
// trojuhelnik jako na DIB. Polohu vrcholu dodava vertex shader materialu -
// funkce vertexPosition v souboru, ktery GlibShader.ps1 vlozi za tenhle.
#include "MeshCommon.hlsli"

struct Instance { float4 mvp[4]; float4 modelView[4]; float4 color; };   // matice po radcich, barva 0..255

StructuredBuffer<float4> positions : register(t0);
StructuredBuffer<uint> indices : register(t1);
StructuredBuffer<float2> uvs : register(t2);
StructuredBuffer<float> normals : register(t3);
StructuredBuffer<Instance> instances : register(t4);

struct Vertex { float4 clip; float3 view; };

float4 transform(float4 m[4], float4 p) { return float4(dot(m[0], p), dot(m[1], p), dot(m[2], p), dot(m[3], p)); }

// i-ta ctverice Block vertex shaderu materialu (Assets/VertexShader.h)
float4 block(int i) { return u[9 + i]; }

Vertex transformed(float4 p, uint instance)
{
    Vertex v;
    v.clip = transform(instances[instance].mvp, p);
    float4 view = transform(instances[instance].modelView, p);
    v.view = view.w != 1.0 ? view.xyz / view.w : view.xyz;
    return v;
}

// poloha vrcholu podle vertex shaderu materialu
Vertex vertexPosition(float4 p, uint instance);

Vertex vertexAt(uint instance, uint corner) { return vertexPosition(positions[indices[corner]], instance); }

// transformNormal (VertexShader.h): matice kofaktoru; nulova = vrchol normalu nema
float3 normalAt(uint instance, uint corner)
{
    uint i = 3 * indices[corner];
    float3 n = float3(normals[i], normals[i + 1], normals[i + 2]);
    float3 a = instances[instance].modelView[0].xyz;
    float3 b = instances[instance].modelView[1].xyz;
    float3 c = instances[instance].modelView[2].xyz;
    n = float3(dot(cross(b, c), n), dot(cross(c, a), n), dot(cross(a, b), n));
    float length2 = dot(n, n);
    return length2 > 0.0 ? n / sqrt(length2) : float3(0.0, 0.0, 0.0);
}

// cely trojuhelnik za jednou bocni rovinou zaberu (jako outcode v DIB); jinak by
// se pri viewportu mensim nez target ukazal vedle nej
bool outside(float4 a, float4 b, float4 c)
{
    return (a.x < -a.w && b.x < -b.w && c.x < -c.w) || (a.x > a.w && b.x > b.w && c.x > c.w)
        || (a.y < -a.w && b.y < -b.w && c.y < -c.w) || (a.y > a.w && b.y > b.w && c.y > c.w);
}

bool inside(float4 c) { return all(abs(c.xyz) <= c.w); }

[RootSignature(MESH_ROOT)]
Varyings main(uint id : SV_VertexID, uint instance : SV_InstanceID)
{
    uint first = id - id % 3;
    Vertex a = vertexAt(instance, first), b = vertexAt(instance, first + 1), c = vertexAt(instance, first + 2);

    float3 n = cross(b.view - a.view, c.view - a.view);
    float len = length(n);
    if (len > 0.00001) n /= len;

    Varyings v;
    v.color = instances[instance].color;
    v.intensity = lambert(n);
    v.uv = uvs[indices[id]];
    v.normal = n;
    if (shaderId() == kSmooth && u[4].w != 0.0)
    {
        float3 own = normalAt(instance, id);
        if (any(own != 0.0)) v.normal = own;
    }

    // jedno misto v kodu pro vsechny rohy: sousedni trojuhelniky dostanou
    // tentyz vrchol na bit a nevznikne prasklina
    float4 clip = vertexAt(instance, id).clip;
    clip.xy = clip.xy * u[0].xy + clip.w * u[0].zw;
    clip.z = 0.5 * (clip.z + clip.w);   // projekce enginu ma hloubku -1..1, Direct3D 0..1
    // co se kreslit nema, jde cele za far rovinu; drat trcici ze zaberu se
    // nekresli vubec (jako DIB)
    if (outside(a.clip, b.clip, c.clip)
        || (u[4].y != 0.0 && !(inside(a.clip) && inside(b.clip) && inside(c.clip))))
        clip = float4(0.0, 0.0, 2.0, 1.0);
    v.position = clip;
    return v;
}
