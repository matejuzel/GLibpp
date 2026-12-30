#pragma once

// Privatni residency CUDA backendu - protejsek ResidencyDIB. Meshe drzi stejna
// trida (MeshResidency), jen se z ni nekresli: je to predloha (host staging),
// ktera se kopiruje do poli na GPU. Zustava v pameti kvuli pridavani pri
// registraci a levnym zmenam jednoho rozsahu (meshUpdate).

#include "BackendDefaults.h"
#include "CudaUtil.h"
#include "RenderTargetCUDA.h"
#include "HandleMap.h"
#include "MeshResidency.h"
#include "ResourceHandles.h"

#include <cstdint>

namespace GLibpp::Render
{

    struct ResidencyCUDA
    {
        // predloha na strane procesoru - plni ji upload walk
        MeshResidency meshes;

        // staging je novejsi nez device kopie -> flush pri pristim drawMesh
        bool meshesDirty = false;

        // device big arrays (flushnuta kopie stagingu)
        CudaBuffer<float> dPositions;    // 4 floaty na vrchol (Vec4 layout)
        CudaBuffer<float> dUVs;          // 2 floaty na vrchol
        CudaBuffer<float> dNormals;      // 3 floaty na vrchol, jen meshe s normalami
        CudaBuffer<uint32_t> dColors;    // barva ARGB na vrchol, jen meshe s barvami
        CudaBuffer<float> dCustom;       // vlastni hodnoty vrcholu, jen meshe, ktere je maji
        CudaBuffer<uint32_t> dIndices;   // mesh-lokalni indexy

        // rezidence textur: ShaderResource target; RIP urovne na GPU jen
        // u statickych textur (dynamicke - capture/RTT - sampluji primo
        // target s jedinou urovni)
        struct TextureRef
        {
            TargetHandle target = TARGET_INVALID;

            // packed RIP tabulka na GPU (viz buildRipMap); nullptr u dynamickych
            uint32_t* dRipTexels = nullptr;
            uint32_t* dRipOffsets = nullptr;
            uint32_t levelsU = 1;
            uint32_t levelsV = 1;

            // streamovane misto (textureAttach, Streaming-13): jen RIP z
            // cudaMallocAsync, zadny target; rozmer je tady
            bool streamed = false;
            uint32_t width = 0, height = 0;
        };
        Core::HandleMap<TextureRef, Assets::TextureData> textureRefs;

        TargetRegistry<RenderTargetCUDA> targets;
    };

}
