// 2D pres obraz (Funkce-76, Funkce-78): pravidla pixelu (stred, poradi, orez,
// obrazek) a rozdeleni obdelniku do dlazdic, podle ktereho kresli CUDA. Karta
// tu neni: kresleni po dlazdicich napodobi test a vysledek musi byt presne
// tentyz obraz, jaky nakresli DIB obdelnik po obdelniku.

#define NOMINMAX          // jinak makra min/max z windows.h rozbiji std::min/std::max
#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "GeometryInputDIB.h"
#include "Overlay.h"
#include "OverlayDIB.h"
#include "OverlayTiles.h"
#include "RenderTargetDIB.h"
#include "Viewport.h"

#include "TestRunner.h"

namespace
{

    using namespace GLibpp::Render;
    using GLibppTests::check;

    constexpr uint32_t kBlack = 0xFF000000u;

    struct Picture
    {
        RenderTargetDIB target;

        Picture(uint32_t width, uint32_t height)
            : target(RenderTargetDescriptor::FramebufferRGBA32bit(width, height))
        {
            std::fill_n(target.framebuffer, size_t(width) * height, kBlack);
        }

        uint32_t at(uint32_t x, uint32_t y) const
        {
            return target.framebuffer[size_t(y) * target.descriptor.width + x];
        }
    };

    OverlayQuad quadOf(float left, float top, float right, float bottom, float r, float g, float b, float a)
    {
        return OverlayQuad{ left, top, right, bottom, 0.0f, 0.0f, 1.0f, 1.0f, { r, g, b, a } };
    }

    // Nakresli obdelniky tak, jak to dela kernel CUDA; vraci pocet kol.
    uint32_t drawByTiles(Picture& picture, const Viewport& viewport, const TextureView& image, const std::vector<OverlayQuad>& quads)
    {
        const uint32_t width = (std::min)(viewport.width, picture.target.descriptor.width - viewport.x);
        const uint32_t height = (std::min)(viewport.height, picture.target.descriptor.height - viewport.y);
        OverlayTiles tiles;
        uint32_t rounds = 0;
        uint32_t done = 0;
        const uint32_t count = uint32_t(quads.size());
        while (done < count)
        {
            const uint32_t processed = tiles.build(quads.data() + done, count - done, width, height);
            if (processed == 0)
            {
                return 0;   // zacyklilo by se
            }
            done += processed;
            ++rounds;
            if (tiles.spanCount() == 0)
            {
                continue;
            }
            const OverlayTileView view{
                .grid = tiles.grid(),
                .spans = tiles.spans(),
                .starts = tiles.starts(),
                .refs = tiles.refs(),
                .image = image.pixels,
                .imageWidth = image.width,
                .imageHeight = image.height,
            };
            for (uint32_t y = view.grid.y; y < view.grid.y + view.grid.height; ++y)
            {
                for (uint32_t x = view.grid.x; x < view.grid.x + view.grid.width; ++x)
                {
                    uint32_t& pixel = picture.target.framebuffer[size_t(viewport.y + y) * picture.target.descriptor.width + viewport.x + x];
                    pixel = overlayPixelColor(view, x, y, pixel);
                }
            }
        }
        return rounds;
    }

    bool same(const Picture& a, const Picture& b)
    {
        const size_t count = size_t(a.target.descriptor.width) * a.target.descriptor.height;
        return std::equal(a.target.framebuffer, a.target.framebuffer + count, b.target.framebuffer);
    }

