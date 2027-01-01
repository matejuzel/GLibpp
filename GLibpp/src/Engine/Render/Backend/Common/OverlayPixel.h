#pragma once

#include "Blended.h"
#include "HostDevice.h"
#include "Overlay.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace GLibpp::Render
{

    // Spolecny vypocet 2D pres obraz (GuardedBackend::drawQuads) pro backendy,
    // ktere kresli samy: DIB a CUDA. Obdelnik pokryva pixely, jejichz stred v
    // nem lezi; z obrazku bere nejblizsi texel.

    // Obdelnik pripraveny ke kresleni: pixely left az right - 1 a top az
    // bottom - 1 viewportu, uz orezane. Jen ctyrbajtove polozky, kopiruje se na kartu.
    struct OverlaySpan
    {
        uint32_t left;
        uint32_t top;
        uint32_t right;
        uint32_t bottom;
        float originX;      // levy horni roh pred orezanim
        float originY;
        float u0;
        float v0;
        float uPerPixel;
        float vPerPixel;
        uint32_t color;     // ARGB
        uint32_t reserved;

        bool isEmpty() const noexcept
        {
            return left >= right || top >= bottom;
        }
    };

    static_assert(sizeof(OverlaySpan) == 48);

    // Prvni pixel, jehoz stred neni pred okrajem edge, omezeny na 0..limit.
    inline uint32_t overlayFirstPixel(float edge, uint32_t limit) noexcept
    {
        const float pixel = std::ceil(edge - 0.5f);
        return uint32_t(std::clamp(pixel, 0.0f, float(limit)));
    }

    inline uint32_t overlayLevel(float value) noexcept
    {
        return uint32_t(value * 255.0f + 0.5f);
    }

    // width a height = viditelna cast viewportu.
    inline OverlaySpan overlaySpan(const OverlayQuad& quad, uint32_t width, uint32_t height) noexcept
    {
        OverlaySpan span{};
        span.left = overlayFirstPixel(quad.left, width);
        span.top = overlayFirstPixel(quad.top, height);
        span.right = overlayFirstPixel(quad.right, width);
        span.bottom = overlayFirstPixel(quad.bottom, height);
        span.originX = quad.left;
        span.originY = quad.top;
        span.u0 = quad.u0;
        span.v0 = quad.v0;
        span.uPerPixel = (quad.u1 - quad.u0) / (quad.right - quad.left);
        span.vPerPixel = (quad.v1 - quad.v0) / (quad.bottom - quad.top);
        span.color = overlayLevel(quad.color[3]) << 24 | overlayLevel(quad.color[0]) << 16
            | overlayLevel(quad.color[1]) << 8 | overlayLevel(quad.color[2]);
        return span;
    }

    // Index texelu; obrazek se opakuje. Vysledek je vzdy v mezich obrazku, ale
    // pro souradnici mimo rozsah int32_t je to libovolny texel (na CPU a na
    // karte jiny).
    GLIB_HD uint32_t overlayTexelIndex(float coordinate, uint32_t size) noexcept
    {
        // cela cast dolu bez std::floor (viz ShaderTextured)
        float inside = coordinate - float(int32_t(coordinate));
        if (inside < 0.0f)
        {
            inside += 1.0f;
        }
        const uint32_t index = uint32_t(inside * float(size));
        return index < size ? index : size - 1;
    }

    GLIB_HD uint32_t overlayColumn(const OverlaySpan& span, uint32_t x, uint32_t imageWidth) noexcept
    {
        return overlayTexelIndex(span.u0 + (float(x) + 0.5f - span.originX) * span.uPerPixel, imageWidth);
    }

    GLIB_HD uint32_t overlayRow(const OverlaySpan& span, uint32_t y, uint32_t imageHeight) noexcept
    {
        return overlayTexelIndex(span.v0 + (float(y) + 0.5f - span.originY) * span.vPerPixel, imageHeight);
    }

    GLIB_HD uint32_t overlayMultiplied(uint32_t a, uint32_t b) noexcept
    {
        return (a * b + 127u) / 255u;
    }

    // Texel krat barva obdelniku, smichany pres dst.
    GLIB_HD uint32_t overlayBlend(uint32_t dst, uint32_t texel, uint32_t color) noexcept
    {
        if (texel >> 24 == 0)
        {
            return dst;
        }
        const uint32_t alpha = overlayMultiplied(texel >> 24, color >> 24);
        const uint32_t red = overlayMultiplied(texel >> 16 & 0xFF, color >> 16 & 0xFF);
        const uint32_t green = overlayMultiplied(texel >> 8 & 0xFF, color >> 8 & 0xFF);
        const uint32_t blue = overlayMultiplied(texel & 0xFF, color & 0xFF);
        return blendOver(dst, alpha << 24 | red << 16 | green << 8 | blue);
    }

}
