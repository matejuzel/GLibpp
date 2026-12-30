// Vrcholy meshe: spolecne pro kresleni a pocitani trojuhelniku.
#pragma once
#include "MeshCommon.hlsli"

// matice po radcich, barva 0..255
struct Instance
{
    float4 mvp[4];
    float4 modelView[4];
    float4 color;
};

StructuredBuffer<float4> positions : register(t0);
StructuredBuffer<uint> indices : register(t1);
StructuredBuffer<Instance> instances : register(t4);

struct Vertex
{
    float4 clip;
    float3 view;
};

float4 transform(float4 m[4], float4 p)
{
    return float4(
        dot(m[0], p),
        dot(m[1], p),
        dot(m[2], p),
        dot(m[3], p)
    );
}

// i-ta ctverice Block vertex shaderu materialu (Assets/VertexShader.h)
float4 block(int i)
{
    return u[11 + i];
}

Vertex transformed(float4 p, uint instance)
{
    Vertex v;
    v.clip = transform(instances[instance].mvp, p);
    float4 view = transform(instances[instance].modelView, p);
    v.view = view.w != 1.0 ? view.xyz / view.w : view.xyz;
    return v;
}

// poloha vrcholu podle vertex shaderu materialu
Vertex vertexPosition(float4 p, uint instance);

Vertex vertexAt(uint instance, uint corner)
{
    return vertexPosition(positions[indices[corner]], instance);
}
