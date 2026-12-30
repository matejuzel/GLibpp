// Testy orezavani trojuhelniku (ClipTriangle.h).
//
// Clipper je sdileny GLIB_HD kod - na GPU bezi tataz matematika. Protoze testy
// CUDA nespousteji vubec, je tohle JEDINE misto, kde je orezavaci cast kernelu
// vubec overena. Testy proto pracuji primo v clip space, bez kamery a projekce.

#include "TestRunner.h"
#include "ClipTriangle.h"
#include "ProjectAxes.h"
#include "ProjectVertex.h"
#include "VertexNormal.h"

#include <bit>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <string>

using namespace GLibpp::Render;

namespace
{

    ClipVertex cv(float x, float y, float z, float w, uint32_t key,
                  float u = 0.0f, float v = 0.0f)
    {
        return ClipVertex{ x, y, z, w, u, v, key };
    }

    bool bitEqual(float a, float b)
    {
        return std::bit_cast<uint32_t>(a) == std::bit_cast<uint32_t>(b);
    }

    // bitova shoda geometrie i atributu (klic se zamerne neporovnava - stejny
    // bod muze v jednom polygonu vzniknout rezem a v druhem byt puvodni)
    bool bitEqualVertex(const ClipVertex& a, const ClipVertex& b)
    {
        return bitEqual(a.x, b.x) && bitEqual(a.y, b.y)
            && bitEqual(a.z, b.z) && bitEqual(a.w, b.w)
            && bitEqual(a.u, b.u) && bitEqual(a.v, b.v);
    }

    bool insideAllPlanes(const ClipVertex& p, float eps = 1e-4f)
    {
        for (uint32_t pl = 0; pl < kClipPlaneCount; ++pl)
        {
            if (clipPlaneDistance(pl, p) < -eps)
            {
                return false;
            }
        }
        return true;
    }

    uint32_t countGenerated(const ClipVertex* poly, uint32_t n)
    {
        uint32_t g = 0;
        for (uint32_t i = 0; i < n; ++i)
        {
            if (poly[i].key == kClipKeyGenerated)
            {
                ++g;
            }
        }
        return g;
    }

    bool polyContains(const ClipVertex* poly, uint32_t n, const ClipVertex& q)
    {
        for (uint32_t i = 0; i < n; ++i)
        {
            if (bitEqualVertex(poly[i], q))
            {
                return true;
            }
        }
        return false;
    }

