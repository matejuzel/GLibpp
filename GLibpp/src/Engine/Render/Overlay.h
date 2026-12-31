#pragma once

#include "Color.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <type_traits>

namespace GLibpp::Render
{

    // Kresleni ve 2D pres obraz (backlog Funkce-76): napisy, obrazky a plochy
    // v pixelech. Hra ho pouziva pres DrawList::drawRect, drawImage a drawText;
    // vsechno se rozlozi na obdelniky OverlayQuad.

    // Obdelnik v pixelech od leveho horniho rohu viewportu, y dolu. Smi byt i
    // zaporny a presahovat ven, prebytek se orizne.
    struct ScreenRect
    {
        float x = 0.0f;
        float y = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
    };

    // Cast obrazku, 0..1 od leveho horniho rohu. Prohozene hodnoty obrazek
    // preklopi, vetsi nez 1 ho opakuji.
    struct ImagePart
    {
        float u0 = 0.0f;
        float v0 = 0.0f;
        float u1 = 1.0f;
        float v1 = 1.0f;
    };

    // Jeden obdelnik pro backend. Stejne rozlozeni ma Quad v Overlay.vert a
    // Overlay.vs.hlsl. Bez textury plocha barvy color, jinak texel krat color.
    struct OverlayQuad
    {
        float left;
        float top;
        float right;
        float bottom;
        float u0;
        float v0;
        float u1;
        float v1;
        float color[4];   // r, g, b, a v rozsahu 0..1; michani jako Blended.h
    };

    static_assert(sizeof(OverlayQuad) == 12 * sizeof(float) && std::is_trivially_copyable_v<OverlayQuad>);

    // Pamet na obdelniky jednoho snimku. Drzi ji FramePipeline, DrawList do ni
    // pise a prehrani z ni cte; alokuje se jednou v konstruktoru. Kapacita 0 =
    // 2D se nekresli.
    class OverlayBuffer
    {
        std::unique_ptr<OverlayQuad[]> quads;
        size_t cap;
        size_t count = 0;
        size_t droppedCount = 0;

    public:

        // Nepovedena alokace vyhodi std::bad_alloc.
        explicit OverlayBuffer(size_t capacity)
            : quads(std::make_unique_for_overwrite<OverlayQuad[]>(capacity))
            , cap(capacity)
        {
        }

        void reset() noexcept
        {
            count = 0;
            droppedCount = 0;
        }

        // Dalsi volne misto; nullptr = plno (zapocita se do dropped).
        OverlayQuad* add() noexcept
        {
            if (count >= cap)
            {
                ++droppedCount;
                return nullptr;
            }
            return &quads[count++];
        }

        size_t size() const noexcept
        {
            return count;
        }

        size_t capacity() const noexcept
        {
            return cap;
        }

        size_t dropped() const noexcept
        {
            return droppedCount;
        }
    };

}
