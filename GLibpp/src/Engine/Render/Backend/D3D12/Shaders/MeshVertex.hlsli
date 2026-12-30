// Vertex shader meshe. Vrcholy cte z bufferu podle SV_VertexID: kazdy roh vidi
// cely trojuhelnik, takze plocha normala i osvetleni vyjdou jednou na
// trojuhelnik jako na DIB. Polohu vrcholu dodava vertex shader materialu -
// funkce vertexPosition v souboru, ktery GlibShader.ps1 vlozi za tenhle.
#include "MeshCommon.hlsli"
#include "MeshGeometry.hlsli"

StructuredBuffer<float2> uvs : register(t2);
StructuredBuffer<float> normals : register(t3);
StructuredBuffer<uint> colors : register(t6);   // ARGB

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

bool inside(float4 c)
{
    return all(abs(c.xyz) <= c.w);
}

[RootSignature(MESH_ROOT)]
Varyings main(uint id : SV_VertexID, uint instance : SV_InstanceID)
{
    uint first = id - id % 3;
    Vertex a = vertexAt(instance, first), b = vertexAt(instance, first + 1), c = vertexAt(instance, first + 2);

    float3 n = cross(b.view - a.view, c.view - a.view);
    float len = length(n);
    if (len > 0.00001)
    {
        n /= len;
    }

    Varyings v;
    v.color = instances[instance].color;
    v.intensity = lambert(n);
    if (samples() == 0)
    {
        // mapa stinu osvetleni nema: posun sita, pro kazdy obdelnik meshe jiny
        v.intensity = instances[instance].color.w + float(id / 6 % 9 * 4);
    }
    v.uv = uvs[indices[id]] + float2(u[3].w, u[6].w);   // posun textury v case
    v.normal = n;
    if ((shaderId() == kSmooth || u[1].w != 0.0 || u[33].x != 0.0) && u[4].w != 0.0)
    {
        float3 smoothNormal = normalAt(instance, id);
        if (any(smoothNormal != 0.0))
        {
            v.normal = smoothNormal;
        }
    }

    v.view = id == first ? a.view : id == first + 1 ? b.view : c.view;

    v.tint = float4(1.0, 1.0, 1.0, 1.0);
    if (shaderId() == kTexturedLitColored && u[5].w != 0.0)
    {
        uint c = colors[indices[id]];
        v.tint = float4((c >> 16) & 255u, (c >> 8) & 255u, c & 255u, c >> 24) / 255.0;
    }

    // jedno misto v kodu pro vsechny rohy: sousedni trojuhelniky dostanou
    // tentyz vrchol na bit a nevznikne prasklina
    Vertex own = vertexAt(instance, id);
    v.tint.a *= own.opacity;
    float4 clip = own.clip;
    clip.xy = clip.xy * u[0].xy + clip.w * u[0].zw;
    clip.z = 0.5 * (clip.z + clip.w);   // projekce enginu ma hloubku -1..1, Direct3D 0..1
    // co se kreslit nema, jde cele za far rovinu; drat trcici ze zaberu se
    // nekresli vubec (jako DIB)
    if (outside(a.clip, b.clip, c.clip)
        || (u[4].y != 0.0 && !(inside(a.clip) && inside(b.clip) && inside(c.clip))))
    {
        clip = float4(0.0, 0.0, 2.0, 1.0);
    }
    v.position = clip;
    return v;
}
