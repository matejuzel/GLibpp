// Vrchol posunuteho povrchu: vsechno jako bezny vertex shader, polohu dopocita domain shader.
// Jako MeshVertex.hlsli: GlibShader.ps1 za nej vlozi vertexPosition materialu, i za .hs a .ds.
#define main meshVertex
#include "MeshVertex.hlsli"
#undef main
#include "MeshDisplaced.hlsli"

[RootSignature(MESH_ROOT)]
Corner main(uint id : SV_VertexID, uint instance : SV_InstanceID)
{
    Varyings v = meshVertex(id, instance);
    uint vertex = indices[id];
    Corner corner;
    corner.position = positions[vertex].xyz;
    corner.push = customAt(vertex).xyz;
    corner.view = vertexAt(instance, id).view;
    corner.normal = v.normal;
    corner.intensity = v.intensity;
    corner.uv = v.uv;
    corner.tint = v.tint;
    corner.color = v.color;
    corner.instance = instance;
    return corner;
}
