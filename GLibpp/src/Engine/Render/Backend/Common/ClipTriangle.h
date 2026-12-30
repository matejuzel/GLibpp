#pragma once

#include "HostDevice.h"
#include <cstdint>
#include <cmath>

// ---- Orezavani trojuhelniku v clip space (sdilene DIB i CUDA) ----
//
// Sdileny zdroj pres GLIB_HD ze stejneho duvodu jako shadery: hostitelske
// testy tak pinnou PRESNE tu matematiku, kterou pocita GPU (testy CUDA
// nespousteji vubec, takze jinak by kernel nikdo neoveril).
//
// Co se oriznout MUSI a co ne:
//   - near rovina je povinna. Bez ni ma vrchol za okem w <= 0 a perspektivni
//     deleni vyrobi nesmysl (a llround(inf) v toFixed je rovnou UB).
//   - levo/pravo/nahore/dole se orezavat NEMUSI: rasterizer clampuje obalku
//     na target (RasterizerDIB, sekce "obalka v pixelech"), takze trojuhelnik
//     trcici z obrazovky uz je vyresen zadarmo. Guard rovina nize je tu jen
//     kvuli PRETECENI, ne kvuli obrazu - viz kClipGuard.
//   - far rovina se take orezavat nemusi: NDC z > 1 neprojde depth testem
//     proti clear hodnote 1.0. Zustava jen jako bit outcode pro trivialni
//     zamitnuti. (Bez bindnute hloubky - rezim painter order - se vzdalena
//     geometrie vykresli; to je stara vlastnost te cesty, ne regrese.)
//
// Pouziti (obe cesty stejne):
//   1) vrcholova faze spocita outcode; oc == 0 pro vsechny tri vrcholy je
//      RYCHLA CESTA beze zmeny, AND vsech tri != 0 je trivialni zamitnuti
//   2) jinak clipTriangle() vrati konvexni polygon, ze ktereho se berou
//      sub-trojuhelniky jako vejir: (poly[0], poly[k+1], poly[k+2])

namespace GLibpp::Render
{

    // Nejmensi w, se kterym jsme ochotni delit. Stejna epsilon jako mel puvodni
    // per-vertex frustum test; clipper ji vynucuje vlastni rovinou, takze
    // deleni skoro nulou neni po orezani mozne konstrukci, ne nahodou.
    inline constexpr float kClipMinW = 1e-5f;

    // Guard band pro x/y v nasobcich w. Duvod je ciste aritmeticky:
    // RasterizerDIB pocita area2 = (vx1-vx0)*(vy2-vy0) - ... nad int64
    // v jednotkach 1/256 px. Vrchol tesne u near roviny a daleko do strany
    // dava na velkem svete NDC v radu 10^4, tedy fixed ~2e9 a soucin ~4e18 -
    // nebezpecne blizko k 9,2e18. Pri G = 32 je screen souradnice nejvys
    // ~16,5 * sirka okna (~1,3e4 px), fixed ~3,4e6 a soucin ~5e13.
    inline constexpr float kClipGuard = 32.0f;

    // roviny; PORADI JE ZAVAZNE - near musi byt prvni, viz kanonicke poradi
    // koncovych bodu v clipIntersect()
    enum : uint32_t
    {
        kClipPlaneNear = 0,   // z + w >= 0
        kClipPlaneMinW,       // w - kClipMinW >= 0
        kClipPlaneLeft,       // x + G*w >= 0
        kClipPlaneRight,      // G*w - x >= 0
        kClipPlaneBottom,     // y + G*w >= 0
        kClipPlaneTop,        // G*w - y >= 0
        kClipPlaneCount
    };

    // Sutherland-Hodgman prida na kazde rovine nejvys jeden vrchol
    inline constexpr uint32_t kClipMaxVerts = 3 + kClipPlaneCount;   // 9
    inline constexpr uint32_t kClipMaxTris = kClipMaxVerts - 2;      // 7

    // Nejvetsi souradnice, se kterou se kresli: nasobek kClipGuard i rozdil
    // dvou takovych se jeste s velkou rezervou vejdou do floatu.
    inline constexpr float kClipMaxCoord = 1e30f;

    // bity outcode - poloha vrcholu vuci SKUTECNEMU frustumu (ne guard band).
    // Trivialni zamitnuti pres AND je nad skutecnymi rovinami korektni (frustum
    // je konvexni) a hlavne cenne: u terenu odpadne drtiva vetsina trojuhelniku
    // jednim ANDem, presne jako dnes.
    enum : uint32_t
    {
        kClipOutLeft = 1u << 0,
        kClipOutRight = 1u << 1,
        kClipOutBottom = 1u << 2,
        kClipOutTop = 1u << 3,
        kClipOutNear = 1u << 4,
        kClipOutFar = 1u << 5,
        kClipOutDegenerate = 1u << 6,
    };

