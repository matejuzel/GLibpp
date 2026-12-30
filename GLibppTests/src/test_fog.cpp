// Mlha (Funkce-25): vypocet podle vzdalenosti a podle vysky, od prikazu draw
// listu az po pixel. Ocekavanou tloustku mlhy pocita test sam: polohu bodu z
// geometrie pohledu a hustotu numerickym souctem podel paprsku.

#define NOMINMAX          // jinak makra min/max z windows.h rozbiji std::min/std::max
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "GuardedBackendDIB.h"
#include "DrawCommand.h"
#include "Fog.h"
#include "MeshFactory.h"
#include "ResourceManager.h"

#include "TestRunner.h"

namespace
{

    namespace Assets = GLibpp::Assets;
    namespace Core = GLibpp::Core;
    namespace Geometry = GLibpp::Geometry;
    namespace Render = GLibpp::Render;
    using Assets::FragmentShaderId;
    using GLibppTests::check;

    constexpr uint32_t W = 320, H = 240;
    const Core::Color kSurface(200, 40, 0), kFog(0, 100, 250);

    // ohnisko 1,5 x 2 s posunutym stredem obrazu (cleny 0,25 a -0,125)
    Mtx4 projection()
    {
        return Mtx4(1.5f, 0.0f, 0.25f, 0.0f,
                    0.0f, 2.0f, -0.125f, 0.0f,
                    0.0f, 0.0f, -1.0f, -2.0f,
                    0.0f, 0.0f, -1.0f, 0.0f);
    }

    // sklopeni dolu (cos 0,96, sin 0,28) a potom naklon do strany o tyz uhel:
    // smer nahoru ma ve view space vsechny tri slozky (-0,2688; 0,9216; 0,28)
    Mtx4 tilted()
    {
        return Mtx4(0.96f, -0.2688f, 0.0784f, 0.0f,
                    0.28f, 0.9216f, -0.2688f, 0.0f,
                    0.0f, 0.28f, 0.96f, 0.0f,
                    0.0f, 0.0f, 0.0f, 1.0f);
    }

    constexpr double kEyeHeight = 5.0;

    // smer ve view space (hloubka 1) a jeho svetova slozka Y
    struct Ray
    {
        double x, y, z, worldY;
    };

    // paprsek stredem pixelu viewportu (vx, vy, vw, vh) pro projection() a tilted()
    Ray rayOf(int x, int y, double vx, double vy, double vw, double vh)
    {
        const double ndcX = (x + 0.5 - vx) / vw * 2.0 - 1.0, ndcY = 1.0 - (y + 0.5 - vy) / vh * 2.0;
        // clip.x = 1.5 X + 0.25 Z, clip.y = 2 Y - 0.125 Z, w = -Z = 1
        const Ray r{ (ndcX + 0.25) / 1.5, (ndcY - 0.125) / 2.0, -1.0, 0.0 };
        return { r.x, r.y, r.z, -0.2688 * r.x + 0.9216 * r.y + 0.28 * r.z };   // svetova Y = druhy sloupec rotace
    }

    Render::DrawingState fogDrawingState()
    {
        Render::DrawingState drawingState;
        drawingState.setViewport({ 0, 0, W, H });
        drawingState.setProjection(projection());
        drawingState.setView(tilted() * Mtx4::Translation(-3.0f, float(-kEyeHeight), 7.0f));
        drawingState.fogColor = kFog;
        return drawingState;
    }

    // mnozstvi mlhy podel usecky delky length ze stredu kamery, vyska roste o
    // rise: soucet po dilcich
    double integrated(double density, double base, double falloff, double length, double rise, double bend = 0.0)
    {
        constexpr int kSteps = 4000;
        double sum = 0.0;
        for (int i = 0; i < kSteps; ++i)
        {
            const double s = (i + 0.5) / kSteps;
            sum += std::exp(-(kEyeHeight + rise * s + bend * s * s - base) / falloff);
        }
        return 1.0 - std::exp(-density * length * sum / kSteps);
    }

