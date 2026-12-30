#pragma once

#include <cstdint>

namespace GLibpp::Render
{

    // Obdelnik v targetu, do ktereho se kresli, v pixelech: (x, y) je levy
    // horni roh (pocatek targetu vlevo nahore, y dolu), width a height rozmer.
    // Backend do nej mapuje NDC: x = -1 na levy okraj, y = +1 na horni.
    // Hra ho dostava ve FrameInfo (cely framebuffer okna) a muze ho zmenit
    // commandem SetViewport (DrawList::setViewport). Trojuhelniky NEOREZAVA:
    // co presahuje projekci, se nakresli i mimo obdelnik az po okraj targetu
    // (viz DrawList::setViewport); jen ladici osy (drawAxis) se do nej
    // orezavaji. Z obdelniku vetsiho nez target se kresli jen cast uvnitr
    // targetu.
    // Agregat bez vychozich hodnot - Viewport{} je nulovy, deklarace bez
    // inicializace necha slozky neurcene. Jen data, zadne vlakno ani selhani.
    struct Viewport
    {
        uint32_t x;
        uint32_t y;
        uint32_t width;
        uint32_t height;

        // Pomer stran width / height pro Mtx4::Perspective. Nulova vyska
        // (jen u viewportu sestaveneho rucne, resize ji nepripusti) da
        // nekonecno nebo NaN - nekontroluje se.
        float computeAspectRatio() const noexcept
        {
            return static_cast<float>(width) / static_cast<float>(height);
        }

        // Nastavi rozmer, poloha zustava. Nulovou vysku nahradi 1 (aby
        // computeAspectRatio nedelil nulou); nulovou SIRKU necha - pomer stran
        // pak vyjde 0. Volajici v enginu (FramePipeline::resize) nulovy rozmer
        // nepredava, minimalizovane okno ignoruje drive.
        void resize(uint32_t newWidth, uint32_t newHeight)
        {
            width = newWidth;
            height = newHeight;

            if (height == 0)
            {
                height = 1;
            }
        }
    };
}