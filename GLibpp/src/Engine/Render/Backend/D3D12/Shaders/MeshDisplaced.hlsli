// Posunuty povrch (Material::displacement): spolecne pro vertex, hull a domain shader.
//
// Aby mezi sousedy nevznikla prasklina a vrstvy na sobe se neprolnuly, smi
// vsechno, co rozhoduje o poloze, zaviset jen na poloze a posunu vrcholu - ne na
// UV a normale. Posun nese vrchol (MeshData::custom), vysku rika misto.
#pragma once
#include "MeshGeometry.hlsli"

struct Corner
{
    float3 position : POSITION;      // v souradnicich meshe
    float3 push : PUSH;              // smer posunu krat sila 0..1
    float3 view : VIEW;              // jeste bez posunu
    float3 normal : NORMAL;
    float3 intensity : INTENSITY;
    float2 uv : UV;
    float4 tint : TINT;
    float4 color : COLOR;
    uint instance : INSTANCE;
};

struct Division
{
    float edge[3] : SV_TessFactor;
    float inside : SV_InsideTessFactor;
};

static const float kMostParts = 64.0;       // vic karta neumi
static const float kFinestShare = 0.125;    // v teto casti dosahu je deleni nejjemnejsi, dal hrubne se vzdalenosti

// povrch se posouva podle namerene mapy (Material::measured)
bool measures()
{
    return u[41].x > 0.0;
}

// jak dlouha ma byt hrana trojuhelniku v teto vzdalenosti od kamery
float partLength(float distance)
{
    return u[38].w * max(1.0, distance / (kFinestShare * u[38].z));
}

float viewerDistance(float3 view)
{
    return length(view - u[39].xyz);
}

// posun smerem k okraji dosahu slabne, od pulky do nuly
float fading(float distance)
{
    return saturate(2.0 - 2.0 * distance / u[38].z);
}