    void testFogAmount()
    {
        Render::DrawingState drawingState = fogDrawingState();
        double worst = 0.0, worstHeight = 0.0;
        double least = 1.0, most = 0.0;
        for (const int x : { 0, 100, 319 })
        {
            for (const int y : { 0, 32, 70, 239 })   // radek 32 je kolem vodorovneho smeru
            {
                for (const double depth : { 0.5, 6.0, 40.0 })
                {
                    const Ray r = rayOf(x, y, 0, 0, W, H);
                    const double length = depth * std::sqrt(r.x * r.x + r.y * r.y + 1.0);
                    drawingState.fogDensity = 0.05f;
                    drawingState.fogFalloff = 0.0f;
                    drawingState.fogBase = 0.0f;
                    worst = std::max(worst, std::fabs(Render::fogAmount(drawingState.fog(), x, y, float(1.0 / depth)) - (1.0 - std::exp(-0.05 * length))));
                    for (const double falloff : { 0.8, 4.0, 5000.0 })
                    {
                        for (const double base : { -2.0, 5.0, 9.0 })
                        {
                            drawingState.fogFalloff = float(falloff);
                            drawingState.fogBase = float(base);
                            const double amount = Render::fogAmount(drawingState.fog(), x, y, float(1.0 / depth));
                            worstHeight = std::max(worstHeight, std::fabs(amount - integrated(0.05, base, falloff, length, depth * r.worldY)));
                            least = std::min(least, amount);
                            most = std::max(most, amount);
                        }
                    }
                }
            }
        }
        check(worst < 1e-4, "mlha: podle skutecne vzdalenosti, ne podle hloubky (odchylka " + std::to_string(worst) + ")");
        check(worstHeight < 1e-4 && least < 0.01 && most > 0.95,
            "mlha podle vysky: souhlasi se souctem podel paprsku (odchylka " + std::to_string(worstHeight) + ")");

        // presne vodorovny paprsek: hustota je vsude stejna
        Render::Fog level;
        level.density = 0.1f;
        level.invFalloff = 0.5f;
        level.cameraLevel = 1.0f;
        level.cameraExp = std::exp(-1.0f);
        check(std::fabs(Render::fogAmount(level, 0, 0, 1.0f / 8.0f) - (1.0 - std::exp(-0.1 * 8.0 * std::exp(-1.0)))) < 1e-5,
            "mlha podle vysky: vodorovny paprsek");

        // kamera i bod hluboko pod zakladnou nebo vysoko nad ni: v rozsahu
        bool finite = true;
        drawingState.fogFalloff = 0.01f;
        for (const float base : { -1e6f, 1e6f, 5.0f })
        {
            for (const float depth : { 0.01f, 1.0f, 1e6f })
            {
                drawingState.fogBase = base;
                const float amount = Render::fogAmount(drawingState.fog(), 10, 200, 1.0f / depth);
                finite = finite && amount >= 0.0f && amount <= 1.0f;
            }
        }
        check(finite, "mlha podle vysky: extremni vysky daji porad 0..1");
        drawingState.fogBase = 1e6f;
        check(Render::fogAmount(drawingState.fog(), 10, 200, 1.0f) == 1.0f, "mlha podle vysky: hluboko pod zakladnou neni videt nic");

        // Zakriveny povrch: bod lezici na nem ma vysku 0, i kdyz je pod rovinou.
        // Paprsek dolu protne povrch y = -bend * vodorovna^2.
        drawingState = fogDrawingState();
        drawingState.fogDensity = 0.05f;
        drawingState.fogFalloff = 4.0f;
        constexpr double kBend = 0.005;
        drawingState.fogGroundBend = float(kBend);
        const Ray r = rayOf(160, 150, 0, 0, W, H);
        const double length1 = std::sqrt(r.x * r.x + r.y * r.y + 1.0);
        const double flat2 = length1 * length1 - r.worldY * r.worldY;
        const double q = r.worldY * r.worldY - 4.0 * kBend * flat2 * kEyeHeight;   // 5 + t Y + bend t^2 flat2 = 0
        const double depth = (-r.worldY - std::sqrt(q)) / (2.0 * kBend * flat2);
        const double onSurface = Render::fogAmount(drawingState.fog(), 160, 150, float(1.0 / depth));
        check(q > 0.0 && std::fabs(onSurface - integrated(0.05, 0.0, 4.0, depth * length1, depth * r.worldY, kBend * depth * depth * flat2)) < 0.01,
            "mlha podle vysky: se zakrivenou zemi se vyska meri od jejiho povrchu");
        drawingState.fogGroundBend = 0.0f;
        check(std::fabs(Render::fogAmount(drawingState.fog(), 160, 150, float(1.0 / depth))
            - integrated(0.05, 0.0, 4.0, depth * length1, depth * r.worldY)) < 2e-3, "mlha podle vysky: bez poklesu zeme se meri od roviny");

        drawingState.setProjection(Mtx4::Identity());
        check(drawingState.fog().density == 0.0f, "mlha: s neperspektivni projekci se nekresli");
        check(Render::DrawingState{}.fog() == Render::Fog{}, "mlha: vychozi stav je bez mlhy");
    }

