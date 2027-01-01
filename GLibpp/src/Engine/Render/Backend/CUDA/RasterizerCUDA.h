#pragma once

// Fasada nad CUDA kernely - jedina hranice mezi cl a nvcc svetem.
// Tento header je cl-friendly: zadna kernel syntaxe, zadne windows.h,
// jen POD parametry a deklarace launcheru. Definice ziji v RasterizerCUDA.cu.

#include "AxisLine.h"
#include "DefaultLight.h"
#include "Fog.h"
#include "OverlayTiles.h"

#include <cuda_runtime_api.h>
#include <cstdint>
#include <cstddef>

namespace GLibpp::Assets
{
    struct VertexProgram;
}

namespace GLibpp::Render
{

    // vypln souvisleho device pole 32bitovym vzorem (clear barvy i hloubky -
    // hloubka posila bitovou reprezentaci floatu, stejne jako clearFill v DIB)
    void cudaLaunchFill32(cudaStream_t stream, uint32_t* dst, size_t count, uint32_t pattern) noexcept;

    // Radek tabulky vykresleni (backlog Funkce-15): jedno vykresleni jedne
    // instance meshe - vse, cim se vykresleni v davce lisi od ostatnich.
    // Hostitel radky sbira behem prehravani draw listu a cela tabulka davky
    // jde na GPU JEDNOU kopii; kazdy kernel se pak spusti jednou pro celou
    // davku a vlakno si svuj radek najde podle cisla vrcholu (vertexBase) nebo
    // trojuhelniku (triBase) binarnim vyhledanim. Mesh a textura jsou device
    // pointery ziskane pri sestaveni davky - tabulka se stavi kazdy snimek
    // znovu, takze radek muze snimek od snimku ukazovat jinam (uroven detailu,
    // streaming). Matice se skladaji na hostu, barva je Color::toRGBA().
    struct DrawEntryCUDA
    {
        float mvp[16];
        float mv[16];

        // geometrie meshe (device pointery do residency)
        const float* positions;   // 4 floaty na vrchol (Vec4 layout)
        const float* uvs;         // 2 floaty na vrchol
        const uint32_t* indices;  // mesh-lokalni, po trojicich

        // textura (device pointery; texture == nullptr -> fallback barva)
        const uint32_t* texture;
        const uint32_t* levelOffsets;

        uint32_t vertexCount;     // vrcholu meshe; kernely ho od Registr-1 nectou, drzi zarovnani radku
        uint32_t triCount;        // trojuhelniku meshe
        uint32_t vertexBase;      // prvni vrchol radku ve scratchi davky (prefix)
        uint32_t triBase;         // prvni trojuhelnik radku v davce (prefix)

        uint32_t colorARGB;
        uint32_t textureW, textureH;
        uint32_t levelsU, levelsV;

        // smer ke svetlu ve view space, jednotkovy (DrawingState::lightDirectionView)
        float lightX, lightY, lightZ;
        uint32_t tint;            // ladici odstin (ShaderUniforms::tint)
        LightColor diffuse, ambient;   // barvy svetla (ShaderUniforms)
        uint32_t alphaTestLevel;       // prah alfa testu (ShaderUniforms)

        // konstanty vertex shaderu (Assets::VertexBlock)
        float vertexBlock[12];

        // normaly meshe, 3 floaty na vrchol; nullptr = mesh je nema nebo je
        // fragment shader necte
        const float* normals;

        // barvy vrcholu ARGB, jedna na vrchol; nullptr = mesh je nema nebo je
        // fragment shader necte (Assets::usesVertexColors)
        const uint32_t* colors;

        // posun UV (Assets::UvOffset, pohyb textury v case)
        float offsetU, offsetV;

        // vlastni hodnoty vrcholu (Geometry::MeshData::custom), customCount cisel na vrchol
        const float* custom;
        uint32_t customCount;
        uint32_t reservedCustom;       // drzi zarovnani
    };
    static_assert(sizeof(DrawEntryCUDA) % 16 == 0, "radek tabulky musi zustat 16B zarovnany");

    // Kapacita hlavniho seznamu velkych trojuhelniku v polozkach (polozka =
    // jeden blok prace, 3x uint32) pro davku o triCount trojuhelnicich: zaklad
    // plus jedna polozka na trojuhelnik davky - seznam je jeden pro celou
    // davku (napr. cely teren snimku), ne pro jedno vykresleni. Kdyz nestaci,
    // trojuhelniky jdou do zalozniho seznamu, ktery ma misto pro kazdy
    // trojuhelnik davky - kresli se pak pomaleji (jeden blok na trojuhelnik),
    // ale neztrati se.
    constexpr uint32_t kLargeListPrimaryBase = 131072;
    constexpr size_t largeListPrimaryCap(uint32_t triCount) noexcept
    {
        return size_t(kLargeListPrimaryBase) + size_t(triCount);
    }

    // kolik uint32 musi mit DrawBatchParamsCUDA::largeItems pro davku o
    // triCount trojuhelnicich (hlavni + zalozni seznam)
    constexpr size_t largeListWords(uint32_t triCount) noexcept
    {
        return size_t(3) * (largeListPrimaryCap(triCount) + size_t(triCount));
    }

    // Vrcholova faze davky: tabulka, viewport a scratch (vyznam poli viz
    // DrawBatchParamsCUDA).
    struct VertexParamsCUDA
    {
        const DrawEntryCUDA* entries = nullptr;
        uint32_t entryCount = 0;
        uint32_t totalVertices = 0;
        int32_t vpX = 0, vpY = 0;
        uint32_t vpW = 0, vpH = 0;
        float* scrPos = nullptr;
        float* viewPos = nullptr;
        float* invW = nullptr;
        float* clipPos = nullptr;
        float* viewNormal = nullptr;   // nullptr = davka bez normal
        uint8_t* outcode = nullptr;
    };

