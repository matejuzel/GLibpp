// Vychozi vertex shader, tyz vypocet jako VertexTransform.h. Material muze mit
// vlastni: backend pak misto tohoto souboru vlozi jeho (VertexShader::kGlsl).
Vertex vertexPosition(vec4 p, vec4 custom, uint instance)
{
    return transformed(p, instance);
}