    void testPixelRules()
    {
        Picture picture(16, 12);
        const Viewport viewport{ 2, 1, 10, 8 };
        const TextureView none;
        // stredy pixelu jsou v polovinach: 1,5 az 3,5 pokryva pixely 1 a 2
        const OverlayQuad red = quadOf(1.5f, 2.0f, 3.5f, 4.0f, 1.0f, 0.0f, 0.0f, 1.0f);
        OverlayDIB::draw(picture.target, viewport, none, &red, 1);
        check(picture.at(3, 3) == 0xFFFF0000u && picture.at(4, 4) == 0xFFFF0000u, "2D: obdelnik pokryje pixely, jejichz stred v nem lezi");
        check(picture.at(2, 3) == kBlack && picture.at(5, 3) == kBlack && picture.at(3, 2) == kBlack && picture.at(3, 5) == kBlack,
            "2D: pixely se stredem mimo obdelnik zustanou");

        const OverlayQuad huge = quadOf(-100.0f, -100.0f, 100.0f, 100.0f, 0.0f, 0.0f, 1.0f, 1.0f);
        OverlayDIB::draw(picture.target, viewport, none, &huge, 1);
        check(picture.at(2, 1) == 0xFF0000FFu && picture.at(11, 8) == 0xFF0000FFu, "2D: obdelnik vetsi nez viewport ho vyplni cely");
        check(picture.at(1, 1) == kBlack && picture.at(12, 8) == kBlack && picture.at(2, 0) == kBlack && picture.at(11, 9) == kBlack,
            "2D: mimo viewport se nekresli");

        // obrazek 2 x 2 na ctyrech pixelech, kazdy texel jednou
        const uint32_t texels[4] = { 0xFFFF0000u, 0xFF00FF00u, 0x00FFFFFFu, 0xFFFFFFFFu };
        const TextureView image{ .pixels = texels, .width = 2, .height = 2 };
        Picture tiny(4, 4);
        const OverlayQuad white = quadOf(1.0f, 1.0f, 3.0f, 3.0f, 1.0f, 1.0f, 1.0f, 1.0f);
        OverlayDIB::draw(tiny.target, Viewport{ 0, 0, 4, 4 }, image, &white, 1);
        check(tiny.at(1, 1) == 0xFFFF0000u && tiny.at(2, 1) == 0xFF00FF00u && tiny.at(2, 2) == 0xFFFFFFFFu,
            "2D: obrazek lezi levym hornim rohem v rohu obdelniku");
        check(tiny.at(1, 2) == kBlack, "2D: pruhledny texel nic nezmeni");
    }

    void testPixelCentre()
    {
        // 1,75 az 3,25: lezi v nem jen stred pixelu 2, pixelu 1 a 3 se jen dotyka
        Picture picture(6, 6);
        const OverlayQuad quad = quadOf(1.75f, 1.75f, 3.25f, 3.25f, 1.0f, 0.0f, 0.0f, 1.0f);
        OverlayDIB::draw(picture.target, Viewport{ 0, 0, 6, 6 }, TextureView{}, &quad, 1);
        bool onlyCentre = true;
        for (uint32_t y = 0; y < 6; ++y)
        {
            for (uint32_t x = 0; x < 6; ++x)
            {
                const uint32_t expected = x == 2 && y == 2 ? 0xFFFF0000u : kBlack;
                onlyCentre = onlyCentre && picture.at(x, y) == expected;
            }
        }
        check(onlyCentre, "2D: pixel, ktereho se obdelnik jen dotyka, zustane");
    }

    void testNegativeCoordinates()
    {
        // u od -1,5 do -0,5 pres 4 pixely a 4 texely: obrazek se opakuje i do
        // zaporu, takze zacina v polovine - texely 2, 3, 0, 1
        const uint32_t texels[4] = { 0xFF000010u, 0xFF000020u, 0xFF000030u, 0xFF000040u };
        const TextureView image{ .pixels = texels, .width = 4, .height = 1 };
        Picture picture(4, 1);
        OverlayQuad quad = quadOf(0.0f, 0.0f, 4.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f);
        quad.u0 = -1.5f;
        quad.u1 = -0.5f;
        OverlayDIB::draw(picture.target, Viewport{ 0, 0, 4, 1 }, image, &quad, 1);
        check(picture.at(0, 0) == texels[2] && picture.at(1, 0) == texels[3] && picture.at(2, 0) == texels[0] && picture.at(3, 0) == texels[1],
            "2D: obrazek se opakuje i pro zaporne souradnice");
    }

