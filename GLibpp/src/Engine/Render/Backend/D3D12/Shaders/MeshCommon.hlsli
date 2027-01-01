#pragma once
// Spolecne pro vsechny shadery meshe. Rozlozeni u popisuje DrawConstants.h.
// Barvy se pocitaji v celych urovnich 0..255 jako na DIB.

// Co shadery ctou, v poradi parametru korenove signatury (GeometryPipelineD3D12):
// 0 u, 1 polohy, 2 indexy, 3 UV, 4 normaly, 5 instance, 6 textura, 7 barvy, 8 mapa stinu, 9 mapa stinu bodovych svetel, 10 ta svetla, 11 normalova mapa, 12 vlastni hodnoty vrcholu, 13 hloubka sceny (mekky okraj, zkresleni), 14 kopie obrazu (zkresleni), 15 mapa vysek posunuteho povrchu, 16 mapa namereneho povrchu. Textura se
// opakuje; s0 vybira zmensenou uroven, s1 slouzi vzorkovani jen z urovne 0, s2 mape vysek, s3 mape namereneho povrchu (za okrajem drzi krajni hodnotu).
#define MESH_ROOT "CBV(b0), SRV(t0), SRV(t1), SRV(t2), SRV(t3), SRV(t4), " \
                  "DescriptorTable(SRV(t5), visibility=SHADER_VISIBILITY_PIXEL), SRV(t6), " \
                  "DescriptorTable(SRV(t7), visibility=SHADER_VISIBILITY_PIXEL), " \
                  "DescriptorTable(SRV(t8), visibility=SHADER_VISIBILITY_PIXEL), " \
                  "SRV(t9, visibility=SHADER_VISIBILITY_PIXEL), " \
                  "DescriptorTable(SRV(t10), visibility=SHADER_VISIBILITY_PIXEL), SRV(t11), " \
                  "DescriptorTable(SRV(t12), visibility=SHADER_VISIBILITY_PIXEL), " \
                  "DescriptorTable(SRV(t13), visibility=SHADER_VISIBILITY_PIXEL), " \
                  "DescriptorTable(SRV(t14), visibility=SHADER_VISIBILITY_DOMAIN), " \
                  "DescriptorTable(SRV(t15), visibility=SHADER_VISIBILITY_DOMAIN), " \
                  "StaticSampler(s0, filter=FILTER_ANISOTROPIC, maxAnisotropy=16, visibility=SHADER_VISIBILITY_PIXEL), " \
                  "StaticSampler(s1, filter=FILTER_MIN_MAG_LINEAR_MIP_POINT, visibility=SHADER_VISIBILITY_PIXEL), " \
                  "StaticSampler(s2, filter=FILTER_MIN_MAG_MIP_LINEAR, visibility=SHADER_VISIBILITY_DOMAIN), " \
                  "StaticSampler(s3, filter=FILTER_MIN_MAG_MIP_LINEAR, addressU=TEXTURE_ADDRESS_CLAMP, addressV=TEXTURE_ADDRESS_CLAMP, visibility=SHADER_VISIBILITY_DOMAIN)"

cbuffer Mesh : register(b0)
{
    float4 u[42];
};

static const int kLambert = 1, kUvDebug = 2, kTextured = 3, kBilinear = 4, kAniso = 5, kTexturedLit = 6, kSmooth = 7,
          kTexturedLitColored = 8;

// vzorku na pixel
int samples()
{
    return int(u[9].w);
}

int shaderId()
{
    return int(u[4].x);
}

// osvetleni po slozkach (lightOn ve FragmentShader.h)
float3 lambert(float3 n)
{
    return min(u[10].rgb + saturate(dot(n, u[1].xyz)) * u[9].rgb, 1.0);
}

struct Varyings
{
    precise float4 position : SV_Position;
    nointerpolation float4 color : COLOR;
    nointerpolation float3 intensity : INTENSITY;   // ploche osvetleni
    float3 normal : NORMAL;                        // SmoothLambert a normalova mapa hladka (delka neni jednotkova), jinak plocha
    float2 uv : UV;
    float3 view : VIEW;                            // poloha v prostoru kamery (stiny)
    float4 tint : TINT;                            // barva vrcholu 0..1 (TexturedLitColored)
};
