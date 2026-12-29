// Jeden trojuhelnik pres cely target; textura pro pixel shader je v tabulce.
#define ROOT "DescriptorTable(SRV(t0), visibility=SHADER_VISIBILITY_PIXEL)"

[RootSignature(ROOT)]
float4 main(uint id : SV_VertexID) : SV_Position
{
    return float4(id == 1 ? 3.0 : -1.0, id == 2 ? 3.0 : -1.0, 0.0, 1.0);
}
