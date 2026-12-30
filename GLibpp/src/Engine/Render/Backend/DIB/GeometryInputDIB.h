#pragma once

#include "Vec4.h"

#include <cstddef>
#include <cstdint>

namespace GLibpp::Render
{

    // Co dostane geometricka cast (GeometryPipelineDIB) od ulozenych dat
    // (ResidencyDIB). Jen pohledy bez vlastnictvi: plati do pristi zmeny
    // meshu nebo textury, tedy bezpecne po dobu jednoho kresleni.

    // jeden mesh; indexy jsou lokalni a overene pri nahrani
    struct MeshView
    {
        const Vec4* positions = nullptr;
        size_t vertexCount = 0;
        const float* uvs = nullptr;        // 2 floaty na vrchol, nuly u meshu bez UV
        const float* normals = nullptr;    // 3 floaty na vrchol; nullptr = mesh je nema
        const uint32_t* colors = nullptr;  // ARGB na vrchol; nullptr = mesh je nema
        const float* custom = nullptr;     // customCount cisel na vrchol; nullptr = mesh je nema
        uint32_t customCount = 0;
        const uint32_t* indices = nullptr;
        size_t indexCount = 0;
    };

    // textura ke vzorkovani; pixels == nullptr = zadna. Textura bez filtracnich
    // urovni se tvari jako jednourovnova, takze sampler nemusi vetvit (viz
    // invariant u ShaderUniforms).
    struct TextureView
    {
        const uint32_t* pixels = nullptr;
        uint32_t width = 0;
        uint32_t height = 0;
        const uint32_t* levelOffsets = nullptr;
        uint32_t levelsU = 1;
        uint32_t levelsV = 1;
    };

}