    // Vrchol vstupujici do clipperu. Screen souradnice tu ZAMERNE nejsou:
    // puvodni vrcholy si je volajici precte ze sve vrcholove faze (a jsou tedy
    // bitove shodne se sousednim NEorezanym trojuhelnikem), generovane vrcholy
    // se projektuji az po orezani. Viz clipProjectable().
    struct ClipVertex
    {
        float x, y, z, w;   // clip space (pred perspektivnim delenim)
        float u, v;         // UV jsou linearni v clip space, lerpuji se primo
        uint32_t key;       // stabilni identita vrcholu = mesh-lokalni index
        float nx, ny, nz;   // normala vrcholu ve view space (hladke osvetleni), jinak nuly
        float r, g, b, a;   // barva vrcholu 0..1 (MeshData::colors), jinak nuly
    };

    // klic vrcholu, ktery vznikl rezem (puvodni vrchol zadny takovy nema)
    inline constexpr uint32_t kClipKeyGenerated = 0xFFFFFFFFu;

    // Ma vrchol platne screen souradnice ve scratchi vrcholove faze?
    // Je to presne podminka "prezije near rovinu i minimalni w", tedy presne
    // mnozina vrcholu, ktere se mohou objevit ve vystupu clipperu jako puvodni.
    GLIB_HD bool clipProjectable(float z, float w) noexcept
    {
        return w > kClipMinW && (z + w) >= 0.0f;
    }

    // Poloha vrcholu vuci skutecnemu frustumu. Testy jsou ZAMERNE pozitivni
    // (ptaji se "je uvnitr?"), aby NaN vysel jako venku (vuci obema rovinam sve osy) - stejna semantika
    // jako mel puvodni per-vertex test vrcholove faze.
    // Outcode 0 zaroven zarucuje pouzitelne souradnice (clipUsable): w je
    // nejvys kClipMaxCoord a ostatni jsou v absolutni hodnote nejvys w. Proto
    // je rychla cesta, ktera clipper obchazi, overovat nemusi (Chyba-9).
    GLIB_HD uint32_t clipOutcode(float x, float y, float z, float w) noexcept
    {
        uint32_t oc = 0;
        if (!(w > kClipMinW && w <= kClipMaxCoord))
        {
            oc |= kClipOutDegenerate;
        }
        if (!(x >= -w))
        {
            oc |= kClipOutLeft;
        }
        if (!(x <= w))
        {
            oc |= kClipOutRight;
        }
        if (!(y >= -w))
        {
            oc |= kClipOutBottom;
        }
        if (!(y <= w))
        {
            oc |= kClipOutTop;
        }
        if (!(z >= -w))
        {
            oc |= kClipOutNear;
        }
        if (!(z <= w))
        {
            oc |= kClipOutFar;
        }
        return oc;
    }

    // znamenkova vzdalenost od roviny (>= 0 znamena uvnitr)
    GLIB_HD float clipPlaneDistance(uint32_t plane, const ClipVertex& p) noexcept
    {
        switch (plane)
        {
        case kClipPlaneNear:   return p.z + p.w;
        case kClipPlaneMinW:   return p.w - kClipMinW;
        case kClipPlaneLeft:   return kClipGuard * p.w + p.x;
        case kClipPlaneRight:  return kClipGuard * p.w - p.x;
        case kClipPlaneBottom: return kClipGuard * p.w + p.y;
        default:               return kClipGuard * p.w - p.y;
        }
    }

    GLIB_HD ClipVertex clipLerp(const ClipVertex& a, const ClipVertex& b, float t) noexcept
    {
        ClipVertex r;
        r.x = a.x + (b.x - a.x) * t;
        r.y = a.y + (b.y - a.y) * t;
        r.z = a.z + (b.z - a.z) * t;
        r.w = a.w + (b.w - a.w) * t;
        r.u = a.u + (b.u - a.u) * t;
        r.v = a.v + (b.v - a.v) * t;
        r.key = kClipKeyGenerated;
        r.nx = a.nx + (b.nx - a.nx) * t;
        r.ny = a.ny + (b.ny - a.ny) * t;
        r.nz = a.nz + (b.nz - a.nz) * t;
        r.r = a.r + (b.r - a.r) * t;
        r.g = a.g + (b.g - a.g) * t;
        r.b = a.b + (b.b - a.b) * t;
        r.a = a.a + (b.a - a.a) * t;
        return r;
    }

    // Prusecik hrany s rovinou s KANONICKYM poradim koncovych bodu.
    //
    // Bez toho vznikaji praskliny: dva sousedni trojuhelniky prochazeji sdilenou
    // hranu opacnym smerem, takze jeden pocita A + (B-A)*t a druhy B + (A-B)*(1-t).
    // Ve floatu to nejsou bitove tataz cisla a mezi trojuhelniky zustane mezera.
    // Serazeni podle klice (mesh-lokalniho indexu) zajisti, ze oba pocitaji
    // totez. Funguje to pro near rovinu, ktera je prvni - v te chvili jsou
    // vsechny vrcholy polygonu jeste puvodni a klic maji. Guard roviny uz mohou
    // rezat i hranu mezi dvema generovanymi vrcholy (oba klice kClipKeyGenerated,
    // poradi tedy nerozhodnute), ale jejich rez lezi 32x za okrajem obrazovky,
    // takze pripadna prasklina neni videt.
    GLIB_HD ClipVertex clipIntersect(const ClipVertex& a, const ClipVertex& b,
                                     float da, float db) noexcept
    {
        const bool swapped = b.key < a.key;
        const ClipVertex& p = swapped ? b : a;
        const ClipVertex& q = swapped ? a : b;
        const float dp = swapped ? db : da;
        const float dq = swapped ? da : db;

        // jmenovatel nikdy nula: sem se jde jen kdyz maji dp a dq opacna znamenka
        return clipLerp(p, q, dp / (dp - dq));
    }

