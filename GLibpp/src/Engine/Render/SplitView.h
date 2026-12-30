#pragma once

#include "DepthRange.h"
#include "Viewport.h"

#include <algorithm>
#include <cstdint>

namespace GLibpp::Render
{

    // Hloubka nakreslena jako obrazek do casti obrazu (GuardedBackend::drawDepthPanel).
    struct DepthPanel
    {
        Viewport area{};     // cela se prepise; co z ni nezabere image, je cerne
        Viewport image{};    // kam v obrazu prijde obrazek, uvnitr area; nulovy = jen cerna plocha
        Viewport source{};   // ktera cast hloubky, v jejich pixelech; zmensi nebo zvetsi se na image
        DepthRange range;    // jen hloubka kamery: stupnice DistanceGray
        bool shadowMap = false;   // mapa stinu: kazde pasmo roztazene od nejblizsiho (bile) k nejvzdalenejsimu

        // Totez pro shadery: 0 image, 1 source (x, y, sirka, vyska), 2 near, far, DistanceGray::scale
        struct Constants
        {
            float u[3][4];
        };

        Constants constants() const noexcept
        {
            return { { { float(image.x), float(image.y), float(image.width), float(image.height) },
                       { float(source.x), float(source.y), float(source.width), float(source.height) },
                       { range.nearZ, range.farZ, DistanceGray(range).scale, 0.0f } } };
        }
    };

    // Rozdeleny pohled (klavesa F8, Host::Settings::splitView): hlavni pohled
    // ma leve tri ctvrtiny obrazu, vpravo jsou pod sebou hloubka a mapa
    // stinu. area obou panelu dohromady presne pokryje pravy sloupec, takze
    // zakryje i to, co hlavni pohled nakreslil pres svuj okraj (Viewport neorezava).
    struct SplitView
    {
        Viewport main{};
        DepthPanel depth;
        DepthPanel shadows;

        static constexpr uint32_t kSmallest = 128;   // mensi obraz se nedeli
        static constexpr uint32_t kGap = 2;          // cerny pruh kolem obrazku

        static bool possible(uint32_t width, uint32_t height) noexcept
        {
            return width >= kSmallest && height >= kSmallest;
        }

        // Jen kdyz possible. shadowMapSize 0 = panel stinu zustane cerny.
        static SplitView layout(uint32_t width, uint32_t height, uint32_t shadowMapSize) noexcept
        {
            SplitView v;
            const uint32_t column = width / 4;
            v.main = { 0, 0, width - column, height };

            // hloubka v pomeru stran hlavniho pohledu, nejvys do pulky vysky
            v.depth.source = v.main;
            v.depth.image = fitted(v.main.width + kGap, kGap, column - kGap, height / 2 - kGap, v.main.width, v.main.height);
            v.depth.area = { v.main.width, 0, column, v.depth.image.height + kGap };

            const uint32_t top = v.depth.area.height;
            v.shadows.shadowMap = true;
            v.shadows.area = { v.main.width, top, column, height - top };
            if (shadowMapSize > 0)
            {
                v.shadows.source = { 0, 0, shadowMapSize, shadowMapSize };
                v.shadows.image = fitted(v.main.width + kGap, top + kGap, column - kGap, height - top - kGap, 1, 1);
            }
            return v;
        }

    private:

        // nejvetsi obdelnik s pomerem stran w : h od (x, y), ktery se vejde
        static Viewport fitted(uint32_t x, uint32_t y, uint32_t roomWidth, uint32_t roomHeight, uint32_t w, uint32_t h) noexcept
        {
            const uint64_t height = uint64_t(roomWidth) * h / w;
            if (height <= roomHeight)
            {
                return { x, y, roomWidth, std::max(1u, uint32_t(height)) };
            }
            return { x, y, std::max(1u, uint32_t(uint64_t(roomHeight) * w / h)), roomHeight };
        }
    };

}