    // Spusteni kernelu jednoho vertex shaderu. Kernel shaderu klienta preklada
    // klient a prihlasi ho jeste pred main (VertexKernelCUDA.h).
    using VertexKernelFnCUDA = void (*)(cudaStream_t, const VertexParamsCUDA&);
    void cudaVertexKernelAdd(const Assets::VertexProgram& shader, VertexKernelFnCUDA launch);
    VertexKernelFnCUDA cudaVertexKernel(const Assets::VertexProgram& shader) noexcept;   // nullptr = neprihlaseny

    // Parametry jedne davky vykresleni: radky tabulky a to, co maji vsechny
    // spolecne (cil, viewport, shader, druh vyplne). Hodnotou nebo device
    // pointerem; zadne typy enginu krome plochych poli.
    struct DrawBatchParamsCUDA
    {
        // tabulka na GPU, radky serazene podle vertexBase i triBase (prefixy)
        const DrawEntryCUDA* entries = nullptr;
        uint32_t entryCount = 0;
        uint32_t totalVertices = 0;     // soucet vertexCount radku
        uint32_t totalTris = 0;         // soucet triCount radku

        // viewport
        int32_t vpX = 0, vpY = 0;
        uint32_t vpW = 0, vpH = 0;

        // targety (device pointery)
        uint32_t* colorPixels = nullptr;
        uint32_t colorW = 0, colorH = 0;
        float* depth = nullptr;             // nullptr => painter's order (bez Z)

        // scratch davky (kapacita >= totalVertices; index = vertexBase radku +
        // mesh-lokalni vrchol)
        float* scrPos = nullptr;            // 3 floaty/vrchol: screen x, y + NDC z
        float* viewPos = nullptr;           // 3 floaty/vrchol (view space, pro normaly)
        float* invW = nullptr;              // 1/w na vrchol
        float* clipPos = nullptr;           // 4 floaty/vrchol (clip space, vstup clipperu)
        float* viewNormal = nullptr;        // 3 floaty/vrchol; nullptr = zadny radek nema normals
        uint8_t* outcode = nullptr;         // poloha vrcholu vuci frustumu (viz clipOutcode)

        // Seznamy velkych a orezavanych trojuhelniku, ktere si kernely stavi
        // samy (jen vypln, obrys je nepotrebuje). largeCount = dve uint32 na
        // GPU (vynuluje je launcher); largeItems = pole o kapacite aspon
        // largeListWords(totalTris) uint32.
        uint32_t* largeCount = nullptr;
        uint32_t* largeItems = nullptr;

        uint8_t shaderId = 0;               // FragmentShaderId, spolecny cele davce
        VertexKernelFnCUDA vertexKernel = nullptr;   // vertex shader, taky; nullptr = davka se nekresli
        Fog fog;                            // mlha, taky; density 0 = kernely bez ni

        // obrys misto vyplne (shade v centroidu + 3x Bresenham, bez hloubky)
        bool wireframe = false;

        // alfa test (Assets::Material::alphaTest, AlphaTested.h): prepass
        // zahozeny pixel nezapise, shade ho nezabarvi; obrys ho ignoruje
        bool alphaTest = false;

        // pruhledne michani (Assets::Material::blend, Blended.h): bez prepassu,
        // shade testuje hloubku "mensi nebo rovno" a barvu michá; do jedne
        // davky jen kresleni se stejnou texturou (jedna vrstva)
        bool blend = false;

        // Statistika trojuhelniku (FrameStats.h): kdyz neni nullptr, pricte
        // sem davka pocet trojuhelniku, ktere neodpadly trivialnim testem
        // frustumu (jeden maly kernel navic). Nuluje a cte ho volajici.
        unsigned long long* triDrawn = nullptr;
    };

    // Davka vykresleni: tabulka uz MUSI byt na GPU (stream order). Vertex
    // transform + podle wireframe bud [z-prepass] + shade pass (prepass jen
    // kdyz depth != nullptr), nebo obrysovy kernel. Kazdy kernel jednou pro
    // celou davku. Poradi uvnitr davky neni definovane - volajici do jedne
    // davky smi dat jen vykresleni, u kterych na poradi nezalezi (vypln s
    // hloubkou); bez hloubky a obrys jen po jednom vykresleni.
    void cudaLaunchDrawBatch(cudaStream_t stream, const DrawBatchParamsCUDA& p) noexcept;

    // davka predclipnutych usecek v pixelovych souradnicich (drawAxis);
    // clip v clip space dela host - kernel jen Bresenham s clampem na target
    struct LinesParamsCUDA
    {
        static constexpr uint32_t kMaxSegs = kMaxAxisLines;
        AxisLine segs[kMaxSegs];
        uint32_t count = 0;
        uint32_t* colorPixels = nullptr;
        uint32_t w = 0, h = 0;
    };

    void cudaLaunchLines(cudaStream_t stream, const LinesParamsCUDA& p) noexcept;

    // 2D pres obraz: obdelniky roztridene do dlazdic (OverlayTiles). Vsechny
    // ukazatele miri do pameti karty.
    struct OverlayParamsCUDA
    {
        uint32_t* pixels = nullptr;          // levy horni pixel viewportu
        uint32_t stride = 0;                 // sirka targetu v pixelech
        OverlayTileView view;
    };

    void cudaLaunchOverlay(cudaStream_t stream, const OverlayParamsCUDA& p) noexcept;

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