    // Pracovni pamet clipperu.
    //
    // Proc ji volajici dodava misto toho, aby si ji clipTriangle udelal sam:
    // pole indexovana bezovou promennou skonci na GPU v local memory a ta se
    // alokuje NA VLAKNO. Pri bloku 16x8 to delalo ~100 kB na blok a stalo to
    // desetinasobek vykonu (zmereno: 200 -> 20 FPS, 792 B stack frame na
    // vlakno podle ptxas). Kernel si ji proto dava do __shared__ - jednou na
    // blok, protoze clipuje jen vedouci vlakno. Host si ji necha na zasobniku.
    struct ClipScratch
    {
        ClipVertex a[kClipMaxVerts];
        ClipVertex b[kClipMaxVerts];
        float d[kClipMaxVerts];
    };

    // Da se vrchol orezavat? NaN, nekonecno a hodnoty nad kClipMaxCoord ne -
    // prusecik by vysel NaN a jeho prevod na pevnou carku neni definovany.
    GLIB_HD bool clipUsable(const ClipVertex& p) noexcept
    {
        // pozitivni testy: NaN neprojde zadnym
        return p.x >= -kClipMaxCoord && p.x <= kClipMaxCoord
            && p.y >= -kClipMaxCoord && p.y <= kClipMaxCoord
            && p.z >= -kClipMaxCoord && p.z <= kClipMaxCoord
            && p.w >= -kClipMaxCoord && p.w <= kClipMaxCoord;
    }

    // Orizne trojuhelnik proti vsem rovinam. Vraci pocet vrcholu vysledneho
    // konvexniho polygonu: 0 (nic k vykresleni) nebo 3..kClipMaxVerts.
    // Trojuhelnik s nepouzitelnym vrcholem (clipUsable) se cely zahodi.
    GLIB_HD uint32_t clipTriangle(const ClipVertex in[3], ClipVertex out[kClipMaxVerts],
                                  ClipScratch& scratch) noexcept
    {
        ClipVertex* src = scratch.a;
        ClipVertex* dst = scratch.b;
        float* d = scratch.d;

        if (!clipUsable(in[0]) || !clipUsable(in[1]) || !clipUsable(in[2]))
        {
            return 0;
        }

        uint32_t count = 3;
        src[0] = in[0];
        src[1] = in[1];
        src[2] = in[2];

        for (uint32_t plane = 0; plane < kClipPlaneCount; ++plane)
        {
            bool anyOut = false;
            bool allOut = true;

            for (uint32_t i = 0; i < count; ++i)
            {
                d[i] = clipPlaneDistance(plane, src[i]);
                const bool inside = d[i] >= 0.0f;
                anyOut = anyOut || !inside;
                allOut = allOut && !inside;
            }

            if (allOut)
            {
                return 0;   // cely polygon je za rovinou
            }
            if (!anyOut)
            {
                continue;  // rovina nic nerozdeluje - zadna prace
            }

            uint32_t n = 0;
            for (uint32_t i = 0; i < count; ++i)
            {
                uint32_t j = i + 1;
                if (j == count)
                {
                    j = 0;
                }

                const bool inI = d[i] >= 0.0f;
                const bool inJ = d[j] >= 0.0f;

                // konvexni polygon prida na rovine nejvys jeden vrchol; kdyby ho
                // zaokrouhleni pokrivilo, radsi nekreslit nez psat za pole
                if (n + (inI ? 1u : 0u) + (inI != inJ ? 1u : 0u) > kClipMaxVerts)
                {
                    return 0;
                }

                if (inI)
                {
                    dst[n++] = src[i];
                }
                if (inI != inJ)
                {
                    dst[n++] = clipIntersect(src[i], src[j], d[i], d[j]);
                }
            }

            ClipVertex* tmp = src;
            src = dst;
            dst = tmp;
            count = n;

            if (count < 3)
            {
                return 0;
            }
        }

        for (uint32_t i = 0; i < count; ++i)
        {
            out[i] = src[i];
        }
        return count;
    }

    // pohodlna varianta pro hosta - pracovni pamet na zasobniku
    GLIB_HD uint32_t clipTriangle(const ClipVertex in[3], ClipVertex out[kClipMaxVerts]) noexcept
    {
        ClipScratch scratch;
        return clipTriangle(in, out, scratch);
    }

}