    void testFogPixels()
    {
        Render::GuardedBackendDIB backend;
        Assets::ResourceManager resources;
        Render::DrawingState drawingState = backend.createDrawingState();
        drawingState.framebufferHandle = backend.targetCreate(Render::RenderTargetDescriptor::FramebufferRGBA32bit(W, H));
        drawingState.depthbufferHandle = backend.targetCreate(Render::RenderTargetDescriptor::Depthbuffer32F(W, H));
        const Assets::MeshHandle wall = resources.meshRegister(Geometry::MeshFactory::CreateQuad(200.0f));
        const Assets::MeshHandle ball = resources.meshRegister(Geometry::MeshFactory::CreateSphere(2.0f, 12));
        for (const auto h : { wall, ball })
        {
            backend.meshRegister(h, resources.meshGet(h));
        }

        const auto draw = [&](Assets::MeshHandle mesh, float z, FragmentShaderId shader, bool wired)
        {
            drawingState.clearColor = Core::Color(0, 0, 0, 0);
            backend.clear(drawingState);
            drawingState.fragmentShader = shader;
            backend.drawMesh(drawingState, mesh, Mtx4::Translation(0.0f, 0.0f, z), kSurface, wired);
            const uint32_t* fb = backend.targetGet(drawingState.framebufferHandle).framebuffer;
            return std::vector<uint32_t>(fb, fb + size_t(W) * H);
        };

        // stena kolma k pohledu v hloubce 20 v posunutem viewportu
        drawingState.setProjection(projection());
        drawingState.setViewport({ 40, 30, 240, 160 });
        drawingState.fogColor = kFog;
        drawingState.fogDensity = 0.03f;
        const std::vector<uint32_t> image = draw(wall, -20.0f, FragmentShaderId::Solid, false);
        double worst = 0.0;
        int center = 0, corner = 0;
        for (int y = 30; y < 190; ++y)
        {
            for (int x = 40; x < 280; ++x)
            {
                const Ray r = rayOf(x, y, 40, 30, 240, 160);
                const double k = 1.0 - std::exp(-0.03 * 20.0 * std::sqrt(r.x * r.x + r.y * r.y + 1.0));
                const uint32_t p = image[size_t(y) * W + x];
                const int red = int((p >> 16) & 0xFF), green = int((p >> 8) & 0xFF), blue = int(p & 0xFF);
                worst = std::max({ worst, std::fabs(red - 200.0 * (1.0 - k)), std::fabs(green - (40.0 + 60.0 * k)), std::fabs(blue - 250.0 * k) });
                if (p >> 24 != 0xFF)
                {
                    worst = 1000.0;
                }
                if (x == 120 && y == 105)
                {
                    center = blue;
                }
                if (x == 279 && y == 30)
                {
                    corner = blue;
                }
            }
        }
        check(worst < 2.5, "mlha: pixely steny maji barvu podle sve vzdalenosti (odchylka " + std::to_string(worst) + ")");
        check(corner > center + 10, "mlha: roh rovne steny je dal nez jeji stred, takze je mlhavejsi");

        // Kazdy shader ma v tabulce s mlhou sve misto: skoro nulova mlha
        // obraz nezmeni, husta ho cely prekryje. Vypln i obrys.
        drawingState.setViewport({ 0, 0, W, H });
        for (uint32_t id = 0; id < uint32_t(FragmentShaderId::Count); ++id)
        {
            for (const bool wired : { false, true })
            {
                const auto shader = static_cast<FragmentShaderId>(id);
                drawingState.fogDensity = 0.0f;
                const auto plain = draw(ball, -6.0f, shader, wired);
                drawingState.fogDensity = 1e-9f;
                const auto thin = draw(ball, -6.0f, shader, wired);
                drawingState.fogDensity = 1e3f;
                const auto dense = draw(ball, -6.0f, shader, wired);
                size_t covered = 0, hidden = 0;
                for (size_t i = 0; i < plain.size(); ++i)
                {
                    if (plain[i] == 0)
                    {
                        continue;
                    }
                    ++covered;
                    if ((dense[i] & 0xFFFFFFu) == (kFog.toRGBA() & 0xFFFFFFu))
                    {
                        ++hidden;
                    }
                }
                check(thin == plain && covered > 100 && hidden == covered,
                    "mlha: shader " + std::to_string(id) + (wired ? " (obrys)" : "") + " kresli totez, jen zahalene");
            }
        }
    }

