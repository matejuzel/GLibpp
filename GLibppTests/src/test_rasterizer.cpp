// Rasterizace: exclusive pokryti (top-left fill rule), subpixel presnost, depth test.
//
// Tenhle soubor hlida invariant, na kterem stoji fixed-point rasterizer:
// pixel na hrane sdilene dvema trojuhelniky patri PRESNE JEDNOMU z nich.
// Kdyby se rasterizer vratil k float hranovym funkcim nebo k celociselnym
// souradnicim vrcholu, testy nize spadnou (viz CLAUDE.md).

#define NOMINMAX          // jinak makra min/max z windows.h rozbiji std::min/std::max
#include <windows.h>

#include <cmath>
#include <vector>
#include <algorithm>
#include <stdexcept>
#include <string>

#include "RenderTargetDescriptor.h"
#include "RasterizerDIB.h"

#include "TestRunner.h"

using GLibpp::Render::RasterizerDIB;
using GLibpp::Render::RenderTargetDIB;
using GLibpp::Render::RenderTargetDescriptor;

namespace
{

    constexpr int W = 40;
    constexpr int H = 40;

    struct Tri
    {
        float x0, y0, z0, x1, y1, z1, x2, y2, z2;
    };

    void clearColor(RenderTargetDIB& t, uint32_t c)
    {
        std::fill_n(t.framebuffer, size_t(W) * H, c);
    }

    // vykresli jeden trojuhelnik do cisteho targetu a vrati masku zasazenych pixelu
    std::vector<uint8_t> coverage(RenderTargetDIB& t, const Tri& tr)
    {
        clearColor(t, 0u);
        RasterizerDIB::drawTriangle(t, nullptr,
            tr.x0, tr.y0, tr.z0, tr.x1, tr.y1, tr.z1, tr.x2, tr.y2, tr.z2,
            0xFFFFFFFF, false);

        std::vector<uint8_t> m(size_t(W) * H, 0);
        for (size_t i = 0; i < m.size(); ++i)
        {
            m[i] = t.framebuffer[i] ? 1 : 0;
        }
        return m;
    }

    // Ctverec [x0,x1) x [y0,y1) rozdeleny diagonalou na dva trojuhelniky musi
    // pokryt PRESNE ty pixely, jejichz stred lezi ve ctverci - zadny dvakrat,
    // zadny vynechany. Ocekavany rozsah: px od ceil(x0-0.5) do ceil(x1-0.5)-1
    // (leva/horni hrana patri dovnitr, prava/dolni ne = top-left fill rule).
    void testQuadTiling(RenderTargetDIB& t, float x0, float y0, float x1, float y1, const std::string& label)
    {
        const Tri a{ x0, y0, 0.0f,  x1, y0, 0.0f,  x1, y1, 0.0f };
        const Tri b{ x0, y0, 0.0f,  x1, y1, 0.0f,  x0, y1, 0.0f };

        const std::vector<uint8_t> ma = coverage(t, a);
        const std::vector<uint8_t> mb = coverage(t, b);

        const int pxLo = int(std::ceil(x0 - 0.5f));
        const int pxHi = int(std::ceil(x1 - 0.5f)) - 1;
        const int pyLo = int(std::ceil(y0 - 0.5f));
        const int pyHi = int(std::ceil(y1 - 0.5f)) - 1;

        int both = 0, missing = 0, outside = 0, covered = 0;

        for (int y = 0; y < H; ++y)
        {
            for (int x = 0; x < W; ++x)
            {
                const size_t i = size_t(y) * W + x;
                const bool inA = ma[i] != 0;
                const bool inB = mb[i] != 0;
                const bool expected = (x >= pxLo && x <= pxHi && y >= pyLo && y <= pyHi);

                if (inA && inB)
                {
                    ++both;                  // dvojite pokryti
                }
                if (expected && !inA && !inB)
                {
                    ++missing; // mezera
                }
                if (!expected && (inA || inB))
                {
                    ++outside;
                }
                if (inA || inB)
                {
                    ++covered;
                }
            }
        }

        const int expectedCount = (pxHi - pxLo + 1) * (pyHi - pyLo + 1);

        GLibppTests::check(both == 0, label + ": zadny pixel dvakrat (nalezeno " + std::to_string(both) + ")");
        GLibppTests::check(missing == 0, label + ": zadna mezera (nalezeno " + std::to_string(missing) + ")");
        GLibppTests::check(outside == 0, label + ": nic mimo ctverec (nalezeno " + std::to_string(outside) + ")");
        GLibppTests::check(covered == expectedCount,
            label + ": pokryto " + std::to_string(covered) + " pixelu, ocekavano " + std::to_string(expectedCount));
    }

