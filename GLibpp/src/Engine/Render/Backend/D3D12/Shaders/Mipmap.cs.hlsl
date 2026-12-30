// Zmensena uroven textury z predchozi, o polovinu vetsi: kazdy texel je prumer
// ctyr (u liche strany z mist, kam vychazi). Poradi slozek barvy je jedno.
#define ROOT "RootConstants(num32BitConstants=2, b0), DescriptorTable(SRV(t0)), DescriptorTable(UAV(u0)), " \
             "StaticSampler(s0, filter=FILTER_MIN_MAG_MIP_LINEAR, addressU=TEXTURE_ADDRESS_CLAMP, addressV=TEXTURE_ADDRESS_CLAMP)"

// rozmer vyrabene urovne
cbuffer Level : register(b0)
{
    uint2 size;
};

Texture2D<float4> larger : register(t0);
RWTexture2D<unorm float4> level : register(u0);
SamplerState between : register(s0);

[RootSignature(ROOT)]
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (all(id.xy < size))
    {
        level[id.xy] = larger.SampleLevel(between, (float2(id.xy) + 0.5) / float2(size), 0.0);
    }
}
