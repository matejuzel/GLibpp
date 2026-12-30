// Statistika trojuhelniku: kolik jich neodpadne testem zaberu (outcode a
// pravidla ve FrameStats.h). Skupina = instance (y) a cast trojuhelniku (x);
// z = dalsi serie skupin meshe, ktery se do jedne nevejde. Polohu vrcholu dodava
// vertex shader materialu, ktery GlibShader.ps1 vlozi za tenhle soubor.
#include "MeshCommon.hlsli"
#include "MeshGeometry.hlsli"

// poradi parametru: TriangleCounterD3D12.h
#define ROOT "CBV(b0), SRV(t0), SRV(t1), SRV(t4), UAV(u0), RootConstants(num32BitConstants=1, b1), SRV(t11)"

cbuffer Mesh : register(b1)
{
    uint indexCount;
};

RWStructuredBuffer<uint> drawn : register(u0);

// clipOutcode (ClipTriangle.h)
uint outcode(float4 c)
{
    uint o = c.w > 1e-5 && c.w <= 1e30 ? 0u : 64u;
    for (int i = 0; i < 3; ++i)
    {
        if (!(c[i] >= -c.w))
        {
            o |= 1u << (2 * i);
        }
        if (!(c[i] <= c.w))
        {
            o |= 2u << (2 * i);
        }
    }
    return o;
}

[RootSignature(ROOT)]
[numthreads(64, 1, 1)]
void main(uint3 thread : SV_DispatchThreadID, uint3 group : SV_GroupID)
{
    uint first = 3u * (thread.x + group.z * 65535u * 64u);
    if (first >= indexCount)
    {
        return;
    }
    uint instance = group.y;
    uint a = outcode(vertexAt(instance, first).clip);
    uint b = outcode(vertexAt(instance, first + 1u).clip);
    uint c = outcode(vertexAt(instance, first + 2u).clip);
    if ((a & b & c) == 0u && (u[4].y == 0.0 || (a | b | c) == 0u))
    {
        InterlockedAdd(drawn[0], 1u);
    }
}