    // Kresleni bez mlhy nesmi jit pres obal Fogged: obraz by byl stejny, jen pomalejsi.
    void testFogChoice()
    {
        Render::DrawingState drawingState = fogDrawingState();
        check(!Render::fogEnabled(drawingState.fog()), "mlha: bez prikazu se kresli shadery bez obalu");
        drawingState.fogDensity = 0.01f;
        check(Render::fogEnabled(drawingState.fog()), "mlha: s hustotou se kresli shadery s mlhou");
        bool distinct = true;
        for (uint32_t id = 0; id < uint32_t(FragmentShaderId::Count); ++id)
        {
            const auto shader = static_cast<FragmentShaderId>(id);
            distinct = distinct && Render::RasterizerDIB::fragmentFunction(shader, false) != Render::RasterizerDIB::fragmentFunction(shader, true);
        }
        check(distinct, "mlha: kazdy shader ma variantu bez mlhy a s mlhou");
    }

    void testFogCommands()
    {
        Render::DrawList list(4);
        const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
        const auto last = [&list]
        {
            const auto p = list.begin()->fog;
            list.reset();
            return p;
        };

        list.setFog(kFog, 0.25f);
        const auto plain = last();
        check(plain.density == 0.25f && plain.falloff == 0.0f && plain.color.toRGBA() == kFog.toRGBA(), "setFog: hustota a barva, bez vysky");
        list.setHeightFog(kFog, 0.25f, -3.0f, 8.0f, 0.125f);
        const auto height = last();
        check(height.density == 0.25f && height.base == -3.0f && height.falloff == 8.0f && height.groundBend == 0.125f, "setHeightFog: hustota, zakladna, pokles s vyskou a pokles zeme");

        bool off = true;
        for (const float bad : { nan, inf, -inf, -1.0f, 0.0f })
        {
            list.setFog(kFog, bad);
            off = off && last().density == 0.0f;
            list.setHeightFog(kFog, bad, 0.0f, 1.0f);
            off = off && last().density == 0.0f;
            list.setHeightFog(kFog, 1.0f, 0.0f, bad);
            off = off && last().density == 0.0f;
        }
        for (const float bad : { nan, inf })
        {
            list.setHeightFog(kFog, 1.0f, bad, 1.0f);
            off = off && last().density == 0.0f;
            list.setHeightFog(kFog, 1.0f, 0.0f, 1.0f, bad);
            off = off && last().density == 0.0f;
        }
        check(off, "mlha: neplatny parametr = bez mlhy");
    }

}

namespace GLibppTests
{

    void runFogTests()
    {
        section("Mlha");
        testFogAmount();
        testFogPixels();
        testFogChoice();
        testFogCommands();
    }

}
