#pragma once

#include "Blended.h"
#include "HostDevice.h"
#include "Overlay.h"
#include "OverlayPixel.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace GLibpp::Render
{

    // Ctvercove dlazdice pres plochu, do ktere se kresli 2D; cisluji se po radcich.
    struct OverlayGrid
    {
        uint32_t x = 0;          // levy horni roh plochy ve viewportu
        uint32_t y = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t tileShift = 0;  // strana dlazdice = 1 << tileShift pixelu
        uint32_t columns = 0;
        uint32_t rows = 0;

        // Dlazdice pixelu (x, y) viewportu; pixel musi lezet v plose.
        GLIB_HD uint32_t tileAt(uint32_t pixelX, uint32_t pixelY) const noexcept;
    };

    GLIB_HD uint32_t OverlayGrid::tileAt(uint32_t pixelX, uint32_t pixelY) const noexcept
    {
        return ((pixelY - y) >> tileShift) * columns + ((pixelX - x) >> tileShift);
    }

    // Roztridene obdelniky a obrazek, jak je cte kresleni. Jen ukazatele do
    // pameti, kterou drzi volajici (u CUDA pamet karty); kopiruje se hodnotou.
    struct OverlayTileView
    {
        OverlayGrid grid;
        const OverlaySpan* spans = nullptr;
        const uint32_t* starts = nullptr;
        const uint32_t* refs = nullptr;
        const uint32_t* image = nullptr;     // nullptr = plna barva
        uint32_t imageWidth = 0;
        uint32_t imageHeight = 0;
    };

    // Barva pixelu (x, y) viewportu po nakresleni vsech obdelniku jeho
    // dlazdice; dst = barva pred tim. Pixel musi lezet v plose view.grid.
    GLIB_HD uint32_t overlayPixelColor(const OverlayTileView& view, uint32_t x, uint32_t y, uint32_t dst) noexcept
    {
        const uint32_t tile = view.grid.tileAt(x, y);
        const uint32_t end = view.starts[tile + 1];
        uint32_t color = dst;
        for (uint32_t i = view.starts[tile]; i < end; ++i)
        {
            const OverlaySpan& span = view.spans[view.refs[i]];
            if (x < span.left || x >= span.right || y < span.top || y >= span.bottom)
            {
                continue;
            }
            if (!view.image)
            {
                color = blendOver(color, span.color);
                continue;
            }
            const size_t row = overlayRow(span, y, view.imageHeight);
            const uint32_t texel = view.image[row * view.imageWidth + overlayColumn(span, x, view.imageWidth)];
            color = overlayBlend(color, texel, span.color);
        }
        return color;
    }

    // Roztridi obdelniky 2D do dlazdic, aby je karta nakreslila najednou: pixel
    // projde jen obdelniky sve dlazdice, a to v poradi, v jakem prisly (pozdejsi
    // je nahore). Obdelniky dlazdice t jsou spans()[refs()[i]] pro i od
    // starts()[t] do starts()[t + 1].
    //
    // Pamet se alokuje jednou v konstruktoru (std::bad_alloc), build uz nealokuje.
    class OverlayTiles
    {
    public:
        static constexpr uint32_t kMaxSpans = 1024;
        static constexpr uint32_t kMaxTiles = 4096;
        static constexpr uint32_t kMaxRefs = 32768;
        static constexpr uint32_t kSmallestTileShift = 4;
        static_assert(kMaxTiles <= kMaxRefs, "jeden obdelnik se musi vzdy vejit");

    private:
        std::vector<OverlaySpan> spanList;
        std::vector<uint32_t> spanQuads;   // ktery obdelnik vstupu to je
        std::vector<uint32_t> startList;
        std::vector<uint32_t> refList;
        OverlayGrid tiles;
        uint32_t spanTotal = 0;
        uint32_t refTotal = 0;

        struct TileRange
        {
            uint32_t firstColumn;
            uint32_t firstRow;
            uint32_t lastColumn;   // vcetne
            uint32_t lastRow;

            uint32_t count() const noexcept
            {
                return (lastColumn - firstColumn + 1) * (lastRow - firstRow + 1);
            }
        };

        TileRange tilesOf(const OverlaySpan& span) const noexcept
        {
            return {
                .firstColumn = (span.left - tiles.x) >> tiles.tileShift,
                .firstRow = (span.top - tiles.y) >> tiles.tileShift,
                .lastColumn = (span.right - 1 - tiles.x) >> tiles.tileShift,
                .lastRow = (span.bottom - 1 - tiles.y) >> tiles.tileShift,
            };
        }

        template <typename Visit>
        void forEachTile(const OverlaySpan& span, Visit&& visit) const
        {
            const TileRange range = tilesOf(span);
            for (uint32_t row = range.firstRow; row <= range.lastRow; ++row)
            {
                for (uint32_t column = range.firstColumn; column <= range.lastColumn; ++column)
                {
                    visit(row * tiles.columns + column);
                }
            }
        }

        // Vybere viditelne obdelniky, nejvys kMaxSpans; vraci, kolik vstupnich prosel.
        uint32_t collectSpans(const OverlayQuad* quads, uint32_t count, uint32_t width, uint32_t height) noexcept
        {
            spanTotal = 0;
            uint32_t next = 0;
            while (next < count && spanTotal < kMaxSpans)
            {
                const OverlaySpan span = overlaySpan(quads[next], width, height);
                if (!span.isEmpty())
                {
                    spanList[spanTotal] = span;
                    spanQuads[spanTotal] = next;
                    ++spanTotal;
                }
                ++next;
            }
            return next;
        }

        // Plocha kolem vsech vybranych a tak velke dlazdice, aby jich bylo nejvys kMaxTiles.
        void layTiles() noexcept
        {
            uint32_t left = spanList[0].left;
            uint32_t top = spanList[0].top;
            uint32_t right = spanList[0].right;
            uint32_t bottom = spanList[0].bottom;
            for (uint32_t i = 1; i < spanTotal; ++i)
            {
                left = (std::min)(left, spanList[i].left);
                top = (std::min)(top, spanList[i].top);
                right = (std::max)(right, spanList[i].right);
                bottom = (std::max)(bottom, spanList[i].bottom);
            }
            tiles = OverlayGrid{ .x = left, .y = top, .width = right - left, .height = bottom - top };
            tiles.tileShift = kSmallestTileShift;
            while (true)
            {
                tiles.columns = ((tiles.width - 1) >> tiles.tileShift) + 1;
                tiles.rows = ((tiles.height - 1) >> tiles.tileShift) + 1;
                if (uint64_t(tiles.columns) * tiles.rows <= kMaxTiles)
                {
                    return;
                }
                ++tiles.tileShift;
            }
        }

    public:

        OverlayTiles()
            : spanList(kMaxSpans)
            , spanQuads(kMaxSpans)
            , startList(kMaxTiles + 1)
            , refList(kMaxRefs)
        {
        }

        // Roztridi obdelniky od zacatku quads a vrati, kolik jich zpracoval -
        // vic, nez se vejde, se kresli dalsim volanim od tohoto mista. width a
        // height = viditelna cast viewportu. Prazdny vysledek (spanCount 0) =
        // zadny z nich neni videt.
        uint32_t build(const OverlayQuad* quads, uint32_t count, uint32_t width, uint32_t height) noexcept
        {
            refTotal = 0;
            uint32_t processed = collectSpans(quads, count, width, height);
            if (spanTotal == 0)
            {
                return processed;
            }
            layTiles();

            const uint32_t tileCount = tiles.columns * tiles.rows;
            std::fill_n(startList.begin(), tileCount + 1, 0u);
            for (uint32_t i = 0; i < spanTotal; ++i)
            {
                const uint32_t needed = tilesOf(spanList[i]).count();
                if (refTotal + needed > kMaxRefs)
                {
                    processed = spanQuads[i];   // tento a dalsi az priste
                    spanTotal = i;
                    break;
                }
                refTotal += needed;
                forEachTile(spanList[i], [this](uint32_t tile) { ++startList[tile + 1]; });
            }
            for (uint32_t tile = 0; tile < tileCount; ++tile)
            {
                startList[tile + 1] += startList[tile];
            }
            // startList[t] tu slouzi jako misto dalsiho zaznamu; nakonec ukazuje
            // na konec dlazdice, tedy na zacatek dalsi
            for (uint32_t i = 0; i < spanTotal; ++i)
            {
                forEachTile(spanList[i], [this, i](uint32_t tile) { refList[startList[tile]++] = i; });
            }
            for (uint32_t tile = tileCount; tile > 0; --tile)
            {
                startList[tile] = startList[tile - 1];
            }
            startList[0] = 0;
            return processed;
        }

        const OverlayGrid& grid() const noexcept
        {
            return tiles;
        }

        const OverlaySpan* spans() const noexcept
        {
            return spanList.data();
        }

        uint32_t spanCount() const noexcept
        {
            return spanTotal;
        }

        const uint32_t* starts() const noexcept
        {
            return startList.data();
        }

        uint32_t startCount() const noexcept
        {
            return tiles.columns * tiles.rows + 1;
        }

        const uint32_t* refs() const noexcept
        {
            return refList.data();
        }

        uint32_t refCount() const noexcept
        {
            return refTotal;
        }
    };

}
