#pragma once

#include "Blended.h"
#include "GeometryInputDIB.h"
#include "Overlay.h"
#include "RenderTargetDIB.h"
#include "Viewport.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace GLibpp::Render
{

    // 2D pres obraz na CPU (GuardedBackend::drawQuads). Obdelnik pokryva pixely,
    // jejichz stred v nem lezi; z obrazku bere nejblizsi texel. Prazdny pohled
    // image = plna barva.
    class OverlayDIB
    {
        static uint32_t toLevel(float value) noexcept
        {
            return uint32_t(value * 255.0f + 0.5f);
        }

        static uint32_t multiplied(uint32_t a, uint32_t b) noexcept
        {
            return (a * b + 127u) / 255u;
        }

        static uint32_t multipliedColor(uint32_t texel, uint32_t color) noexcept
        {
            const uint32_t alpha = multiplied(texel >> 24, color >> 24);
            const uint32_t red = multiplied(texel >> 16 & 0xFF, color >> 16 & 0xFF);
            const uint32_t green = multiplied(texel >> 8 & 0xFF, color >> 8 & 0xFF);
            const uint32_t blue = multiplied(texel & 0xFF, color & 0xFF);
            return alpha << 24 | red << 16 | green << 8 | blue;
        }

        // index texelu; obrazek se opakuje
        static uint32_t texelAt(float coordinate, uint32_t size) noexcept
        {
            const float inside = coordinate - std::floor(coordinate);
            return (std::min)(uint32_t(inside * float(size)), size - 1);
        }

        // Prvni pixel, jehoz stred neni pred okrajem edge, omezeny na 0..limit.
        static uint32_t firstPixel(float edge, uint32_t limit) noexcept
        {
            const float pixel = std::ceil(edge - 0.5f);
            return uint32_t(std::clamp(pixel, 0.0f, float(limit)));
        }

    public:

        static void draw(RenderTargetDIB& target, const Viewport& viewport, const TextureView& image,
                         const OverlayQuad* quads, uint32_t count) noexcept
        {
            const uint32_t targetWidth = target.descriptor.width;
            const uint32_t targetHeight = target.descriptor.height;
            if (viewport.x >= targetWidth || viewport.y >= targetHeight)
            {
                return;
            }
            const uint32_t width = (std::min)(viewport.width, targetWidth - viewport.x);
            const uint32_t height = (std::min)(viewport.height, targetHeight - viewport.y);

            for (uint32_t i = 0; i < count; ++i)
            {
                const OverlayQuad& quad = quads[i];
                const uint32_t color = toLevel(quad.color[3]) << 24 | toLevel(quad.color[0]) << 16
                    | toLevel(quad.color[1]) << 8 | toLevel(quad.color[2]);
                const uint32_t left = firstPixel(quad.left, width);
                const uint32_t right = firstPixel(quad.right, width);
                const uint32_t top = firstPixel(quad.top, height);
                const uint32_t bottom = firstPixel(quad.bottom, height);
                const float uPerPixel = (quad.u1 - quad.u0) / (quad.right - quad.left);
                const float vPerPixel = (quad.v1 - quad.v0) / (quad.bottom - quad.top);
                for (uint32_t y = top; y < bottom; ++y)
                {
                    uint32_t* const row = target.framebuffer + size_t(viewport.y + y) * targetWidth + viewport.x;
                    if (!image.pixels)
                    {
                        for (uint32_t x = left; x < right; ++x)
                        {
                            row[x] = blendOver(row[x], color);
                        }
                        continue;
                    }
                    const float v = quad.v0 + (float(y) + 0.5f - quad.top) * vPerPixel;
                    const uint32_t* const texels = image.pixels + size_t(texelAt(v, image.height)) * image.width;
                    for (uint32_t x = left; x < right; ++x)
                    {
                        const float u = quad.u0 + (float(x) + 0.5f - quad.left) * uPerPixel;
                        const uint32_t texel = texels[texelAt(u, image.width)];
                        if (texel >> 24 != 0)
                        {
                            row[x] = blendOver(row[x], multipliedColor(texel, color));
                        }
                    }
                }
            }
        }
    };

}
