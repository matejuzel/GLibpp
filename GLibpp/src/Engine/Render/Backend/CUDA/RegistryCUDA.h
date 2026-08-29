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

        typename Device::TargetRegistry targets;
    };

}
