#pragma once

#include "TextureData.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace GLibpp::Assets
{

    // Normalova mapa (Assets::Material::normalMap) z mapy vysek (Funkce-54).
    // Vyska = prumer slozek barvy, cerna dole, bila nahore; staci i obycejna
    // barevna textura, ktera ma prohlubne tmavsi. depth = o kolik je bila nad
    // cernou v nasobcich sirky textury (0.02 = dve setiny), zaporna prohodi
    // dul a kopec. Okraje navazuji, textura se opakuje.
    //
    // Vysledek ma stejny rozmer: R doprava, G nahoru v obrazku, B z povrchu,
    // 128 = nula; v alfe zustava vyska. Neplatna data = prazdna textura.
    inline TextureData normalMapFromHeight(const TextureData& height, float depth)
    {
        TextureData map;
        if (!height.isValid() || !std::isfinite(depth))
        {
            return map;
        }
        const uint32_t columns = height.width;
        const uint32_t rows = height.height;
        map.width = columns;
        map.height = rows;
        map.pixels.resize(height.pixels.size());

        // soucet slozek barvy, 0 az 765; za okrajem textura pokracuje od zacatku
        const auto brightness = [&](uint32_t x, uint32_t y)
        {
            const uint32_t argb = height.pixels[size_t(y % rows) * columns + x % columns];
            const uint32_t red = (argb >> 16) & 255u;
            const uint32_t green = (argb >> 8) & 255u;
            const uint32_t blue = argb & 255u;
            return float(red + green + blue);
        };
        const auto toByte = [](float component)   // <-1, 1> na 1 az 255
        {
            return uint32_t(std::clamp(std::lround(128.0f + 127.0f * component), 1L, 255L));
        };

        // sklon ze sousedu 3 x 3 (Sobel): vahy davaji osminasobek rozdilu na texel
        const float scale = depth / (8.0f * 765.0f);
        for (uint32_t y = 0; y < rows; ++y)
        {
            const uint32_t above = y + rows - 1;
            const uint32_t below = y + 1;
            for (uint32_t x = 0; x < columns; ++x)
            {
                const uint32_t left = x + columns - 1;
                const uint32_t right = x + 1;

                const float leftAbove = brightness(left, above);
                const float leftBelow = brightness(left, below);
                const float rightAbove = brightness(right, above);
                const float rightBelow = brightness(right, below);
                const float across = rightAbove + 2.0f * brightness(right, y) + rightBelow
                    - leftAbove - 2.0f * brightness(left, y) - leftBelow;
                const float up = leftAbove + 2.0f * brightness(x, above) + rightAbove
                    - leftBelow - 2.0f * brightness(x, below) - rightBelow;

                // normala pred zkracenim na delku 1 ma slozku z povrchu rovnou 1
                const float normalX = -across * scale * float(columns);
                const float normalY = -up * scale * float(rows);
                const float length = std::sqrt(normalX * normalX + normalY * normalY + 1.0f);
                const uint32_t red = toByte(normalX / length);
                const uint32_t green = toByte(normalY / length);
                const uint32_t blue = toByte(1.0f / length);
                const uint32_t alpha = uint32_t(brightness(x, y) / 3.0f + 0.5f);
                map.pixels[size_t(y) * columns + x] = (alpha << 24) | (red << 16) | (green << 8) | blue;
            }
        }
        return map;
    }

}
