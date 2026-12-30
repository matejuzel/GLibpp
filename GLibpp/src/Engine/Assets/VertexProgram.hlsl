// Vychozi vertex shader, tyz vypocet jako VertexTransform.h. Co ma k dispozici,
// je v Backend/D3D12/Shaders/MeshVertex.hlsli (GlibShader.ps1 ho vlozi pred nej).
Vertex vertexPosition(float4 p, float4 custom, uint instance)
{
    return transformed(p, instance);
}