    // Vejir trojuhelniku kolem stredu (jako vicko valce) - vsechny sdilene hrany
    // pod libovolnymi uhly, nic se nesmi kreslit dvakrat.
    void testFanNoOverlap(RenderTargetDIB& t)
    {
        const int segments = 12;
        const float cx = 20.0f, cy = 20.0f, r = 15.0f;

        std::vector<int> hits(size_t(W) * H, 0);

        for (int s = 0; s < segments; ++s)
        {
            const float a0 = 6.2831853f * float(s) / float(segments);
            const float a1 = 6.2831853f * float(s + 1) / float(segments);

            const Tri tr{
                cx, cy, 0.0f,
                cx + r * std::cos(a0), cy + r * std::sin(a0), 0.0f,
                cx + r * std::cos(a1), cy + r * std::sin(a1), 0.0f
            };

            const std::vector<uint8_t> m = coverage(t, tr);
            for (size_t i = 0; i < hits.size(); ++i)
            {
                hits[i] += m[i];
            }
        }

        int doubled = 0, total = 0;
        for (int h : hits)
        {
            if (h > 1)
            {
                ++doubled;
            }
            if (h > 0)
            {
                ++total;
            }
        }

        GLibppTests::check(doubled == 0,
            "vejir " + std::to_string(segments) + " segmentu: zadny pixel dvakrat (nalezeno "
            + std::to_string(doubled) + ", pokryto " + std::to_string(total) + ")");
        GLibppTests::check(total > 500, "vejir: pokryti je neprazdne a rozumne velke");
    }

    // Subpixelovy posun musi menit pokryti - kdyby se vrcholy zaokrouhlovaly na
    // cele pixely, oba posuny by daly totozny vysledek.
    void testSubpixelShift(RenderTargetDIB& t)
    {
        const Tri base{ 5.0f, 5.0f, 0.0f, 25.0f, 5.0f, 0.0f, 5.0f, 25.0f, 0.0f };
        const Tri shifted{ 5.3f, 5.0f, 0.0f, 25.3f, 5.0f, 0.0f, 5.3f, 25.0f, 0.0f };

        const std::vector<uint8_t> mb = coverage(t, base);
        const std::vector<uint8_t> ms = coverage(t, shifted);

        GLibppTests::check(mb != ms,
            "subpixelovy posun 0,3 px meni pokryti (vrcholy nejsou snapnute na cele pixely)");
    }

    // Mrizka ma krok 1/256 px: hrana presne na stredu pixelu ho jeste pokryva
    // (leva hrana patri dovnitr), posunuta o jediny krok uz ne.
    void testSubpixelStep(RenderTargetDIB& t)
    {
        auto coversPixel5 = [&](float left)
        {
            return coverage(t, { left, 5.0f, 0.0f, 30.0f, 5.0f, 0.0f, left, 30.0f, 0.0f })[size_t(10) * W + 5] != 0;
        };
        GLibppTests::check(coversPixel5(5.5f), "leva hrana na stredu pixelu ho pokryva");
        GLibppTests::check(!coversPixel5(5.5f + 1.0f / 256.0f), "leva hrana o 1/256 px za stredem uz pixel nepokryva");
    }

    // Poradi vrcholu nerozhoduje: obracene vinuti da stejne pokryti i hloubku.
    // Hloubka je rovina vrcholu vzorkovana ve STREDU pixelu.
    void testWindingAndDepthPlane(RenderTargetDIB& t, RenderTargetDIB& depth)
    {
        auto planeZ = [](float x, float y) { return x / 128.0f + y / 64.0f - 0.5f; };
        struct P
        {
            float x, y;
        };
        const P a{ 4.0f, 4.0f }, b{ 36.0f, 4.0f }, c{ 4.0f, 36.0f };

        auto draw = [&](P p, P q, P r)
        {
            clearColor(t, 0u);
            std::fill(depth.depthbuffer.begin(), depth.depthbuffer.end(), 1.0f);
            RasterizerDIB::drawTriangle(t, &depth, p.x, p.y, planeZ(p.x, p.y),
                q.x, q.y, planeZ(q.x, q.y), r.x, r.y, planeZ(r.x, r.y), 0xFFFFFFFF, false);
        };
        auto depthMatches = [&]()
        {
            int covered = 0;
            for (int y = 0; y < H; ++y)
            {
                for (int x = 0; x < W; ++x)
                {
                    const size_t i = size_t(y) * W + x;
                    if (t.framebuffer[i] == 0)
                    {
                        continue;
                    }
                    ++covered;
                    if (!GLibppTests::nearlyEqual(depth.depthbuffer[i], planeZ(x + 0.5f, y + 0.5f), 1e-4f))
                    {
                        return false;
                    }
                }
            }
            return covered > 300;
        };

        draw(a, b, c);
        const std::vector<uint32_t> forward(t.framebuffer, t.framebuffer + size_t(W) * H);
        GLibppTests::check(depthMatches(), "hloubka je rovina vrcholu ve stredu pixelu");
        draw(a, c, b);
        GLibppTests::check(std::equal(forward.begin(), forward.end(), t.framebuffer),
            "obracene vinuti pokryva tytez pixely");
        GLibppTests::check(depthMatches(), "obracene vinuti ma stejnou hloubku");
    }

