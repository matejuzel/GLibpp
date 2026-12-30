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
        TextureData out;
        if (!height.isValid() || !std::isfinite(depth))
        {
            return out;
        }
        const uint32_t w = height.width, h = height.height;
        out.width = w;
        out.height = h;
        out.pixels.resize(height.pixels.size());
        const auto sum = [&](uint32_t x, uint32_t y)   // 0 az 765
        {
            const uint32_t c = height.pixels[size_t(y % h) * w + x % w];
            return float(((c >> 16) & 255u) + ((c >> 8) & 255u) + (c & 255u));
        };
        const auto byte = [](float v)
        {
            return uint32_t(std::clamp(std::lround(128.0f + 127.0f * v), 1L, 255L));
        };
        // sklon ze sousedu 3 x 3 (Sobel): vahy davaji osminasobek rozdilu na texel
        const float scale = depth / (8.0f * 765.0f);
        for (uint32_t y = 0; y < h; ++y)
        {
            for (uint32_t x = 0; x < w; ++x)
            {
                const uint32_t left = x + w - 1, right = x + 1, above = y + h - 1, below = y + 1;
                const float across = sum(right, above) + 2.0f * sum(right, y) + sum(right, below)
                    - sum(left, above) - 2.0f * sum(left, y) - sum(left, below);
                const float up = sum(left, above) + 2.0f * sum(x, above) + sum(right, above)
                    - sum(left, below) - 2.0f * sum(x, below) - sum(right, below);
                const float nx = -across * scale * float(w), ny = -up * scale * float(h);
                const float length = std::sqrt(nx * nx + ny * ny + 1.0f);
                out.pixels[size_t(y) * w + x] = (uint32_t(sum(x, y) / 3.0f + 0.5f) << 24) | (byte(nx / length) << 16)
                    | (byte(ny / length) << 8) | byte(1.0f / length);
            }
        }
        return out;
    }

}
