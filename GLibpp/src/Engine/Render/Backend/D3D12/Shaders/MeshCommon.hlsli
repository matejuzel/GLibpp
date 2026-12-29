// Spolecne pro vsechny shadery meshe. Rozlozeni u popisuje DrawConstants.h.
// Barvy se pocitaji v celych urovnich 0..255 jako na DIB.

// Co shadery ctou, v poradi parametru korenove signatury (GeometryPipelineD3D12):
// 0 u, 1 polohy, 2 indexy, 3 UV, 4 normaly, 5 instance.
#define MESH_ROOT "CBV(b0), SRV(t0), SRV(t1), SRV(t2), SRV(t3), SRV(t4)"

cbuffer Mesh : register(b0) { float4 u[12]; };

static const int kLambert = 1, kUvDebug = 2, kTexturedLit = 6, kSmooth = 7;
int shaderId() { return int(u[4].x); }

float lambert(float3 n) { return u[1].w + saturate(dot(n, u[1].xyz)) * (1.0 - u[1].w); }

struct Varyings
{
    precise float4 position : SV_Position;
    nointerpolation float4 color : COLOR;
    nointerpolation float intensity : INTENSITY;   // ploche osvetleni
    float3 normal : NORMAL;                        // jen SmoothLambert; delka neni jednotkova
    float2 uv : UV;
};
