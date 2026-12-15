#pragma once

// Privatni residency CUDA backendu - protejsek RegistryDIB, stejny layout
// (velka souvisla pole + range tabulka indexovana handle.index), jen data
// ziji na GPU. Host staging drzi kopii kvuli appendu pri registraci a
// levnym per-range updatum (meshUpdate) bez roundtripu na GPU.

#include "CudaUtil.h"
#include "Vec4.h"

#include <vector>
#include <cstdint>

namespace GLibpp::Render {

    // range zaregistrovaneho meshe v residency polich (identicke s MeshRangeDIB)
    struct MeshRangeCUDA {
        uint32_t vertexOffset = 0;
        uint32_t vertexCount = 0;
        uint32_t indexOffset = 0;
        uint32_t indexCount = 0;
        uint32_t generation = 0;   // validace stale handlu
        bool valid = false;
    };

    template<typename Device>
    struct RegistryCUDA
    {
        // host staging - plni ho upload walk (append-only, layout jako DIB:
        // pozice 4 floaty/vrchol, UV 2 floaty/vrchol s nulami bez UV)
        std::vector<Vec4> stagePositions;
        std::vector<float> stageUVs;
        std::vector<uint32_t> stageIndices;

        // staging je novejsi nez device kopie -> flush pri pristim drawMesh
        bool meshesDirty = false;

        // device big arrays (flushnuta kopie stagingu)
        CudaBuffer<float> dPositions;    // 4 floaty na vrchol (Vec4 layout)
        CudaBuffer<float> dUVs;          // 2 floaty na vrchol
        CudaBuffer<uint32_t> dIndices;   // mesh-lokalni indexy

        std::vector<MeshRangeCUDA> meshRanges; // handle.index -> O(1) lookup

        // rezidence textur: handle.index -> ShaderResource target (+ validace
        // generace); RIP urovne na GPU jen u statickych textur (dynamicke -
        // capture/RTT - samluji primo target s jedinou urovni)
        struct TextureRef {
            typename Device::TargetHandle target = Device::TARGET_INVALID;
            uint32_t generation = 0;
            bool valid = false;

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
        std::vector<TextureRef> textureRefs;

        typename Device::TargetRegistry targets;
    };

}
