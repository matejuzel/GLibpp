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

    // Per-instance data davky: jedina vec, ktera se v ramci jedne davky lisi
    // draw od drawu. Matice se skladaji na hostu (ctx.getModelViewProjection /
    // getModelView), barva je zapecena z Color::toRGBA().
    // Padding drzi 16B zarovnani (144 B celkem).
    struct InstanceCUDA {
        float mvp[16];
        float mv[16];
        uint32_t colorARGB;
        uint32_t pad[3];
    };
    static_assert(sizeof(InstanceCUDA) == 144, "layout instance musi zustat 16B zarovnany");

    // Kapacita hlavniho seznamu velkych trojuhelniku v polozkach (polozka =
    // jeden blok prace, 3x uint32). Kdyz nestaci, trojuhelniky jdou do
    // zalozniho seznamu, ktery ma misto pro kazdy trojuhelnik draw - kresli se
    // pak pomaleji, ale neztrati se.
    constexpr uint32_t kLargeListPrimaryCap = 131072;

    // kolik uint32 musi mit DrawMeshParamsCUDA::largeItems pro draw o
    // triCount trojuhelnicich a instanceCount instancich
    constexpr size_t largeListWords(uint32_t triCount, uint32_t instanceCount) noexcept
    {
        return size_t(3) * (size_t(kLargeListPrimaryCap) + size_t(triCount) * instanceCount);
    }

    // parametry jednoho draw callu - vse, co kernely potrebuji, hodnotou nebo
    // device pointerem; zadne typy enginu krome plochych poli.
    // Draw bez davkovani je davka o jedne instanci (instanceCount == 1), takze
    // existuje jen JEDNA cesta kodu.
    struct DrawMeshParamsCUDA {
        // geometrie (device pointery, range uz odecteny volajicim)
        const float* positions = nullptr;   // 4 floaty na vrchol (Vec4 layout)
        const float* uvs = nullptr;         // 2 floaty na vrchol
        const uint32_t* indices = nullptr;  // mesh-lokalni
        uint32_t vertexCount = 0;
        uint32_t indexCount = 0;

        // per-instance data na GPU (matice + barva), instanceCount polozek
        const InstanceCUDA* instances = nullptr;
        uint32_t instanceCount = 0;

        // viewport
        int32_t vpX = 0, vpY = 0;
        uint32_t vpW = 0, vpH = 0;

        // targety (device pointery)
        uint32_t* colorPixels = nullptr;
        uint32_t colorW = 0, colorH = 0;
        float* depth = nullptr;             // nullptr => painter's order (bez Z)

        // per-draw scratch (vlastni Device, kapacita >= vertexCount * instanceCount;
        // indexuje se gv = instance * vertexCount + mesh-lokalni vrchol)
        float* scrPos = nullptr;            // 3 floaty/vrchol: screen x, y + NDC z
        float* viewPos = nullptr;           // 3 floaty/vrchol (view space, pro normaly)
        float* invW = nullptr;              // 1/w na vrchol
        float* clipPos = nullptr;           // 4 floaty/vrchol (clip space, vstup clipperu)
        uint8_t* outcode = nullptr;         // poloha vrcholu vuci frustumu (viz clipOutcode)

        // Seznamy velkych a orezavanych trojuhelniku, ktere si kernely stavi
        // samy (jen vypln, obrys je nepotrebuje). largeCount = dve uint32 na
        // GPU; largeItems = pole o kapacite aspon
        // largeListWords(indexCount / 3, instanceCount) uint32.
        uint32_t* largeCount = nullptr;
        uint32_t* largeItems = nullptr;

        // shader (barva je per-instance, viz InstanceCUDA)
        uint8_t shaderId = 0;               // FragmentShaderId

        // bindnuta textura (device pointery; nullptr = zadna -> fallback barva)
        const uint32_t* texture = nullptr;
        uint32_t textureW = 0, textureH = 0;
        const uint32_t* levelOffsets = nullptr;
        uint32_t levelsU = 1, levelsV = 1;

        // smer ke svetlu ve view space, jednotkovy (DeviceContext::lightDirectionView)
        float lightX = 0.0f, lightY = 0.0f, lightZ = 1.0f;

        // obrys misto vyplne (shade v centroidu + 3x Bresenham, bez hloubky)
        bool wireframe = false;

        // Statistika trojuhelniku (FrameStats.h): kdyz neni nullptr, pricte
        // sem draw pocet trojuhelniku vsech instanci, ktere neodpadly
        // trivialnim testem frustumu (jeden maly kernel navic). Device
        // pointer na jedno pocitadlo; nuluje a cte ho volajici.
        unsigned long long* triDrawn = nullptr;
    };

    // trojuhelnikovy draw: vertex transform + podle wireframe bud
    // [z-prepass] + shade pass (prepass jen kdyz depth != nullptr),
    // nebo obrysovy kernel (cary hloubku ignoruji - debug overlay)
    void cudaLaunchDrawMesh(cudaStream_t stream, const DrawMeshParamsCUDA& p) noexcept;

    // davka predclipnutych usecek v pixelovych souradnicich (drawAxis);
    // clip v clip space dela host - kernel jen Bresenham s clampem na target
    struct LineSegCUDA {
        int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        uint32_t color = 0;
    };

    struct LinesParamsCUDA {
        static constexpr uint32_t kMaxSegs = 8;
        LineSegCUDA segs[kMaxSegs];
        uint32_t count = 0;
        uint32_t* colorPixels = nullptr;
        uint32_t w = 0, h = 0;
    };

    void cudaLaunchLines(cudaStream_t stream, const LinesParamsCUDA& p) noexcept;

    // vizualizace hloubky: float NDC z -> grayscale ARGB (near svetla, far
    // cerna, gamma 1/4 pres dvoji sqrt - stejny vzorec jako convertDepthToGray*
    // v DIB; sqrtf je na device IEEE korektne zaokrouhlena)
    void cudaLaunchDepthToGray(cudaStream_t stream, const float* src, uint32_t* dst, size_t count) noexcept;

    // Pobezi kernely tohoto backendu na zarizeni 0? Nestaci, ze CUDA
    // zarizeni existuje: kernely jsou prelozene jen pro architekturu
    // z vcxproj (dnes sm_120) a na jine GPU se nespusti
    // (cudaErrorNoKernelImageForDevice). Proto se pta primo na jeden
    // z kernelu (cudaFuncGetAttributes). Pri false vrati v reason
    // staticky popis (jmeno chyby CUDA). Inicializuje CUDA runtime.
    // Vola Host::probeBackends pred vyberem backendu (Engine-15).
    bool cudaKernelsUsable(const char** reason) noexcept;

}