    // Spolecna matematika obou backendu (Registr-7). Cisla jsou presne dvojkove zlomky.
    void testSharedGeometry()
    {
        using GLibppTests::check;
        const ScreenArea area{ 10.0f, 20.0f, 64.0f, 32.0f };
        const auto project = [&area](float x, float y, float z, float w, uint32_t& oc)
        {
            return projectVertex({ x, y, z, w, 0.0f, 0.0f, 0.0f }, area, oc);
        };
        uint32_t oc = 1;
        const ScreenVertex inside = project(1.0f, 1.0f, -1.0f, 2.0f, oc);
        check(oc == 0 && inside.x == 58.0f && inside.y == 28.0f && inside.z == -0.5f && inside.invW == 0.5f,
            "promitnuti: deleni w, y dolu, posun viewportu, 1/w");
        const ScreenVertex left = project(-4.0f, 0.0f, 0.0f, 2.0f, oc);
        check(oc == kClipOutLeft && left.x == -22.0f && left.invW == 0.5f, "promitnuti: vrchol vedle jehlanu se promitne taky");
        const ScreenVertex behind = project(3.0f, 5.0f, -7.0f, -2.0f, oc);
        check(oc != 0 && behind.x == 3.0f && behind.y == 5.0f && behind.z == -7.0f && behind.invW == 0.0f,
            "promitnuti: vrchol za okem zustane v clip space a ma invW 0");

        const float a[3] = { 1.0f, 1.0f, 1.0f }, b[3] = { 5.0f, 1.0f, 1.0f }, c[3] = { 1.0f, 3.0f, 1.0f };
        const VertexNormal front = flatNormal(a, b, c), back = flatNormal(a, c, b), none = flatNormal(a, a, c);
        check(front.x == 0.0f && front.y == 0.0f && front.z == 1.0f && back.z == -1.0f,
            "plocha normala: jednotkova, na strane, odkud jdou vrcholy proti smeru hodin");
        check(none.x == 0.0f && none.y == 0.0f && none.z == 0.0f, "plocha normala zdegenerovaneho trojuhelniku je nulova");

        // osy: jednotkova projekce, viewport 64 x 32 na (10, 20)
        DrawingState drawingState;
        drawingState.setView(Mtx4::Identity());
        drawingState.setProjection(Mtx4::Identity());
        drawingState.setViewport({ 10, 20, 64, 32 });
        AxisLine lines[kMaxAxisLines];
        const auto is = [](const AxisLine& l, int x0, int y0, int x1, int y1, uint32_t color)
        {
            return l.x0 == x0 && l.y0 == y0 && l.x1 == x1 && l.y1 == y1 && l.color == color;
        };
        check(projectAxes(drawingState, Mtx4::Scaling(0.5f), lines) == 3 && is(lines[0], 42, 36, 58, 36, 0xFFFF0000)
            && is(lines[1], 42, 36, 42, 28, 0xFF00FF00) && is(lines[2], 42, 36, 42, 36, 0xFF0000FF),
            "osy: X, Y, Z z pocatku transformace, kazda svou barvou");
        check(projectAxes(drawingState, Mtx4::Translation(0.5f, 0.0f, 0.0f), lines) == 3 && is(lines[0], 58, 36, 74, 36, 0xFFFF0000),
            "osy: co presahuje pres okraj, se na nem usekne");
        check(projectAxes(drawingState, Mtx4::Translation(-1.5f, 0.0f, 0.0f), lines) == 1 && is(lines[0], 10, 36, 26, 36, 0xFFFF0000),
            "osy: neviditelne se vynechaji, z castecne videne zbyde konec uvnitr");
        check(projectAxes(drawingState, Mtx4::Translation(0.0f, 0.0f, 5.0f), lines) == 0, "osy: mimo hloubku zaberu nezbyde zadna");

        // perspektiva: za okem je w zaporne (90 stupnu, pomer 1, blizka rovina 1)
        drawingState.setProjection(Mtx4::Perspective(1.57079633f, 1.0f, 1.0f, 100.0f));
        check(projectAxes(drawingState, Mtx4::Translation(0.0f, 0.0f, 5.0f), lines) == 0, "osy: za okem nezbyde zadna");
        const uint32_t seen = projectAxes(drawingState, Mtx4::Translation(0.0f, 0.5f, -2.0f) * Mtx4::Scaling(4.0f), lines);
        const auto near1 = [](int value, int expected) { return std::abs(value - expected) <= 1; };
        check(seen == 3 && lines[2].color == 0xFF0000FF && near1(lines[2].x0, 42) && near1(lines[2].y0, 32)
            && near1(lines[2].x1, 42) && near1(lines[2].y1, 28), "osy: osa vedouci za oko konci na blizke rovine");
    }

}

namespace GLibppTests
{