    void testTilesMatchOneByOne()
    {
        // tri tisice ruzne velkych obdelniku pres sebe: poradi je videt vsude
        std::vector<OverlayQuad> quads;
        uint32_t seed = 12345;
        const auto next = [&seed](uint32_t limit)
        {
            seed = seed * 1664525u + 1013904223u;
            return float((seed >> 8) % limit);
        };
        for (uint32_t i = 0; i < 3000; ++i)
        {
            const float size = i % 50 == 0 ? 300.0f : 24.0f;
            const float left = next(420) - 40.0f + 0.25f;
            const float top = next(280) - 40.0f + 0.75f;
            OverlayQuad quad = quadOf(left, top, left + 1.0f + next(uint32_t(size)), top + 1.0f + next(uint32_t(size)),
                next(256) / 255.0f, next(256) / 255.0f, next(256) / 255.0f, 0.25f + next(192) / 255.0f);
            quad.u1 = 2.0f;             // obrazek se opakuje
            quad.v0 = 1.0f;             // a je prevraceny
            quad.v1 = 0.0f;
            quads.push_back(quad);
        }
        std::vector<uint32_t> texels;
        for (uint32_t i = 0; i < 8 * 5; ++i)
        {
            texels.push_back((i % 7 * 42u) << 24 | i * 0x050301u);
        }
        const Viewport viewport{ 13, 7, 330, 220 };
        for (const TextureView& image : { TextureView{}, TextureView{ .pixels = texels.data(), .width = 8, .height = 5 } })
        {
            Picture expected(360, 240);
            Picture tiled(360, 240);
            OverlayDIB::draw(expected.target, viewport, image, quads.data(), uint32_t(quads.size()));
            const uint32_t rounds = drawByTiles(tiled, viewport, image, quads);
            check(rounds > 1 && same(expected, tiled),
                image.pixels ? "2D po dlazdicich: obrazky vyjdou presne jako po jednom" : "2D po dlazdicich: plochy vyjdou presne jako po jednom");
        }
    }

    void testTileLimits()
    {
        OverlayTiles tiles;
        const OverlayQuad outside = quadOf(-20.0f, 0.0f, -10.0f, 10.0f, 1.0f, 1.0f, 1.0f, 1.0f);
        check(tiles.build(&outside, 1, 100, 100) == 1 && tiles.spanCount() == 0, "2D po dlazdicich: co neni videt, se zpracuje a nekresli");

        const std::vector<OverlayQuad> screens(100, quadOf(0.0f, 0.0f, 7680.0f, 4320.0f, 1.0f, 1.0f, 1.0f, 0.5f));
        uint32_t done = 0;
        uint32_t spans = 0;
        bool withinLimits = true;
        while (done < screens.size())
        {
            const uint32_t processed = tiles.build(screens.data() + done, uint32_t(screens.size()) - done, 7680, 4320);
            if (processed == 0)
            {
                break;
            }
            done += processed;
            spans += tiles.spanCount();
            withinLimits = withinLimits && tiles.startCount() <= OverlayTiles::kMaxTiles + 1 && tiles.refCount() <= OverlayTiles::kMaxRefs
                && tiles.starts()[tiles.startCount() - 1] == tiles.refCount();
        }
        check(done == screens.size() && spans == screens.size() && withinLimits,
            "2D po dlazdicich: sto ploch pres obrazovku 8K se rozdeli na casti a zadna se neztrati");
    }

}

void GLibppTests::runOverlayTests()
{
    section("2D pres obraz");
    testPixelRules();
    testPixelCentre();
    testNegativeCoordinates();
    testTilesMatchOneByOne();
    testTileLimits();
}
