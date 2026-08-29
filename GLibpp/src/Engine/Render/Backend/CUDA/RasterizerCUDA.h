#pragma once

// Fasada nad CUDA kernely - jedina hranice mezi cl a nvcc svetem.
// Tento header je cl-friendly: zadna kernel syntaxe, zadne windows.h,
// jen POD parametry a deklarace launcheru. Definice ziji v RasterizerCUDA.cu.

#include <cuda_runtime_api.h>
#include <cstdint>
#include <cstddef>

namespace GLibpp::Render {

    // vypln souvisleho device pole 32bitovym vzorem (clear barvy i hloubky -
    // hloubka posila bitovou reprezentaci floatu, stejne jako clearFill v DIB)
    void cudaLaunchFill32(cudaStream_t stream, uint32_t* dst, size_t count, uint32_t pattern) noexcept;

    // parametry jednoho draw callu - vse, co kernely potrebuji, hodnotou nebo
    // device pointerem; zadne typy enginu krome plochych poli (matice = 16
    // floatu radkove, konvence Mtx4: M*v = radky . v)
    struct DrawMeshParamsCUDA {
        // geometrie (device pointery, range uz odecteny volajicim)
        const float* positions = nullptr;   // 4 floaty na vrchol (Vec4 layout)
        const float* uvs = nullptr;         // 2 floaty na vrchol
        const uint32_t* indices = nullptr;  // mesh-lokalni
        uint32_t vertexCount = 0;
        uint32_t indexCount = 0;

        // matice hodnotou
        float mvp[16] = {};
        float mv[16] = {};

        // viewport
        int32_t vpX = 0, vpY = 0;
        uint32_t vpW = 0, vpH = 0;

        // targety (device pointery)
        uint32_t* colorPixels = nullptr;
        uint32_t colorW = 0, colorH = 0;
        float* depth = nullptr;             // nullptr => painter's order (bez Z)

        // per-draw scratch (vlastni Device, kapacita >= vertexCount)
        float* scrPos = nullptr;            // 3 floaty/vrchol: screen x, y + NDC z
        float* viewPos = nullptr;           // 3 floaty/vrchol (view space, pro normaly)
        float* invW = nullptr;              // 1/w na vrchol
        uint8_t* valid = nullptr;           // 1 = vrchol cely uvnitr frustumu

        // shader + per-draw konstanty
        uint8_t shaderId = 0;               // FragmentShaderId
        uint32_t colorARGB = 0;             // zakladni barva instance (0xAARRGGBB)

        // bindnuta textura (device pointery; nullptr = zadna -> fallback barva)
        const uint32_t* texture = nullptr;
        uint32_t textureW = 0, textureH = 0;
        const uint32_t* levelOffsets = nullptr;
        uint32_t levelsU = 1, levelsV = 1;
    };

    // vyplneny trojuhelnikovy draw: vertex transform + [z-prepass] + shade pass
    // (prepass jen kdyz depth != nullptr); wireframe resi cudaLaunchWireframe
    void cudaLaunchDrawMesh(cudaStream_t stream, const DrawMeshParamsCUDA& p) noexcept;

}
