// Na kolik casti rozdelit trojuhelnik.
#include "MeshDisplaced.hlsli"

// Sousedni trojuhelnik ma hranu v opacnem poradi a musi vyjit na bit totez:
// soucet i rozdil na druhou na poradi nezavisi.
float edgeParts(Corner a, Corner b)
{
    if (!measures() && !any(a.push) && !any(b.push))
    {
        return 1.0;   // navazuje na neco, co se nedeli
    }
    precise float3 across = a.view - b.view;
    precise float3 middle = 0.5 * (a.view + b.view);
    precise float size = length(across);
    precise float nearest = max(viewerDistance(middle) - 0.5 * size, 0.0);
    if (nearest >= u[38].z)
    {
        return 1.0;
    }
    return clamp(size / partLength(nearest), 1.0, kMostParts);
}

// Cely trojuhelnik za jednou bocni rovinou zaberu, at se posune kamkoli.
bool outside(InputPatch<Corner, 3> corners)
{
    float4 low = float4(1.0, 1.0, 1.0, 1.0);
    for (uint i = 0; i < 3; ++i)
    {
        float3 reach = corners[i].push * (0.5 * u[38].x);
        float3 height = float3(0.0, 0.5 * u[41].x, 0.0);
        for (int side = 0; side < 4; ++side)
        {
            float3 moved = (side & 1 ? reach : -reach) + (side & 2 ? height : -height);
            float4 p = float4(corners[i].position + moved, 1.0);
            float4 clip = vertexPosition(p, float4(corners[i].push, 0.0), corners[i].instance).clip;
            float4 beyond = float4(clip.x < -clip.w, clip.x > clip.w, clip.y < -clip.w, clip.y > clip.w);
            low = min(low, beyond);
        }
    }
    return any(low > 0.0);
}

Division divide(InputPatch<Corner, 3> corners)
{
    Division d;
    if (outside(corners))
    {
        d.edge[0] = 0.0;
        d.edge[1] = 0.0;
        d.edge[2] = 0.0;
        d.inside = 0.0;
        return d;
    }
    // hrana i lezi proti rohu i
    d.edge[0] = edgeParts(corners[1], corners[2]);
    d.edge[1] = edgeParts(corners[2], corners[0]);
    d.edge[2] = edgeParts(corners[0], corners[1]);
    d.inside = (d.edge[0] + d.edge[1] + d.edge[2]) / 3.0;
    return d;
}

[domain("tri")]
[partitioning("fractional_odd")]
[outputtopology("triangle_cw")]   // nove trojuhelniky maji poradi vrcholu jako puvodni
[outputcontrolpoints(3)]
[patchconstantfunc("divide")]
[maxtessfactor(64.0)]
Corner main(InputPatch<Corner, 3> corners, uint i : SV_OutputControlPointID)
{
    return corners[i];
}
