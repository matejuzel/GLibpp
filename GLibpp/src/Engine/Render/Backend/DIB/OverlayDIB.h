#pragma once

#include "Blended.h"
#include "GeometryInputDIB.h"
#include "Overlay.h"
#include "OverlayPixel.h"
#include "RenderTargetDIB.h"
#include "Viewport.h"

#include <algorithm>
#include <cstdint>

namespace GLibpp::Render
{

    // 2D pres obraz na CPU (GuardedBackend::drawQuads); pravidla pixelu jsou v
    // OverlayPixel.h. Prazdny pohled image = plna barva.
    class OverlayDIB
    {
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
                const OverlaySpan span = overlaySpan(quads[i], width, height);
                for (uint32_t y = span.top; y < span.bottom; ++y)
                {
                    uint32_t* const row = target.framebuffer + size_t(viewport.y + y) * targetWidth + viewport.x;
                    if (!image.pixels)
                    {
                        for (uint32_t x = span.left; x < span.right; ++x)
                        {
                            row[x] = blendOver(row[x], span.color);
                        }
                        continue;
                    }
                    const uint32_t* const texels = image.pixels + size_t(overlayRow(span, y, image.height)) * image.width;
                    for (uint32_t x = span.left; x < span.right; ++x)
                    {
                        row[x] = overlayBlend(row[x], texels[overlayColumn(span, x, image.width)], span.color);
                    }
                }
            }
        }
    };

}
