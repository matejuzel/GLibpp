// 2D pres obraz: obdelniky v pixelech od rohu viewportu (OverlayQuad v Overlay.h).
// Korenova signatura plati i pro Overlay.ps.hlsl.
#define ROOT "CBV(b0), SRV(t0, visibility=SHADER_VISIBILITY_VERTEX), " \
             "DescriptorTable(SRV(t1), visibility=SHADER_VISIBILITY_PIXEL), " \
             "StaticSampler(s0, filter=FILTER_MIN_MAG_MIP_LINEAR, visibility=SHADER_VISIBILITY_PIXEL)"

struct Quad
{
    float4 corners;   // vlevo, nahore, vpravo, dole
    float4 part;      // u0, v0, u1, v1
    float4 color;
};

StructuredBuffer<Quad> quads : register(t0);

// u[0] = roh viewportu, rozmer targetu; u[1].x = 1 s obrazkem
cbuffer Overlay : register(b0)
{
    float4 u[2];
};

struct Varyings
{
    float4 position : SV_Position;
    float2 uv : UV;
    nointerpolation float4 part : PART;
    nointerpolation float4 color : COLOR;
};

[RootSignature(ROOT)]
Varyings main(uint id : SV_VertexID, uint instance : SV_InstanceID)
{
    static const float2 kCorners[6] = { float2(0, 0), float2(1, 0), float2(0, 1), float2(0, 1), float2(1, 0), float2(1, 1) };
    Quad quad = quads[instance];
    float2 corner = kCorners[id];
    float2 pixel = u[0].xy + lerp(quad.corners.xy, quad.corners.zw, corner);
    float2 clip = pixel / u[0].zw * 2.0 - 1.0;
    Varyings v;
    v.position = float4(clip.x, -clip.y, 0.0, 1.0);
    v.uv = lerp(quad.part.xy, quad.part.zw, corner);
    v.part = float4(min(quad.part.xy, quad.part.zw), max(quad.part.xy, quad.part.zw));
    v.color = quad.color;
    return v;
}
