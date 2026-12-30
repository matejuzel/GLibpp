#pragma once

#include "ClipTriangle.h"
#include "HostDevice.h"
#include "VertexShader.h"
#include "Viewport.h"

#include <cstdint>

namespace GLibpp::Render
{

    // ---- z clip space na obrazovku (sdilene DIB i CUDA, backlog Registr-7) ----

    // Viewport ve floatech, jak ho chce prevod na pixely.
    struct ScreenArea
    {
        float x, y, width, height;
    };
    inline ScreenArea screenArea(const Viewport& v) noexcept
    {
        return { float(v.x), float(v.y), float(v.width), float(v.height) };
    }

    struct ScreenVertex
    {
        float x, y;   // pixely, y dolu
        float z;      // NDC hloubka [-1, 1]
        float invW;   // 1/w pro perspektivni korekci atributu; 0 = vrchol na obrazovku promitnout nejde
    };

    // Perspektivni deleni a viewport. w musi byt kladne.
    GLIB_HD ScreenVertex projectToScreen(float x, float y, float z, float w, const ScreenArea& area) noexcept
    {
        return { (x / w * 0.5f + 0.5f) * area.width + area.x,
                 (-(y / w) * 0.5f + 0.5f) * area.height + area.y,
                 z / w, 1.0f / w };
    }

    // Vysledek vertex shaderu -> obrazovka a poloha vuci zornemu jehlanu
    // (clipOutcode). PROMITA SE VZDY, kdyz to jde, ne jen uvnitr jehlanu:
    // orezavani si souradnice puvodnich vrcholu cte odsud, takze jsou bitove
    // shodne s tim, co pro tyz vrchol pouzije sousedni NEorezany trojuhelnik.
    // Jinak by po prichyceni na 1/256 pixelu vznikla mezi nimi prasklina.
    // Vrchol, ktery neprojde blizkou rovinou (clipProjectable; i vsechno za
    // okem), zustane v clip space a ma invW = 0.
    GLIB_HD ScreenVertex projectVertex(const Assets::VertexPosition& v, const ScreenArea& area, uint32_t& outcode) noexcept
    {
        outcode = clipOutcode(v.clipX, v.clipY, v.clipZ, v.clipW);
        if (!clipProjectable(v.clipZ, v.clipW))
        {
            return { v.clipX, v.clipY, v.clipZ, 0.0f };
        }
        return projectToScreen(v.clipX, v.clipY, v.clipZ, v.clipW, area);
    }

}