    // Trojuhelnik pres okraj targetu: kresli se jen uvnitr, nic nepretece do
    // sousedniho radku.
    void testTargetEdges(RenderTargetDIB& t)
    {
        auto columnsUsed = [&](const Tri& tr, int from, int to)
        {
            const std::vector<uint8_t> m = coverage(t, tr);
            int n = 0;
            for (int y = 0; y < H; ++y)
            {
                for (int x = from; x < to; ++x)
                {
                    n += m[size_t(y) * W + x];
                }
            }
            return n;
        };
        const Tri right{ 30.0f, 5.0f, 0.0f, 60.0f, 5.0f, 0.0f, 30.0f, 35.0f, 0.0f };
        GLibppTests::check(columnsUsed(right, 30, W) > 100 && columnsUsed(right, 0, 30) == 0,
            "trojuhelnik pres pravy okraj se nakresli jen v targetu");
        const Tri left{ -20.0f, 5.0f, 0.0f, 10.0f, 5.0f, 0.0f, -20.0f, 35.0f, 0.0f };
        GLibppTests::check(columnsUsed(left, 0, 10) > 30 && columnsUsed(left, 10, W) == 0,
            "trojuhelnik pres levy okraj se nakresli jen v targetu");
    }

    void testWireframe(RenderTargetDIB& t)
    {
        clearColor(t, 0u);
        RasterizerDIB::drawTriangle(t, nullptr, 5.0f, 5.0f, 0.0f, 25.0f, 5.0f, 0.0f, 5.0f, 25.0f, 0.0f, 0xFFFFFFFF, true);
        auto at = [&](int x, int y) { return t.framebuffer[size_t(y) * W + x] != 0; };
        GLibppTests::check(at(15, 5) && at(15, 15) && at(5, 15), "drateny trojuhelnik ma vsechny tri hrany");
        GLibppTests::check(!at(9, 9), "drateny trojuhelnik nema vypln");
    }

    // Depth test: blizsi trojuhelnik vyhrava nezavisle na poradi kresleni.
    void testDepthOrder(RenderTargetDIB& t, RenderTargetDIB& depth)
    {
        const Tri nearTri{ 5.0f, 5.0f, -0.5f, 30.0f, 5.0f, -0.5f, 5.0f, 30.0f, -0.5f };
        const Tri farTri { 5.0f, 5.0f,  0.5f, 30.0f, 5.0f,  0.5f, 5.0f, 30.0f,  0.5f };

        const uint32_t nearColor = 0xFF00FF00;
        const uint32_t farColor = 0xFFFF0000;

        auto drawPair = [&](const Tri& first, uint32_t c1, const Tri& second, uint32_t c2) -> uint32_t
            {
                clearColor(t, 0u);
                std::fill_n(depth.depthbuffer.data(), depth.depthbuffer.size(), 1.0f);

                RasterizerDIB::drawTriangle(t, &depth, first.x0, first.y0, first.z0,
                    first.x1, first.y1, first.z1, first.x2, first.y2, first.z2, c1, false);
                RasterizerDIB::drawTriangle(t, &depth, second.x0, second.y0, second.z0,
                    second.x1, second.y1, second.z1, second.x2, second.y2, second.z2, c2, false);

                return t.framebuffer[size_t(10) * W + 10]; // bod uvnitr obou
            };

        GLibppTests::check(drawPair(nearTri, nearColor, farTri, farColor) == nearColor,
            "depth: blizsi prvni, vzdalenejsi druhy -> zustane blizsi");
        GLibppTests::check(drawPair(farTri, farColor, nearTri, nearColor) == nearColor,
            "depth: vzdalenejsi prvni, blizsi druhy -> prekresli ho blizsi");
        GLibppTests::check(drawPair(nearTri, nearColor, nearTri, farColor) == nearColor,
            "depth: pri stejne hloubce zustane prvni (mensi vyhrava, ne mensi nebo rovna)");
    }

}

namespace GLibppTests
{

    void runRasterizerTests()
    {
        section("Rasterizace (RasterizerDIB)");

        try
        {
            RenderTargetDIB target(RenderTargetDescriptor::FramebufferRGBA32bit(W, H));
            RenderTargetDIB depth(RenderTargetDescriptor::Depthbuffer32F(W, H));

            check(depth.isDepthUsable(), "depth target je alokovany a pouzitelny");
            check(depth.framebuffer == nullptr, "depth target nema pixely barvy");
            check(target.framebuffer != nullptr, "barevny target ma pixely");

            testQuadTiling(target, 2.0f, 2.0f, 12.0f, 12.0f, "ctverec na celych pixelech");
            testQuadTiling(target, 2.5f, 2.5f, 12.5f, 12.5f, "ctverec presne na stredech pixelu");
            testQuadTiling(target, 2.25f, 3.75f, 12.25f, 13.75f, "ctverec na zlomkovych souradnicich");
            testQuadTiling(target, 6.1f, 4.9f, 31.7f, 28.3f, "vetsi ctverec, zlomkove souradnice");

            testFanNoOverlap(target);
            testSubpixelShift(target);
            testSubpixelStep(target);
            testWindingAndDepthPlane(target, depth);
            testTargetEdges(target);
            testWireframe(target);
            testDepthOrder(target, depth);
        }
        catch (const std::exception& e)
        {
            check(false, std::string("vyjimka pri tvorbe targetu: ") + e.what());
        }
    }

}