    void runClippingTests()
    {
        ClipVertex poly[kClipMaxVerts];

        // ---------------------------------------------------------------
        section("Clipping - outcode");

        check(clipOutcode(0.0f, 0.0f, 0.0f, 1.0f) == 0,
              "vrchol uprostred frustumu ma outcode 0");

        check((clipOutcode(-2.0f, 0.0f, 0.0f, 1.0f) & kClipOutLeft) != 0,
              "x < -w nastavi bit Left");
        check((clipOutcode(2.0f, 0.0f, 0.0f, 1.0f) & kClipOutRight) != 0,
              "x > w nastavi bit Right");
        check(clipOutcode(0.0f, -2.0f, 0.0f, 1.0f) == kClipOutBottom,
              "y < -w nastavi prave bit Bottom");
        check(clipOutcode(0.0f, 2.0f, 0.0f, 1.0f) == kClipOutTop,
              "y > w nastavi prave bit Top");
        check(clipProjectable(-1.0f, 1.0f) && !clipProjectable(-1.5f, 1.0f) && !clipProjectable(0.0f, 0.0f),
              "clipProjectable: na near rovine ano, za ni a s w = 0 ne");
        check((clipOutcode(0.0f, 0.0f, -2.0f, 1.0f) & kClipOutNear) != 0,
              "z < -w nastavi bit Near");
        check((clipOutcode(0.0f, 0.0f, 2.0f, 1.0f) & kClipOutFar) != 0,
              "z > w nastavi bit Far");

        check((clipOutcode(0.0f, 0.0f, 0.0f, 0.0f) & kClipOutDegenerate) != 0,
              "w == 0 nastavi bit Degenerate");

        // NaN musi vyjit jako VENKU - proto jsou testy v clipOutcode pozitivni
        {
            const float nan = std::numeric_limits<float>::quiet_NaN();
            check(clipOutcode(nan, 0.0f, 0.0f, 1.0f) != 0,
                  "NaN souradnice vyjde jako venku (ne jako uvnitr)");
            // NaN nevyhovi zadne mezi sve osy, takze trojuhelnik s NaN vrcholem
            // a zbytkem za jednou rovinou se zamitne cely (clipper NaN nesnese)
            check((clipOutcode(nan, 0.0f, 0.0f, 1.0f) & (kClipOutLeft | kClipOutRight)) == (kClipOutLeft | kClipOutRight)
                && (clipOutcode(0.0f, nan, 0.0f, 1.0f) & (kClipOutBottom | kClipOutTop)) == (kClipOutBottom | kClipOutTop),
                  "NaN je venku vuci obema rovinam sve osy");
        }

        // trivialni zamitnuti pres AND - vsechny tri za toutez rovinou
        {
            const uint32_t a = clipOutcode(-5.0f, 0.0f, 0.0f, 1.0f);
            const uint32_t b = clipOutcode(-6.0f, 0.5f, 0.0f, 1.0f);
            const uint32_t c = clipOutcode(-7.0f, -0.5f, 0.0f, 1.0f);
            check((a & b & c) != 0, "tri vrcholy vlevo od frustumu: AND != 0 (zamitnuto)");

            const uint32_t d = clipOutcode(5.0f, 0.0f, 0.0f, 1.0f);
            check((a & d) == 0, "vrchol vlevo a vrchol vpravo: AND == 0 (nezamitat)");
        }

        // ---------------------------------------------------------------
        section("Clipping - trivialni pripady");

        // NaN, nekonecno a obrovske souradnice: trojuhelnik se zahodi (Chyba-9);
        // velke, ale pouzitelne se oriznou a vysledek je konecny
        {
            const float bad[] = { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                                  -std::numeric_limits<float>::infinity(), 1e31f, -1e31f };
            int kept = 0;
            for (float value : bad)
            {
                for (int vertex = 0; vertex < 3; ++vertex)
                {
                    for (float ClipVertex::* coord : { &ClipVertex::x, &ClipVertex::y, &ClipVertex::z, &ClipVertex::w })
                    {
                        ClipVertex in[3] = { cv(0.0f, 0.0f, 0.0f, 1.0f, 0), cv(0.5f, 0.0f, 0.1f, 1.0f, 1), cv(0.0f, 0.5f, 0.2f, 1.0f, 2) };
                        in[vertex].*coord = value;
                        if (clipTriangle(in, poly) != 0)
                        {
                            ++kept;
                        }
                    }
                }
            }
            // rychla cesta clipper obchazi: outcode 0 smi mit jen pouzitelny vrchol
            const float inf = std::numeric_limits<float>::infinity();
            check(clipOutcode(inf, 0.0f, 0.0f, inf) != 0 && clipOutcode(0.0f, 0.0f, 0.0f, 1e31f) != 0
                && clipOutcode(0.0f, 0.0f, 0.0f, 1e30f) == 0,
                "nekonecne nebo obrovske w neprojde rychlou cestou jako uvnitr");
            check(kept == 0, "trojuhelnik s NaN, nekonecnem nebo obrovskou souradnici se zahodi (proslo " + std::to_string(kept) + ")");

            const ClipVertex big[3] = { cv(0.0f, 0.0f, 0.0f, 1.0f, 0), cv(1e29f, 0.0f, 0.1f, 1.0f, 1), cv(0.0f, -1e29f, 0.2f, 1.0f, 2) };
            const uint32_t n = clipTriangle(big, poly);
            bool finite = n >= 3 && n <= kClipMaxVerts;
            for (uint32_t i = 0; finite && i < n; ++i)
            {
                finite = std::isfinite(poly[i].x) && std::isfinite(poly[i].y) && std::isfinite(poly[i].z) && std::isfinite(poly[i].w);
            }
            check(finite, "velke, ale pouzitelne souradnice se oriznou na konecne vrcholy");
        }

        {
            const ClipVertex in[3] = {
                cv(0.0f, 0.0f, 0.0f, 1.0f, 0, 0.25f, 0.75f),
                cv(0.5f, 0.0f, 0.1f, 1.0f, 1, 0.50f, 0.10f),
                cv(0.0f, 0.5f, 0.2f, 1.0f, 2, 0.90f, 0.30f),
            };
            const uint32_t n = clipTriangle(in, poly);

            check(n == 3, "trojuhelnik cely uvnitr zustava trojuhelnikem (n = " + std::to_string(n) + ")");
            check(n == 3 && bitEqualVertex(poly[0], in[0])
                         && bitEqualVertex(poly[1], in[1])
                         && bitEqualVertex(poly[2], in[2]),
                  "vrcholy prosly bitove nezmenene");
            check(n == 3 && poly[0].key == 0 && poly[1].key == 1 && poly[2].key == 2,
                  "klice vrcholu zustaly zachovane");
        }

        {
            // cely za near rovinou (z + w < 0 pro vsechny)
            const ClipVertex in[3] = {
                cv(0.0f, 0.0f, -3.0f, 1.0f, 0),
                cv(0.5f, 0.0f, -4.0f, 1.0f, 1),
                cv(0.0f, 0.5f, -5.0f, 1.0f, 2),
            };
            check(clipTriangle(in, poly) == 0, "trojuhelnik cely za near rovinou se zahodi");
        }

        {
            // vsechny vrcholy s neposlouzitelnym w -> rovina MinW je vyhodi
            const ClipVertex in[3] = {
                cv(0.0f, 0.0f, 0.5f, 0.0f, 0),
                cv(0.1f, 0.0f, 0.5f, 0.0f, 1),
                cv(0.0f, 0.1f, 0.5f, 0.0f, 2),
            };
            check(clipTriangle(in, poly) == 0, "degenerovane w (0) se zahodi rovinou MinW");
        }

        // ---------------------------------------------------------------
        section("Clipping - rez near rovinou");

        {
            // A a C pred near (d = 1), B za ni (d = -1) -> t = 0.5 presne
            const ClipVertex in[3] = {
                cv(0.0f, 0.0f,  0.0f, 1.0f, 0, 0.0f, 0.0f),
                cv(1.0f, 0.0f, -2.0f, 1.0f, 1, 1.0f, 0.0f),
                cv(0.0f, 1.0f,  0.0f, 1.0f, 2, 0.0f, 1.0f),
            };
            const uint32_t n = clipTriangle(in, poly);

            check(n == 4, "jeden vrchol za near rovinou -> ctyruhelnik (n = " + std::to_string(n) + ")");
            check(countGenerated(poly, n) == 2, "vznikly presne dva nove vrcholy");

            bool allInside = true;
            bool onNear = true;
            bool wPositive = true;
            for (uint32_t i = 0; i < n; ++i)
            {
                allInside = allInside && insideAllPlanes(poly[i]);
                wPositive = wPositive && (poly[i].w > kClipMinW);
                if (poly[i].key == kClipKeyGenerated)
                {
                    onNear = onNear && nearlyEqual(poly[i].z + poly[i].w, 0.0f);
                }
            }
            check(allInside, "vsechny vrcholy vysledku splnuji vsechny roviny");
            check(onNear, "generovane vrcholy lezi presne na near rovine");
            check(wPositive, "vsechny vrcholy vysledku maji w > kClipMinW");

            // atributy se lerpuji linearne v clip space; pri t = 0.5 je to stred
            const ClipVertex* gen = nullptr;
            for (uint32_t i = 0; i < n; ++i)
            {
                if (poly[i].key == kClipKeyGenerated && nearlyEqual(poly[i].y, 0.0f))
                {
                    gen = &poly[i];
                }
            }

            check(gen != nullptr && nearlyEqual(gen->u, 0.5f),
                  "UV generovaneho vrcholu na hrane A-B je stred (u = 0,5)");
            check(gen != nullptr && nearlyEqual(gen->x, 0.5f),
                  "pozice generovaneho vrcholu na hrane A-B je stred (x = 0,5)");
        }

        {
            // dva vrcholy za near rovinou -> zase trojuhelnik, ale jiny
            const ClipVertex in[3] = {
                cv(0.0f, 0.0f,  0.0f, 1.0f, 0),
                cv(1.0f, 0.0f, -2.0f, 1.0f, 1),
                cv(0.0f, 1.0f, -2.0f, 1.0f, 2),
            };
            const uint32_t n = clipTriangle(in, poly);
            check(n == 3, "dva vrcholy za near rovinou -> zase trojuhelnik (n = " + std::to_string(n) + ")");
            check(countGenerated(poly, n) == 2, "z toho dva vrcholy nove");
        }

        // ---------------------------------------------------------------
        section("Clipping - praskliny na sdilene hrane");

        {
            // Sdilena hrana P-Q protina near rovinu; t vychazi 1/3, tedy cislo,
            // ktere se ve floatu nevyjadri presne - presne ten pripad, kdy
            // A + (B-A)*t a B + (A-B)*(1-t) daji ruzne posledni bity.
            const ClipVertex P = cv(0.37f, 0.61f,  0.0f, 1.0f, 5, 0.13f, 0.29f);
            const ClipVertex Q = cv(-1.29f, 2.03f, -3.0f, 1.0f, 2, 0.71f, 0.83f);

            const float dP = clipPlaneDistance(kClipPlaneNear, P);   //  1
            const float dQ = clipPlaneDistance(kClipPlaneNear, Q);   // -2

            const ClipVertex forward = clipIntersect(P, Q, dP, dQ);
            const ClipVertex backward = clipIntersect(Q, P, dQ, dP);

            check(bitEqualVertex(forward, backward),
                  "prusecik hrany je BITOVE stejny bez ohledu na smer pruchodu");

            // a totez na urovni celych trojuhelniku: dva sousede sdileji hranu
            // P-Q, kazdy ji ale prochazi opacnym smerem
            const ClipVertex R = cv(1.50f, -0.40f, 0.10f, 1.0f, 9, 0.05f, 0.95f);
            const ClipVertex S = cv(-1.10f, 1.70f, 0.05f, 1.0f, 7, 0.55f, 0.45f);

            const ClipVertex triA[3] = { P, Q, R };
            const ClipVertex triB[3] = { Q, P, S };

            ClipVertex polyA[kClipMaxVerts];
            ClipVertex polyB[kClipMaxVerts];
            const uint32_t nA = clipTriangle(triA, polyA);
            const uint32_t nB = clipTriangle(triB, polyB);

            check(nA >= 3 && nB >= 3, "oba sousedni trojuhelniky neco vykresli");
            check(polyContains(polyA, nA, forward) && polyContains(polyB, nB, forward),
                  "oba sousede vyrobili na sdilene hrane TYZ bod (zadna prasklina)");
        }

        {
            // Ma predchozi test vubec zuby? Projedeme spoustu nahodnych hran
            // a spocitame, u kolika by se NAIVNI (nekanonicky) vzorec rozesel.
            // Kdyby to bylo nula, test prasklin by nic nedokazoval.
            uint32_t seed = 987654321u;
            auto rnd = [&seed](float lo, float hi)
            {
                seed = seed * 1664525u + 1013904223u;
                const float t = float((seed >> 8) & 0xFFFFFFu) / float(0xFFFFFFu);
                return lo + (hi - lo) * t;
            };

            uint32_t canonicalDiff = 0;
            uint32_t naiveDiff = 0;

            for (uint32_t iter = 0; iter < 2000u; ++iter)
            {
                const ClipVertex A = cv(rnd(-3.0f, 3.0f), rnd(-3.0f, 3.0f),
                                        rnd(0.0f, 2.0f), 1.0f, 2u * iter,
                                        rnd(0.0f, 1.0f), rnd(0.0f, 1.0f));
                const ClipVertex B = cv(rnd(-3.0f, 3.0f), rnd(-3.0f, 3.0f),
                                        rnd(-5.0f, -1.5f), 1.0f, 2u * iter + 1u,
                                        rnd(0.0f, 1.0f), rnd(0.0f, 1.0f));

                const float dA = clipPlaneDistance(kClipPlaneNear, A);
                const float dB = clipPlaneDistance(kClipPlaneNear, B);

                if (!bitEqualVertex(clipIntersect(A, B, dA, dB),
                                    clipIntersect(B, A, dB, dA)))
                {
                    ++canonicalDiff;
                }

                // naivne: lerp v tom poradi, v jakem hrana zrovna prijde
                if (!bitEqualVertex(clipLerp(A, B, dA / (dA - dB)),
                                    clipLerp(B, A, dB / (dB - dA))))
                {
                    ++naiveDiff;
                }
            }

            check(canonicalDiff == 0,
                  "kanonicky prusecik je symetricky na vsech 2000 hranach");
            check(naiveDiff > 0,
                  "naivni vzorec by se rozesel u " + std::to_string(naiveDiff)
                  + " z 2000 hran - test prasklin ma zuby");
        }

        // ---------------------------------------------------------------
        section("Clipping - guard band");

        {
            // vrchol daleko mimo obrazovku, ale pred near rovinou: guard rovina
            // ho stahne zpet, aby fixed-point souradnice v rasterizeru nepretekly
            const ClipVertex in[3] = {
                cv(500.0f, 0.0f, 0.0f, 1.0f, 0),
                cv(0.5f,  0.0f, 0.0f, 1.0f, 1),
                cv(0.0f,  0.5f, 0.0f, 1.0f, 2),
            };
            const uint32_t n = clipTriangle(in, poly);

            check(n >= 3 && n <= kClipMaxVerts, "polygon zustal v mezich (n = " + std::to_string(n) + ")");

            float maxAbsX = 0.0f;
            for (uint32_t i = 0; i < n; ++i)
            {
                const float ndc = std::fabs(poly[i].x / poly[i].w);
                if (ndc > maxAbsX)
                {
                    maxAbsX = ndc;
                }
            }
            check(maxAbsX <= kClipGuard + 1e-3f,
                  "zadny vrchol nepresahuje guard band (max |x/w| = " + std::to_string(maxAbsX) + ")");
        }

        // ---------------------------------------------------------------
        section("Clipping - invarianty na nahodnych trojuhelnicich");

        {
            uint32_t seed = 20260829u;
            auto rnd = [&seed](float lo, float hi)
            {
                seed = seed * 1664525u + 1013904223u;
                const float t = float((seed >> 8) & 0xFFFFFFu) / float(0xFFFFFFu);
                return lo + (hi - lo) * t;
            };

            bool boundsOk = true;
            bool planesOk = true;
            bool wOk = true;
            bool fastPathOk = true;
            uint32_t clipped = 0;

            for (uint32_t iter = 0; iter < 500; ++iter)
            {
                ClipVertex in[3];
                for (uint32_t k = 0; k < 3; ++k)
                {
                    in[k] = cv(rnd(-4.0f, 4.0f), rnd(-4.0f, 4.0f), rnd(-4.0f, 4.0f),
                               rnd(-1.0f, 3.0f), k, rnd(0.0f, 1.0f), rnd(0.0f, 1.0f));
                }

                const uint32_t n = clipTriangle(in, poly);

                if (!(n == 0 || (n >= 3 && n <= kClipMaxVerts)))
                {
                    boundsOk = false;
                }

                for (uint32_t i = 0; i < n; ++i)
                {
                    if (!insideAllPlanes(poly[i], 1e-3f))
                    {
                        planesOk = false;
                    }
                    if (!(poly[i].w > 0.0f))
                    {
                        wOk = false;
                    }
                }

                // trojuhelnik uvnitr vsech rovin musi projit beze zmeny
                if (insideAllPlanes(in[0], 0.0f) && insideAllPlanes(in[1], 0.0f)
                    && insideAllPlanes(in[2], 0.0f))
                {
                    if (n != 3 || !bitEqualVertex(poly[0], in[0])
                        || !bitEqualVertex(poly[1], in[1])
                        || !bitEqualVertex(poly[2], in[2]))
                    {
                        fastPathOk = false;
                    }
                }
                else if (n > 0)
                {
                    ++clipped;
                }
            }

            check(boundsOk, "pocet vrcholu vzdy 0 nebo 3..kClipMaxVerts");
            check(planesOk, "kazdy vystupni vrchol splnuje vsechny roviny");
            check(wOk, "kazdy vystupni vrchol ma kladne w (deleni je bezpecne)");
            check(fastPathOk, "trojuhelnik uvnitr vsech rovin projde bitove nezmeneny");
            check(clipped > 0, "sada opravdu obsahovala orezavane pripady (" + std::to_string(clipped) + ")");
        }

        section("Promitani, plocha normala a osy (sdilene DIB a CUDA)");
        testSharedGeometry();
    }

}
