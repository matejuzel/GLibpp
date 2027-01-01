// Stiny smeroveho svetla (backlog Funkce-41): pasma zaberu v mape
// (Render::ShadowMap) a prehrani commandu DrawList::castShadows. Obraz stinu
// zkousi BackendScenes.h na OpenGL a Direct3D 12.

#include "TestRunner.h"

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "Contract.h"
#include "DrawCommand.h"
#include "DrawListSubmit.h"
#include "MeshFactory.h"
#include "ResourceManager.h"
#include "ShadowMap.h"
#include "VertexEarthCurvature.h"
#include "VertexProgram.h"

using namespace GLibpp;
using GLibppTests::check;
using Render::ShadowMap;

namespace ShadowTest
{

    constexpr float kFov = 1.0f, kAspect = 16.0f / 9.0f, kDistance = 160.0f;
    const Mtx4 kProjection = Mtx4::Perspective(kFov, kAspect, 0.1f, 2000.0f);

    Mtx4 viewFrom(const Vec4& eye, float yaw, float pitch)
    {
        const Vec4 ahead(std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch), 0.0f);
        return Mtx4::LookAt(eye, Vec4(eye.x + ahead.x, eye.y + ahead.y, eye.z + ahead.z, 1.0f), Vec4(0.0f, 1.0f, 0.0f, 0.0f));
    }

    ShadowMap fitted(const Mtx4& view, const Vec4& light, const Render::ShadowSettings& settings = { .distance = kDistance }, uint32_t size = 4096)
    {
        ShadowMap s;
        s.map = Render::TargetHandle{ 1, 1 };
        check(ShadowMap::fit(s, view, kProjection, light, settings, size), "stiny: pasma jdou spocitat");
        return s;
    }

    // Kazdy bod zaberu do dosahu musi lezet uvnitr nektereho pasma, i s okrajem.
    void testCoverage(const Render::ShadowSettings& settings)
    {
        const float tanY = std::tan(kFov * 0.5f), tanX = tanY * kAspect;
        int missing = 0, points = 0, badDepth = 0;
        for (const Vec4& light : { Vec4(0.3f, 0.8f, 0.2f, 0.0f), Vec4(0.0f, 1.0f, 0.0f, 0.0f), Vec4(-5.0f, 0.3f, 2.0f, 0.0f), Vec4(0.0f, -1.0f, 0.0f, 0.0f) })
        {
            for (const float yaw : { 0.0f, 1.1f, 3.9f })
            {
                const Mtx4 view = viewFrom(Vec4(812.0f, 57.0f, -1430.0f, 1.0f), yaw, -0.4f);
                const ShadowMap s = fitted(view, light, settings, 1024);
                const Mtx4 toWorld = [&]   // kamera -> svet
                {
                    Mtx4 m = Mtx4::Identity();
                    const Vec4 eye(812.0f, 57.0f, -1430.0f, 1.0f);
                    for (int r = 0; r < 3; ++r)
                    {
                        for (int c = 0; c < 3; ++c)
                        {
                            m.at(r, c) = view.at(c, r);
                        }
                    }
                    m.at(0, 3) = eye.x;
                    m.at(1, 3) = eye.y;
                    m.at(2, 3) = eye.z;
                    return m;
                }();
                for (int d = 1; d <= 20; ++d)
                {
                    for (int x = -2; x <= 2; ++x)
                    {
                        for (int y = -2; y <= 2; ++y)
                        {
                            const float z = kDistance * float(d) / 20.0f;
                            const Vec4 p = toWorld * Vec4(tanX * z * float(x) * 0.5f, tanY * z * float(y) * 0.5f, -z, 1.0f);
                            ++points;
                            bool inside = false;
                            for (uint32_t i = 0; i < s.count && !inside; ++i)
                            {
                                const Vec4 c = s.lightProjection(i) * (s.lightView(i) * p);
                                // i s odsazenim po normale a mistem na mekky okraj (Mesh.frag)
                                const float edge = 1.0f - 2.0f * (ShadowMap::kEdgeTexels + 1.5f * settings.bias) / float(s.tileSize)
                                    - s.softReach() / s.cascades[i].radius;
                                inside = std::fabs(c.x) <= edge && std::fabs(c.y) <= edge;
                                if (inside && !(std::fabs(c.z) < 1.0f))
                                {
                                    ++badDepth;
                                }
                            }
                            missing += !inside;
                        }
                    }
                }
            }
        }
        check(missing == 0 && points > 5000 && badDepth == 0, "stiny: pasma kryji cely zaber do dosahu (chybi " + std::to_string(missing) + ")");
    }

    // Pohyb a otoceni kamery smi pasmo posunout jen o cele trojice texelu.
    void testStable()
    {
        const Vec4 light(0.4f, 0.7f, -0.3f, 0.0f);
        const ShadowMap a = fitted(viewFrom(Vec4(10.0f, 5.0f, 20.0f, 1.0f), 0.3f, -0.2f), light);
        const ShadowMap b = fitted(viewFrom(Vec4(10.37f, 5.21f, 19.4f, 1.0f), 0.71f, 0.1f), light);
        bool same = true, whole = true, moved = false;
        for (uint32_t i = 0; i < ShadowMap::kMaxCascades; ++i)
        {
            const float texel = 3.0f * 2.0f * a.cascades[i].radius / float(a.tileSize);   // vzorek 3 x 3 (Funkce-50)
            same = same && a.cascades[i].radius == b.cascades[i].radius;
            for (const float shift : { (b.cascades[i].x - a.cascades[i].x) / texel, (b.cascades[i].y - a.cascades[i].y) / texel })
            {
                whole = whole && std::fabs(shift - std::round(shift)) < 0.02f;
                moved = moved || std::fabs(shift) > 0.5f;
            }
        }
        check(same && whole && moved, "stiny: s kamerou se pasma posouvaji po trojicich texelu a nemeni velikost");
        check(a.cascades[0].radius < 0.2f * a.cascades[3].radius, "stiny: blizke pasmo je mnohem podrobnejsi");
    }

    // Slunce se otaci porad. Daleko od pocatku sveta se poloha blizkeho bodu
    // vuci texelum smi za snimek pohnout jen nepatrne, jinak stiny blikaji.
    void testTurningLight()
    {
        const Mtx4 view = viewFrom(Vec4(2400.0f, 80.0f, -1900.0f, 1.0f), 0.3f, -0.2f);
        const Vec4 p(2403.0f, 74.0f, -1908.0f, 1.0f);
        float worst = 0.0f, before[2] = {};
        for (int frame = 0; frame < 120; ++frame)
        {
            const float angle = 0.9f + float(frame) * 7.3e-5f;   // den za 24 minut, 60 snimku za sekundu
            const ShadowMap s = fitted(view, Vec4(std::cos(angle), std::sin(angle), 0.35f, 0.0f));
            const Vec4 c = s.lightProjection(0) * (s.lightView(0) * p);
            const float at[2] = { c.x * 0.5f * float(s.tileSize), c.y * 0.5f * float(s.tileSize) };
            for (int k = 0; k < 2 && frame > 0; ++k)
            {
                const float d = at[k] - before[k];
                worst = std::fmax(worst, std::fabs(d - std::round(d)));
            }
            before[0] = at[0];
            before[1] = at[1];
        }
        check(worst < 0.12f, "stiny: otaceni slunce texely nerozhazi (" + std::to_string(worst) + " texelu za snimek)");
    }

    // Zaber proti svetlu: i nejvzdalenejsi roh ma hloubku v mape. Za vrstvou
    // by podle smazane mapy vysel ve stinu.
    void testDepthReach()
    {
        const Vec4 eye(10.0f, 50.0f, 20.0f, 1.0f);
        const Mtx4 view = viewFrom(eye, 0.4f, 0.0f);
        const float reach = 2000.0f;
        bool inside = true;
        for (const float side : { -1.0f, 1.0f })
        {
            const ShadowMap s = fitted(view, Vec4(side * std::sin(0.4f), 0.02f, -side * std::cos(0.4f), 0.0f), { .distance = reach });
            for (int x = -1; x <= 1; ++x)
            {
                for (int y = -1; y <= 1; ++y)
                {
                    for (const float z : { 0.1f, reach })
                    {
                        const float px = float(x) * z * std::tan(kFov * 0.5f) * kAspect, py = float(y) * z * std::tan(kFov * 0.5f);
                        const Vec4 p(eye.x + view.at(0, 0) * px + view.at(1, 0) * py - view.at(2, 0) * z, eye.y + view.at(0, 1) * px + view.at(1, 1) * py - view.at(2, 1) * z,
                                     eye.z + view.at(0, 2) * px + view.at(1, 2) * py - view.at(2, 2) * z, 1.0f);
                        for (const auto& c : s.cascades)
                        {
                            inside = inside && std::fabs(s.cascades[0].axes.toward.x * p.x + s.cascades[0].axes.toward.y * p.y + s.cascades[0].axes.toward.z * p.z - c.z) < s.depthHalf;
                        }
                    }
                }
            }
        }
        check(inside, "stiny: hloubka mapy pojme cely zaber i proti svetlu");
    }

    void testCasters()
    {
        const Vec4 eye(100.0f, 10.0f, 50.0f, 1.0f);
        const ShadowMap s = fitted(viewFrom(eye, 0.0f, 0.0f), Vec4(0.2f, 1.0f, 0.1f, 0.0f));
        const Vec4 ahead(100.0f, 5.0f, 45.0f, 1.0f), above(ahead.x + 300.0f * s.cascades[0].axes.toward.x, ahead.y + 300.0f * s.cascades[0].axes.toward.y, ahead.z + 300.0f * s.cascades[0].axes.toward.z, 1.0f);
        const Vec4 aside(100.0f + 3.0f * s.cascades[3].radius, 5.0f, 45.0f, 1.0f);
        check(s.casts(0, ahead, 0.1f) && !s.casts(3, ahead, 0.1f) && s.casts(3, ahead, 5.0f), "stiny: drobnost vrha stin jen v blizkem pasmu");
        check(s.casts(0, above, 1.0f) && !s.casts(3, aside, 5.0f) && s.casts(3, aside, 3.0f * s.cascades[3].radius), "stiny: vrha objekt nad pasmem, ne vedle nej");
        check(s.casts(3, aside, std::numeric_limits<float>::infinity()), "stiny: neohraniceny objekt vrha vzdy");
    }

    // blize ke svetlu = mensi hloubka; konstanty shaderu rikaji totez co matice
    void testDepthAndConstants()
    {
        const Mtx4 view = viewFrom(Vec4(300.0f, 40.0f, -500.0f, 1.0f), 2.0f, -0.3f);
        ShadowMap s = fitted(view, Vec4(0.5f, 0.6f, 0.1f, 0.0f), { .distance = kDistance, .farInterval = 8 });
        // pasma 2 a 3 jsou z minula, z trochu jineho smeru svetla a mista
        const ShadowMap drawn = fitted(viewFrom(Vec4(300.5f, 40.0f, -500.0f, 1.0f), 2.0f, -0.3f), Vec4(0.503f, 0.6f, 0.1f, 0.0f), s.settings);
        check(s.reuse(drawn, 1) == 0b0011u, "stiny: pasmo, ktere neni na rade, zustane");
        const Vec4 p(290.0f, 35.0f, -490.0f, 1.0f), nearer(p.x + 5.0f * s.cascades[0].axes.toward.x, p.y + 5.0f * s.cascades[0].axes.toward.y, p.z + 5.0f * s.cascades[0].axes.toward.z, 1.0f);
        const Vec4 far = s.lightProjection(1) * (s.lightView(1) * p), near = s.lightProjection(1) * (s.lightView(1) * nearer);
        check(near.z < far.z && std::fabs(near.x - far.x) < 1e-3f && std::fabs(near.y - far.y) < 1e-3f, "stiny: posun ke svetlu zmensi jen hloubku");

        float rows[ShadowMap::kConstantRows][4];
        s.constants(view, rows);
        const Vec4 v = view * p;
        bool agree = true;
        for (uint32_t i = 0; i < ShadowMap::kMaxCascades; ++i)
        {
            const Vec4 c = s.lightProjection(i) * (s.lightView(i) * p);
            const auto axis = [&](int r)
            {
                const float* const row = rows[3 * i + r];
                return row[0] * v.x + row[1] * v.y + row[2] * v.z + row[3];
            };
            agree = agree && std::fabs(axis(0) / rows[12][i] - c.x) < 1e-3f && std::fabs(axis(1) / rows[12][i] - c.y) < 1e-3f
                && std::fabs((0.5f - axis(2) * rows[13][1]) - (0.5f * c.z + 0.5f)) < 1e-4f;
        }
        check(agree && rows[13][0] == 4.0f && rows[13][2] == 2048.0f && rows[13][3] == kDistance
              && rows[14][0] == 0.0f && rows[14][1] == 0.0f && rows[14][2] == 1.0f && rows[14][3] == 0.1f, "stiny: konstanty shaderu odpovidaji maticim svetla");

        bool tiles = true;
        for (uint32_t i = 0; i < 4; ++i)
        {
            const Render::Viewport t = s.tile(i);
            tiles = tiles && t.width == 2048 && t.height == 2048 && t.x == (i % 2) * 2048 && t.y == (i / 2) * 2048;
        }
        check(tiles, "stiny: kazde pasmo ma svou ctvrtinu mapy");
    }

    // Lezi zaber mezi from a to (vzdalenosti od kamery) cely v pasmu i? Meri se maticemi.
    bool coversView(const ShadowMap& s, uint32_t i, const Vec4& eye, float yaw, float pitch, float from, float to)
    {
        const Mtx4 view = viewFrom(eye, yaw, pitch);
        const float half = std::tan(kFov * 0.5f), edge = 1.0f - 2.0f * ShadowMap::kEdgeTexels / float(s.tileSize);
        bool inside = true;
        for (const float z : { from, to })
        {
            for (const float x : { -1.0f, 1.0f })
            {
                for (const float y : { -1.0f, 1.0f })
                {
                    const float px = x * z * half * kAspect, py = y * z * half;
                    const Vec4 p(eye.x + view.at(0, 0) * px + view.at(1, 0) * py - view.at(2, 0) * z, eye.y + view.at(0, 1) * px + view.at(1, 1) * py - view.at(2, 1) * z,
                                 eye.z + view.at(0, 2) * px + view.at(1, 2) * py - view.at(2, 2) * z, 1.0f);
                    const Vec4 c = s.lightProjection(i) * (s.lightView(i) * p);
                    inside = inside && std::fabs(c.x) <= edge && std::fabs(c.y) <= edge && std::fabs(c.z) <= 1.0f;
                }
            }
        }
        return inside;
    }

    // Vzdalena pasma se nekresli kazdy snimek (farInterval), ale zaber kryji porad.
    void testReuse()
    {
        const Vec4 light(0.4f, 0.7f, -0.3f, 0.0f), eye(10.0f, 5.0f, 20.0f, 1.0f);
        const Render::ShadowSettings settings{ .distance = kDistance, .farInterval = 8 };
        const Mtx4 view = viewFrom(eye, 0.3f, -0.2f);
        const ShadowMap still = fitted(view, light, settings);

        int times[4] = {}, most = 0;
        for (uint32_t frame = 0; frame < 16; ++frame)
        {
            ShadowMap s = still;
            const uint32_t draw = s.reuse(still, frame);
            int far = 0;
            for (uint32_t i = 0; i < 4; ++i)
            {
                times[i] += int(draw >> i & 1u);
                far += i > 0 ? int(draw >> i & 1u) : 0;
            }
            most = std::max(most, far);
        }
        check(times[0] == 16 && times[1] == 8 && times[2] == 4 && times[3] == 2 && most == 1, "stiny: stojici kamera kresli za snimek nejvys jedno vzdalene pasmo");

        // chuze s otacenim: co se necha, kryje zaber, co uz ne, se prekresli
        ShadowMap drawn = still;
        bool covered = true;
        int kept = 0, forced = 0;
        for (uint32_t frame = 0; frame < 400; ++frame)
        {
            const float at = float(frame), turn = frame < 200 ? 0.002f : 0.03f;
            const Vec4 moved(eye.x + 0.05f * at, eye.y, eye.z - 0.03f * at, 1.0f);
            const float yaw = 0.3f + turn * at;
            ShadowMap s;
            s.map = still.map;
            covered = covered && ShadowMap::fit(s, viewFrom(moved, yaw, -0.2f), kProjection, Vec4(0.4f + 1e-4f * at, 0.7f, -0.3f, 0.0f), settings, 4096);
            const uint32_t draw = s.reuse(drawn, frame);
            for (uint32_t i = 1; i < 4; ++i)
            {
                const uint32_t interval = 1u << i;
                kept += (draw >> i & 1u) == 0;
                forced += (draw >> i & 1u) != 0 && frame % interval != interval / 2;
                covered = covered && coversView(s, i, moved, yaw, -0.2f, ShadowMap::splitEnd(i - 1, settings), ShadowMap::splitEnd(i, settings));
            }
            drawn = s;
        }
        check(covered && kept > 400 && forced > 20, "stiny: ponechane pasmo zaber porad kryje (nechano " + std::to_string(kept) + ", vynuceno " + std::to_string(forced) + ")");

        // cokoli jineho nez drobny pohyb = kreslit vsechno
        const auto redrawn = [&](const ShadowMap& now, const ShadowMap& before)
        {
            ShadowMap s = now;
            return s.reuse(before, 0) == 0b1111u;
        };
        Render::ShadowSettings coarser = settings;
        coarser.casterDetail = 0.5f;
        ShadowMap elsewhere = still;
        elsewhere.map = Render::TargetHandle{ 2, 1 };
        check(!redrawn(still, still) && redrawn(still, ShadowMap{}) && redrawn(still, elsewhere) && redrawn(still, fitted(view, light, coarser))
              && redrawn(still, fitted(view, light, settings, 2048)) && redrawn(still, fitted(view, Vec4(0.45f, 0.7f, -0.3f, 0.0f), settings))
              && redrawn(still, fitted(viewFrom(Vec4(80.0f, 5.0f, 20.0f, 1.0f), 0.3f, -0.2f), light, settings)), "stiny: jina mapa, nastaveni, svetlo nebo misto = vsechna pasma znovu");
        // posun presne podel svetla: do stran se stred pasma nehne, jen do hloubky
        const Vec4& to = still.cascades[0].axes.toward;
        const Vec4 higher(eye.x + 60.0f * to.x, eye.y + 60.0f * to.y, eye.z + 60.0f * to.z, 1.0f);
        check(redrawn(still, fitted(viewFrom(higher, 0.3f, -0.2f), light, settings)), "stiny: i posun podel svetla pasma prekresli");

        // za kolik snimku se kresli pasma pri jinem poctu a obdobi
        const auto drawnIn = [&](uint32_t cascades, uint32_t farInterval, uint32_t band)
        {
            const ShadowMap all = fitted(view, light, { .distance = kDistance, .cascades = cascades, .farInterval = farInterval });
            int n = 0;
            for (uint32_t frame = 0; frame < 64; ++frame)
            {
                ShadowMap s = all;
                n += int(s.reuse(all, frame) >> band & 1u);
            }
            return n;
        };
        check(drawnIn(4, 64, 3) == 1 && drawnIn(4, 64, 1) == 4 && drawnIn(4, 64, 0) == 64 && drawnIn(2, 8, 1) == 8 && drawnIn(4, 11, 3) == 8 && drawnIn(4, 2, 3) == 32
              && drawnIn(4, 2, 1) == 64, "stiny: nejvzdalenejsi pasmo po farInterval snimcich, blizsi dvakrat casteji");
        const ShadowMap usual = fitted(view, light);
        check(redrawn(usual, usual) && usual.cascades[3].radius < still.cascades[3].radius && usual.cascades[0].radius == still.cascades[0].radius,
              "stiny: s farInterval 1 se kresli vsechno a pasma nemaji rezervu");
    }

    void testRefused()
    {
        const Mtx4 view = Mtx4::Identity();
        const Vec4 up(0.0f, 1.0f, 0.0f, 0.0f);
        const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
        ShadowMap s;
        bool refused = true;
        for (const float d : { 0.0f, -1.0f, nan, inf })
        {
            refused = refused && !ShadowMap::fit(s, view, kProjection, up, { .distance = d }, 4096);
        }
        for (const Vec4& l : { Vec4(0.0f, 0.0f, 0.0f, 0.0f), Vec4(inf, 0.0f, 0.0f, 0.0f), Vec4(nan, nan, nan, 0.0f) })
        {
            refused = refused && !ShadowMap::fit(s, view, kProjection, l, { .distance = 10.0f }, 4096);
        }
        refused = refused && !ShadowMap::fit(s, view, Mtx4::Identity(), up, { .distance = 10.0f }, 4096) && !ShadowMap::fit(s, view, kProjection, up, { .distance = 10.0f }, 128);
        for (const Render::ShadowSettings& wrong : std::initializer_list<Render::ShadowSettings>{ { .lightSize = -1.0f }, { .lightSize = nan }, { .softLimit = inf }, { .cascades = 0 },
             { .cascades = 5 }, { .nearDetail = 1.1f }, { .casterReach = nan }, { .minCasterTexels = -1.0f }, { .casterDetail = 0.0f }, { .casterDetail = 0.001f }, { .casterDetail = 1.5f }, { .casterDetail = nan }, { .farInterval = 0 }, { .farInterval = 65 }, { .bias = -0.1f }, { .fade = 2.0f } })
        {
            refused = refused && !ShadowMap::fit(s, view, kProjection, up, wrong, 4096);
        }
        check(refused && s.tileSize == 0, "stiny: spatne zadani se odmitne a nic nezmeni");
        const Render::ShadowSettings coarsest{ .distance = 10.0f, .casterDetail = Render::ShadowSettings::kMinCasterDetail };
        check(ShadowMap::fit(s, view, kProjection, up, coarsest, 4096), "stiny: nejmensi casterDetail jeste plati");
    }

    // Nastaveni aplikace (ShadowSettings) se opravdu pouzije.
    void testSettings()
    {
        const Mtx4 view = viewFrom(Vec4(100.0f, 10.0f, 50.0f, 1.0f), 0.0f, 0.0f);
        const Vec4 light(0.2f, 1.0f, 0.1f, 0.0f);
        const ShadowMap usual = fitted(view, light);
        const ShadowMap single = fitted(view, light, { .distance = kDistance, .cascades = 1 });
        const Render::Viewport whole = single.tile(0);
        check(single.count == 1 && whole.x == 0 && whole.y == 0 && whole.width == 4096 && whole.height == 4096 && single.cascades[0].radius > usual.cascades[3].radius * 0.9f,
              "stiny: jedine pasmo ma celou mapu a kryje cely dosah");
        const ShadowMap even = fitted(view, light, { .distance = kDistance, .nearDetail = 0.0f });
        check(even.cascades[0].radius > 2.0f * usual.cascades[0].radius, "stiny: nearDetail zkrati blizka pasma");
        const float up = usual.depthHalf - 200.0f;   // vychozi casterReach je 400
        const Vec4 above(100.0f + up * usual.cascades[0].axes.toward.x, 5.0f + up * usual.cascades[0].axes.toward.y, 45.0f + up * usual.cascades[0].axes.toward.z, 1.0f);
        check(usual.casts(0, above, 1.0f) && !fitted(view, light, { .distance = kDistance, .casterReach = 10.0f }).casts(0, above, 1.0f), "stiny: casterReach omezi vysku");
        const Vec4 ahead(100.0f, 5.0f, 45.0f, 1.0f);
        check(!usual.casts(3, ahead, 0.1f) && fitted(view, light, { .distance = kDistance, .minCasterTexels = 0.0f }).casts(3, ahead, 0.1f), "stiny: minCasterTexels pusti i drobnosti");
        float rows[ShadowMap::kConstantRows][4];
        fitted(view, light, { .distance = kDistance, .lightSize = 0.03f, .softLimit = 0.7f, .bias = 2.0f, .fade = 0.0f }).constants(view, rows);
        check(rows[14][0] == 0.03f && rows[14][1] == 0.7f && rows[14][2] == 2.0f && rows[14][3] > 0.0f && rows[14][3] < 0.001f, "stiny: mekkost, odsazeni a konec dosahu jdou shaderu");
        using Render::softShadowSampleCount;
        check(softShadowSampleCount(0) == 9 && softShadowSampleCount(9) == 9 && softShadowSampleCount(10) == 18 && softShadowSampleCount(18) == 18 && softShadowSampleCount(4000000000u) == 63,
              "stiny: pocet cteni je nasobek deviti");
    }

    // Zapisuje, s jakym stavem prehrani kresli.
    struct Recorder
    {
        struct Draw
        {
            bool shadowPass, reads;
            uint32_t mesh;
            Render::TargetHandle color, depth;
            uint32_t tileX, tileY;
            Assets::FragmentShaderId shader;
            uint32_t samples;
            const Assets::VertexProgram* moving;
        };

        struct
        {
            struct
            {
                uint32_t width = 0, height = 0;
                Render::TextureFormat format = Render::TextureFormat::RGBA8;
            } descriptor;
        } target;

        std::vector<Draw> draws;
        int begun = 0, ended = 0;
        std::vector<bool> clears;
        std::vector<Render::PointLightData> list;
        Render::PointLights lights;   // posledniho kresleni do obrazu
        bool order = true;

        void drawMesh(const Render::DrawingState& s, Assets::MeshHandle mesh, const Mtx4&, const Core::Color&, bool)
        {
            order = order && s.shadowPass == (begun > ended);
            if (!s.shadowPass)
            {
                lights = s.pointLights;
            }
            draws.push_back({ s.shadowPass, s.shadows.enabled(), mesh.index, s.framebufferHandle, s.depthbufferHandle, s.getViewport().x, s.getViewport().y, s.fragmentShader, s.softShadowSamples, s.vertexShader });
        }

        void drawMeshBatch(const Render::DrawingState& s, Assets::MeshHandle mesh, const Render::MeshDrawItem* items, uint32_t count, bool wired)
        {
            for (uint32_t i = 0; i < count; ++i)
            {
                drawMesh(s, mesh, items[i].transform, items[i].color, wired);
            }
        }

        void pointLightSet(uint32_t index, const Render::PointLightData& light)
        {
            list.resize(index);
            list.push_back(light);
        }

        void drawAxis(const Render::DrawingState&, const Mtx4&) {}
        void drawQuads(const Render::DrawingState&, const Render::OverlayQuad*, uint32_t) noexcept {}
        void clear(const Render::DrawingState&) {}

        bool targetIsValid(Render::TargetHandle) const
        {
            return true;
        }

        auto& targetGet(Render::TargetHandle)
        {
            return target;
        }

        bool textureResident(Assets::TextureHandle) const
        {
            return true;
        }

        Render::TargetHandle textureTargetGet(Assets::TextureHandle) const
        {
            return Render::TARGET_INVALID;
        }

        Render::TargetHandle captureTargetResize(Render::TargetHandle, uint32_t, uint32_t)
        {
            return Render::TARGET_INVALID;
        }

        void targetCopyColor(Render::TargetHandle, Render::TargetHandle) {}
        void targetCopyDepthGray(Render::TargetHandle, Render::TargetHandle) {}

        void shadowMapBegin(Render::TargetHandle, bool clear)
        {
            ++begun;
            clears.push_back(clear);
        }

        std::vector<Render::Viewport> cleared;

        void shadowMapClear(Render::TargetHandle, const Render::Viewport& area)
        {
            order = order && begun > ended;
            cleared.push_back(area);
        }

        void shadowMapEnd(Render::TargetHandle)
        {
            ++ended;
        }
    };

    void testReplay()
    {
        Assets::ResourceManager resources;
        const auto mesh = resources.meshRegister(Geometry::MeshFactory::CreateCube(1.0f));
        const auto wire = resources.materialRegister({ .wireframe = true });
        const auto lit = resources.materialRegister({ .shader = Assets::FragmentShaderId::Lambert });
        const auto close = resources.materialRegister({ .shader = Assets::FragmentShaderId::Lambert, .maxDistance = 20.0f });
        const auto object = [&](float x, float y, float z, Assets::MaterialHandle m)
        {
            Assets::MeshInstance i;
            i.mesh = mesh;
            i.material = m;
            i.localTransform = Mtx4::Translation(x, y, z);
            return i;
        };
        const Render::TargetHandle color{ 1, 1 }, map{ 7, 1 };
        const Vec4 sun(0.0f, 1.0f, 0.0f, 0.0f);

        const auto replay = [&](const std::vector<Assets::MeshInstance>& objects, Render::TargetHandle shadowMap, bool camera = false, bool black = false, bool unknown = false, float casterDetail = 1.0f)
        {
            const auto set = resources.staticSetRegister(objects);
            Render::DrawList list(8);
            list.setFramebuffer(color);
            list.setProjection(kProjection);
            list.setViewport({ 3, 5, 640, 480 });
            list.setLight(camera ? Vec4(0.0f, 0.0f, 0.0f, 0.0f) : sun, 0.3f);
            if (black)
            {
                list.setLight(sun, Render::LightColor{}, Render::lightGray(0.3f));
            }
            list.castShadows(set, { .distance = 100.0f, .casterDetail = casterDetail });
            if (unknown)
            {
                list.castShadows(Assets::StaticSetHandle{ 900, 3 }, 100.0f);
            }
            list.drawStatic(set);
            Recorder backend;
            Render::DrawingState state;
            Render::SubmitState submit;
            submit.shadowMap = shadowMap;
            submit.shadowMapSize = 1024;
            submit.softShadowSamples = 27;
            Render::MeshDrawItem arena[8];
            Render::submitDrawList(backend, state, list.begin(), list.end(), resources, arena, 8, submit);
            return backend;
        };
        const auto passes = [](const Recorder& r)
        {
            int n = 0;
            for (const auto& d : r.draws)
            {
                n += d.shadowPass;
            }
            return n;
        };

        const Recorder one = replay({ object(0.0f, 0.0f, -5.0f, lit) }, map);
        bool pass = passes(one) > 0, main = true;
        int mains = 0;
        for (const auto& d : one.draws)
        {
            if (d.shadowPass)
            {
                pass = pass && d.color == Render::TARGET_INVALID && d.depth == map && !d.reads && d.shader == Assets::FragmentShaderId::Solid && d.tileX % 512 == 0 && d.tileY % 512 == 0;
            }
            else
            {
                ++mains;
                main = main && d.samples == 27 && d.color == color && d.depth == Render::TARGET_INVALID && d.reads && d.tileX == 3 && d.tileY == 5 && d.shader == Assets::FragmentShaderId::Lambert;
            }
        }
        check(pass && one.begun == 1 && one.ended == 1 && one.order, "castShadows: kresli jen do mapy a jen mezi Begin a End");
        check(main && mains == 1, "castShadows: dalsi kresleni ma puvodni stav a cte mapu");

        const Recorder off = replay({ object(0.0f, 0.0f, -5.0f, lit) }, Render::TARGET_INVALID);
        const Recorder lamp = replay({ object(0.0f, 0.0f, -5.0f, lit) }, map, true);
        check(off.begun == 0 && off.draws.size() == 1 && !off.draws[0].reads && lamp.begun == 0 && lamp.draws.size() == 1 && !lamp.draws[0].reads,
              "castShadows: bez mapy nebo se svetlem od kamery nic");
        for (const float opacity : { 0.0f, -1.0f, std::numeric_limits<float>::quiet_NaN() })
        {
            const auto open = resources.materialRegister({ .shader = Assets::FragmentShaderId::Lambert, .shadowOpacity = opacity });
            const Recorder none = replay({ object(0.0f, 0.0f, -5.0f, open) }, map);
            check(none.draws.size() == 1 && !none.draws[0].shadowPass, "castShadows: co propusti vsechno svetlo, se do mapy nekresli");
        }
        const Recorder black = replay({ object(0.0f, 0.0f, -5.0f, lit) }, map, false, true);
        check(black.begun == 0 && black.draws.size() == 1 && !black.draws[0].reads, "castShadows: s cernym svetlem se mapa nekresli");
        {
            const Core::ScopedContractAssertsOff quiet;
            const Recorder unknown = replay({ object(0.0f, 0.0f, -5.0f, lit) }, map, false, false, true);
            check(unknown.begun == 1 && !unknown.draws.back().shadowPass && !unknown.draws.back().reads, "castShadows: neznama sada se preskoci a drivejsi stiny skonci");
        }
        check(passes(replay({ object(0.0f, 0.0f, -5.0f, wire) }, map)) == 0, "castShadows: drateny model stin nevrha");

        // objekt vysoko nad zaberem neni videt, stin ale do zaberu vrha
        const Recorder above = replay({ object(0.0f, 60.0f, -30.0f, lit) }, map);
        check(passes(above) > 0 && int(above.draws.size()) == passes(above), "castShadows: vrha i to, co kamera nevidi");
        // vzdalenosti se meri od kamery, ne od svetla
        check(passes(replay({ object(0.0f, 0.0f, -10.0f, close) }, map)) > 0 && passes(replay({ object(0.0f, 0.0f, -40.0f, close) }, map)) == 0,
              "castShadows: dosah zobrazeni plati od kamery");
        auto detail = object(0.0f, 0.0f, -10.0f, lit);
        detail.visibleFrom = 30.0f;
        check(passes(replay({ detail }, map)) == 0, "castShadows: uroven detailu se vybira podle kamery");

        // casterDetail 0.5: stin bere objekty, jako by byly dvakrat dal; obraz ne
        const auto halfDetail = [&](const Assets::MeshInstance& instance)
        {
            return replay({ instance }, map, false, false, false, 0.5f);
        };
        const auto drawnInImage = [&](const Recorder& r)
        {
            return int(r.draws.size()) - passes(r);
        };
        auto fullTree = object(0.0f, 0.0f, -20.0f, lit);
        fullTree.visibleTo = 30.0f;
        auto silhouette = object(0.0f, 0.0f, -20.0f, lit);
        silhouette.visibleFrom = 30.0f;
        const Recorder fullTreeAt20 = halfDetail(fullTree);
        const Recorder silhouetteAt20 = halfDetail(silhouette);
        check(drawnInImage(fullTreeAt20) == 1 && passes(fullTreeAt20) == 0 && drawnInImage(silhouetteAt20) == 0 && passes(silhouetteAt20) > 0,
              "castShadows: casterDetail prepne uroven detailu ve stinu driv nez v obraze");
        fullTree.localTransform = Mtx4::Translation(0.0f, 0.0f, -10.0f);
        silhouette.localTransform = fullTree.localTransform;
        check(passes(halfDetail(fullTree)) > 0 && passes(halfDetail(silhouette)) == 0, "castShadows: s casterDetail stini zblizka plny detail");
        const Recorder grass = halfDetail(object(0.0f, 0.0f, -14.0f, close));
        check(drawnInImage(grass) == 1 && passes(grass) == 0 && passes(halfDetail(object(0.0f, 0.0f, -8.0f, close))) > 0,
              "castShadows: casterDetail zkrati i dosah materialu");

        // totez pro jediny objekt (MeshInstance::casterDetail); obe nastaveni se nasobi
        const auto usualDetail = [&](Assets::MeshInstance instance, float ownDetail)
        {
            instance.casterDetail = ownDetail;
            return replay({ instance }, map);
        };
        fullTree.localTransform = Mtx4::Translation(0.0f, 0.0f, -20.0f);
        silhouette.localTransform = fullTree.localTransform;
        const Recorder ownFullTree = usualDetail(fullTree, 0.5f);
        const Recorder ownSilhouette = usualDetail(silhouette, 0.5f);
        check(drawnInImage(ownFullTree) == 1 && passes(ownFullTree) == 0 && drawnInImage(ownSilhouette) == 0 && passes(ownSilhouette) > 0,
              "castShadows: casterDetail instance prepne jeji uroven jen ve stinu");
        fullTree.localTransform = Mtx4::Translation(0.0f, 0.0f, -10.0f);
        silhouette.localTransform = fullTree.localTransform;
        fullTree.casterDetail = 0.5f;
        silhouette.casterDetail = 0.5f;
        check(passes(replay({ fullTree }, map)) > 0 && passes(halfDetail(fullTree)) == 0 && passes(halfDetail(silhouette)) > 0,
              "castShadows: casterDetail instance a nastaveni se nasobi");
        bool ignored = true;
        for (const float wrong : { 0.0f, -1.0f, 2.0f, std::numeric_limits<float>::quiet_NaN() })
        {
            ignored = ignored && passes(usualDetail(fullTree, wrong)) > 0 && passes(usualDetail(silhouette, wrong)) == 0;
        }
        check(ignored, "castShadows: neplatny casterDetail instance nic nemeni");
    }

    // Druhe prehrani s tymz SubmitState necha v mape pasma, ktera nejsou na rade.
    void testReplayAgain()
    {
        Assets::ResourceManager resources;
        Assets::MeshInstance cube;
        cube.mesh = resources.meshRegister(Geometry::MeshFactory::CreateCube(20.0f));
        cube.material = resources.materialRegister({ .shader = Assets::FragmentShaderId::Lambert });
        cube.localTransform = Mtx4::Translation(0.0f, 0.0f, -10.0f);
        const auto set = resources.staticSetRegister({ cube }), other = resources.staticSetRegister({ cube });
        Render::SubmitState submit;
        submit.shadowMap = Render::TargetHandle{ 7, 1 };
        submit.shadowMapSize = 1024;
        const auto replay = [&](Assets::StaticSetHandle casters, uint32_t interval)
        {
            Render::DrawList list(8);
            list.setProjection(kProjection);
            list.setViewport({ 0, 0, 640, 480 });
            list.setLight(Vec4(0.0f, 1.0f, 0.0f, 0.0f), 0.3f);
            list.castShadows(casters, { .distance = 100.0f, .farInterval = interval });
            Recorder backend;
            Render::DrawingState state;
            Render::MeshDrawItem arena[8];
            Render::submitDrawList(backend, state, list.begin(), list.end(), resources, arena, 8, submit);
            return backend;
        };
        const auto drawnOnlyInto = [](const Recorder& r)
        {
            return std::all_of(r.draws.begin(), r.draws.end(), [&](const auto& d)
            {
                return std::any_of(r.cleared.begin(), r.cleared.end(), [&](const Render::Viewport& t) { return t.x == d.tileX && t.y == d.tileY; });
            });
        };
        const Recorder first = replay(set, 8), second = replay(set, 8);
        check(first.clears == std::vector<bool>{ true } && first.cleared.empty() && first.draws.size() == 4, "castShadows: poprve se kresli vsechna pasma");
        check(second.clears == std::vector<bool>{ false } && second.cleared.size() == 2 && second.draws.size() == 2 && drawnOnlyInto(second) && second.order && second.ended == 1,
              "castShadows: podruhe jen pasma na rade, jejich misto se predtim smaze");
        const Recorder third = replay(set, 8);
        check(third.cleared.size() == 2 && drawnOnlyInto(third) && third.cleared[1].y != second.cleared[1].y, "castShadows: v dalsim snimku je na rade jine pasmo");
        check(replay(other, 8).clears == std::vector<bool>{ true }, "castShadows: s jinou sadou se kresli vsechno");
        check(replay(other, 1).draws.size() == 4 && replay(other, 1).draws.size() == 4, "castShadows: s farInterval 1 pokazde vsechno");
    }

    // hybe se, ale stin vrha
    struct Swaying : VertexEarthCurvature
    {
        static constexpr bool kCastsShadow = true;
    };

    // hybe se tak pomalu, ze smi i do vzdalenych pasem
    struct Steady : Swaying
    {
        static constexpr bool kSteady = true;
    };

    void testMovingCasters()
    {
        const Assets::VertexProgram* const swaying = &Assets::kVertexProgram<Swaying>;
        const Assets::VertexProgram* const steady = &Assets::kVertexProgram<Steady>;
        const Assets::VertexProgram* const still = &Assets::kVertexProgram<Assets::VertexTransform>;
        check(swaying->castsShadow && still->castsShadow && !Assets::kVertexProgram<VertexEarthCurvature>.castsShadow, "castShadows: pohyblivy stin jen na prani shaderu");

        Assets::ResourceManager resources;
        const auto setOf = [&](const Assets::VertexProgram* program)
        {
            Assets::MeshInstance cube;
            cube.mesh = resources.meshRegister(Geometry::MeshFactory::CreateCube(20.0f));
            cube.material = resources.materialRegister({ .shader = Assets::FragmentShaderId::Lambert, .vertexShader = program });
            cube.localTransform = Mtx4::Translation(0.0f, 0.0f, -10.0f);
            return resources.staticSetRegister({ cube });
        };
        // kolik pasem se nakreslilo a kolik z nich v pohybu
        const auto bands = [&](uint32_t interval, const Assets::VertexProgram* moving)
        {
            const auto set = setOf(moving);
            Render::SubmitState submit;
            submit.shadowMap = Render::TargetHandle{ 7, 1 };
            submit.shadowMapSize = 1024;
            Render::DrawList list(8);
            list.setProjection(kProjection);
            list.setViewport({ 0, 0, 640, 480 });
            list.setLight(Vec4(0.0f, 1.0f, 0.0f, 0.0f), 0.3f);
            list.castShadows(set, { .distance = 100.0f, .farInterval = interval });
            list.drawStatic(set);
            Recorder backend;
            Render::DrawingState state;
            Render::MeshDrawItem arena[8];
            Render::submitDrawList(backend, state, list.begin(), list.end(), resources, arena, 8, submit);
            std::pair<int, int> drawn{ 0, 0 };
            bool known = true;
            for (const auto& d : backend.draws)
            {
                const bool nearest = d.tileX == 0 && d.tileY == 0;
                drawn.first += d.shadowPass;
                drawn.second += d.shadowPass && d.moving == moving;
                known = known && (d.moving == moving || (d.shadowPass && d.moving == still && !nearest));
            }
            return known ? drawn : std::pair<int, int>{ -1, -1 };
        };
        check(bands(8, swaying) == std::pair(4, 1), "castShadows: hybe se jen stin v nejblizsim pasmu, ve vzdalenych je objekt v klidu");
        check(bands(8, steady) == std::pair(4, 4), "castShadows: s kSteady se posouva i ve vzdalenych pasmech");
        check(bands(1, swaying) == std::pair(4, 4), "castShadows: kdyz se vsechna pasma kresli kazdy snimek, hybou se vsechna");
    }

    // Smer od svetla patri prave te stene, kterou vybere shader (nejvetsi
    // slozka), lezi v jeji vnitrni casti a konstanty shaderu rikaji totez co matice.
    void testPointFaces()
    {
        const Render::PointLight light{ Vec4(820.0f, 12.0f, -431.0f, 1.0f), { 1.0f, 0.5f, 0.2f }, 15.0f };
        const uint32_t size = 512;
        const Mtx4 view = viewFrom(Vec4(815.0f, 14.0f, -420.0f, 1.0f), 0.8f, -0.3f);
        Render::PointLights lights;
        lights.count = 1;
        lights.tileSize = size;
        lights.tilesPerRow = 4;
        float rows[Render::PointLights::kConstantRows][4] = {};
        lights.constants(view, rows);
        bool inside = true, same = true, others = true, casters = true;
        for (int i = 0; i < 600; ++i)
        {
            const float a = float(i) * 2.399963f, y = 1.0f - 2.0f * (float(i) + 0.5f) / 600.0f, r = std::sqrt(1.0f - y * y);
            const float reach = 0.2f + 14.0f * float(i % 37) / 37.0f;
            const Vec4 p(light.position.x + r * std::cos(a) * reach, light.position.y + y * reach, light.position.z + r * std::sin(a) * reach, 1.0f);
            const Vec4 v = view * p;
            const float at[3] = { light.position.x, light.position.y, light.position.z };
            float q[3];
            for (int k = 0; k < 3; ++k)
            {
                q[k] = rows[1 + k][0] * v.x + rows[1 + k][1] * v.y + rows[1 + k][2] * v.z + rows[1 + k][3] - at[k];
            }
            int axis = 0;
            for (int k = 1; k < 3; ++k)
            {
                axis = std::fabs(q[k]) > std::fabs(q[axis]) ? k : axis;
            }
            const uint32_t chosen = uint32_t(axis * 2 + (q[axis] < 0.0f ? 1 : 0));
            for (uint32_t face = 0; face < 6; ++face)
            {
                const Render::PointShadowFace f{ light, face, size };
                const Vec4 c = f.lightProjection() * (f.lightView() * p);
                const float inner = Render::PointShadowFace::inner(size) + 1e-3f;
                const bool within = c.w > 0.0f && std::fabs(c.x) <= inner * c.w && std::fabs(c.y) <= inner * c.w;
                if (face != chosen)
                {
                    others = others && (!within || std::fabs(std::fabs(c.x) - c.w * inner) < 0.01f * c.w || std::fabs(std::fabs(c.y) - c.w * inner) < 0.01f * c.w);
                    continue;
                }
                inside = inside && within && std::fabs(c.z) <= c.w;
                casters = casters && f.casts(p, 0.01f);
                const float m = std::fabs(q[axis]), n = light.shadowNear, far1 = light.range;
                same = same && std::fabs(q[(axis + 1) % 3] / m * rows[0][2] - c.x / c.w) < 2e-3f && std::fabs(q[(axis + 2) % 3] / m * rows[0][2] - c.y / c.w) < 2e-3f
                    && std::fabs(far1 * (m - n) / ((far1 - n) * m) - (0.5f * c.z / c.w + 0.5f)) < 1e-3f;
            }
        }
        check(inside && others, "bodove svetlo: kazdy smer patri prave jedne stene");
        check(same && rows[0][0] == 1.0f && rows[0][1] == 512.0f && rows[0][3] == 4.0f, "bodove svetlo: konstanty shaderu odpovidaji maticim sten");
        const Render::PointShadowFace right{ light, 0, size };
        const auto from = [&](float x, float y) { return Vec4(light.position.x + x, light.position.y + y, light.position.z, 1.0f); };
        check(casters && !right.casts(from(-3.0f, 0.0f), 1.0f) && !right.casts(from(17.0f, 0.0f), 1.0f) && right.casts(from(15.5f, 0.0f), 1.0f)
              && !right.casts(from(2.0f, 6.0f), 1.0f) && right.casts(from(-3.0f, 0.0f), std::numeric_limits<float>::infinity()),
              "bodove svetlo: do steny vrha jen to, co do ni zasahne");
        // okraj male steny je sirsi: co lezi kousek za 90 stupni, do nej patri
        const Render::PointShadowFace narrow{ light, 0, 64 };
        check(narrow.casts(from(10.0f, 10.7f), 0.0f) && !right.casts(from(10.0f, 10.7f), 0.0f), "bodove svetlo: do steny vrha i to, co saha jen do jejiho okraje");

        bool apart = true, fits = true;
        for (const uint32_t tileSize : { 64u, 512u, 2048u, 3000u, 4096u })
        {
            for (uint32_t n = 1; n <= (tileSize > 2048 ? 2u : tileSize > 512 ? 10u : 40u); ++n)
            {
                const auto grid = Render::PointLights::gridFor(n, tileSize);
                std::vector<int> used(grid.tilesPerRow * grid.rows);
                for (uint32_t i = 0; i < n * 6; ++i)
                {
                    const Render::Viewport tile = Render::PointLights::tile(i / 6, i % 6, tileSize, grid.tilesPerRow);
                    apart = apart && tile.x + tileSize <= grid.tilesPerRow * tileSize && tile.y + tileSize <= grid.rows * tileSize
                        && ++used[tile.y / tileSize * grid.tilesPerRow + tile.x / tileSize] == 1;
                }
                fits = fits && (grid.rows * tileSize <= Render::PointLights::kMaxMapSize) && grid.tilesPerRow * grid.rows - n * 6 < grid.tilesPerRow
                    && grid.tilesPerRow * tileSize <= Render::PointLights::kMaxMapSize
                    && (std::max(n, 6u) * tileSize > Render::PointLights::kMaxMapSize || grid.tilesPerRow == 6);
            }
        }
        check(apart && fits, "bodove svetlo: kazda stena ma sve misto, nic nezbyva a mapa neni vyssi, nez smi");
        check(light.falloff(0.0f) == 1.0f && light.falloff(15.0f) == 0.0f && light.falloff(20.0f) == 0.0f && light.falloff(3.0f) > light.falloff(6.0f) && light.falloff(14.9f) < 1e-3f,
              "bodove svetlo: slabne plynule do nuly na konci dosahu");
    }

    void testPointReplay()
    {
        Assets::ResourceManager resources;
        Assets::MeshInstance cube, distant;
        cube.mesh = distant.mesh = resources.meshRegister(Geometry::MeshFactory::CreateCube(1.0f));
        cube.material = distant.material = resources.materialRegister({ .shader = Assets::FragmentShaderId::Lambert });
        cube.localTransform = Mtx4::Translation(0.0f, -2.0f, -10.0f);
        distant.localTransform = Mtx4::Translation(0.0f, 0.0f, -90.0f);
        const auto set = resources.staticSetRegister({ cube, distant });
        const Render::TargetHandle color{ 1, 1 }, map{ 7, 1 };
        const Render::PointLight lamp{ Vec4(0.0f, 0.0f, -10.0f, 1.0f), { 1.0f, 1.0f, 1.0f }, 8.0f };
        Render::SubmitState submit;
        const auto replay = [&](const std::vector<std::pair<Render::PointLight, Assets::StaticSetHandle>>& lights, uint32_t shadowed = 2, Render::TargetHandle into = Render::TargetHandle{ 7, 1 })
        {
            Render::DrawList list(32);
            list.setFramebuffer(color);
            list.setProjection(kProjection);
            list.setViewport({ 3, 5, 640, 480 });
            for (const auto& [light, casters] : lights)
            {
                list.addPointLight(light, casters);
            }
            list.drawStatic(set);
            Recorder backend;
            Render::DrawingState state;
            submit.pointLights = 5;
            submit.pointShadowMap = into;
            submit.pointShadowTile = 128;
            submit.pointShadowLights = shadowed;
            Render::MeshDrawItem arena[8];
            Render::submitDrawList(backend, state, list.begin(), list.end(), resources, arena, 8, submit);
            return backend;
        };

        const Recorder one = replay({ { lamp, set } });
        int passes = 0;
        bool pass = true, main = true;
        for (const auto& d : one.draws)
        {
            passes += d.shadowPass;
            pass = pass && (!d.shadowPass || (d.color == Render::TARGET_INVALID && d.depth == map && d.tileX == 3 * 128 && d.tileY == 0));   // stena dolu
            main = main && (d.shadowPass || (d.color == color && d.tileX == 3 && d.tileY == 5));
        }
        check(passes == 1 && pass && one.order && one.begun == 1 && one.ended == 1, "addPointLight: krychle pod svetlem se kresli jen do steny dolu, vzdalena vubec");
        check(main && one.lights.count == 1 && one.list.size() == 1 && one.list[0].slot == 0.0f && one.list[0].z == -10.0f && one.list[0].range == 8.0f && one.lights.map == map && one.lights.tilesPerRow == 6, "addPointLight: dalsi kresleni ma puvodni stav a svetlo");

        // krychle je od kamery asi 10,2 jednotky: stini stejne podrobne, jak je
        // videt, a hrubsi je jen podle sveho casterDetail
        const auto castsInto = [&](float ownDetail)
        {
            Assets::MeshInstance limited = cube;
            limited.visibleTo = 15.0f;
            limited.casterDetail = ownDetail;
            const Recorder r = replay({ { lamp, resources.staticSetRegister({ limited }) } });
            return std::any_of(r.draws.begin(), r.draws.end(), [](const Recorder::Draw& d) { return d.shadowPass; });
        };
        check(castsInto(1.0f) && !castsInto(0.5f), "addPointLight: uroven detailu ve stinu meni jen casterDetail instance");

        Render::PointLight wide = lamp;
        wide.size = 0.4f;
        wide.softLimit = 0.3f;
        wide.shadowBias = 200.0f;   // zmensi se na strop
        wide.shadowNear = 0.5f;
        const Recorder look = replay({ { lamp, set }, { wide, set } });
        Render::PointLight none = wide;
        none.softLimit = 0.0f;
        check(replay({ { none, set } }).list[0].size == 0.0f, "addPointLight: bez softLimit je mekky stin vypnuty");
        const auto& a = look.list[0];
        const auto& b = look.list[1];
        check(a.size == 0.0f && a.bias == 1.0f && a.close == 0.05f && b.size == 0.4f && b.softLimit == 0.3f && b.bias == 8.0f && b.close == 0.5f, "addPointLight: podobu stinu ma kazde svetlo svou");
        const Recorder three = replay({ { lamp, set }, { lamp, Assets::STATIC_SET_HANDLE_INVALID }, { lamp, set }, { lamp, set } });
        check(three.clears == std::vector<bool>{ true, false } && three.lights.count == 4 && three.list[0].slot == 0.0f && three.list[1].slot == -1.0f
              && three.list[2].slot == 1.0f && three.list[3].slot == -1.0f, "addPointLight: stin maji jen prvni svetla se sadou, druhe mapu nesmaze");
        const Recorder off = replay({ { lamp, set } }, 0);
        check(off.begun == 0 && off.lights.count == 1 && off.list[0].slot == -1.0f, "addPointLight: s nulou stinicich svetel sviti bez stinu");

        const float nan = std::numeric_limits<float>::quiet_NaN();
        Render::PointLight behind = lamp, black = lamp, broken = lamp, short1 = lamp, negative = lamp, thin = lamp;
        thin.size = -1.0f;
        behind.position.z = 20.0f;
        black.color = {};
        broken.position.x = nan;
        short1.range = 0.0f;
        negative.color.g = -1.0f;
        bool refused = true;
        for (float Render::PointLight::* const field : { &Render::PointLight::size, &Render::PointLight::softLimit, &Render::PointLight::shadowBias, &Render::PointLight::shadowNear })
        {
            for (const float value : { -1.0f, INFINITY, NAN })
            {
                Render::PointLight wrong = lamp;
                wrong.*field = value;
                refused = refused && !wrong.shines();
            }
        }
        Render::PointLight touching = lamp;
        touching.shadowNear = 0.0f;
        check(refused && !touching.shines() && lamp.shines(), "PointLight: neplatna podoba stinu = svetlo nesviti");
        const Recorder nothing = replay({ { behind, set }, { black, set }, { broken, set }, { short1, set }, { negative, set }, { thin, set } });
        check(nothing.begun == 0 && nothing.lights.count == 0, "addPointLight: svetlo mimo zaber, cerne nebo neplatne nic nestoji");

        const Recorder many = replay(std::vector<std::pair<Render::PointLight, Assets::StaticSetHandle>>(5, { lamp, Assets::STATIC_SET_HANDLE_INVALID }));
        const bool quiet = !submit.tooManyLightsReported;
        const Recorder more = replay(std::vector<std::pair<Render::PointLight, Assets::StaticSetHandle>>(6, { lamp, Assets::STATIC_SET_HANDLE_INVALID }));
        check(quiet && submit.tooManyLightsReported && many.lights.count == 5 && more.lights.count == 5, "addPointLight: svetla nad limit se vynechaji a ohlasi");
        // stena, na kterou kamera nevidi, se nekresli: svetlo za kamerou sviti dopredu i dozadu
        Assets::MeshInstance rear = cube, far1 = cube;
        rear.localTransform = Mtx4::Translation(0.0f, 0.0f, 6.0f);
        const auto rearSet = resources.staticSetRegister({ rear });
        Render::PointLight back = lamp;
        back.position.z = 3.0f;
        const Recorder unseen = replay({ { back, rearSet } });
        check(unseen.begun == 1 && std::none_of(unseen.draws.begin(), unseen.draws.end(), [](const auto& d) { return d.shadowPass; }) && unseen.list.size() == 1,
              "addPointLight: stena mimo zaber se nekresli");

        // dosah zobrazeni plati od kamery, ne od svetla
        far1.material = resources.materialRegister({ .shader = Assets::FragmentShaderId::Lambert, .maxDistance = 20.0f });
        far1.localTransform = Mtx4::Translation(0.0f, -2.0f, -30.0f);
        const auto farSet = resources.staticSetRegister({ far1 });
        Render::PointLight there = lamp;
        there.position.z = -30.0f;
        const Recorder limited = replay({ { there, farSet } });
        check(limited.begun == 1 && std::none_of(limited.draws.begin(), limited.draws.end(), [](const auto& d) { return d.shadowPass; }),
              "addPointLight: dosah zobrazeni plati od kamery");

        const Recorder noMap = replay({ { lamp, set } }, 2, Render::TARGET_INVALID);
        check(noMap.begun == 0 && noMap.list.size() == 1 && noMap.list[0].slot == -1.0f, "addPointLight: bez mapy (DIB, CUDA) se stin nekresli");

        const Core::ScopedContractAssertsOff silent;
        check(replay({ { lamp, Assets::StaticSetHandle{ 900, 3 } } }).list[0].slot == -1.0f && submit.reported != 0, "addPointLight: neznama sada se ohlasi, svetlo sviti bez stinu");
    }

}

namespace GLibppTests
{

    void runShadowTests()
    {
        section("Stiny smeroveho svetla (Funkce-41)");
        for (const GLibpp::Render::ShadowSettings& settings : std::initializer_list<GLibpp::Render::ShadowSettings>{ { .distance = 160.0f },
             { .distance = 160.0f, .lightSize = 0.1f, .softLimit = 2.0f, .bias = 4.0f }, { .distance = 160.0f, .cascades = 1 }, { .distance = 160.0f, .cascades = 3, .nearDetail = 1.0f } })
        {
            ShadowTest::testCoverage(settings);
        }
        ShadowTest::testSettings();
        ShadowTest::testStable();
        ShadowTest::testTurningLight();
        ShadowTest::testCasters();
        ShadowTest::testDepthReach();
        ShadowTest::testDepthAndConstants();
        ShadowTest::testRefused();
        ShadowTest::testReuse();
        ShadowTest::testReplay();
        ShadowTest::testReplayAgain();
        ShadowTest::testMovingCasters();
        section("Bodova svetla (Funkce-41)");
        ShadowTest::testPointFaces();
        ShadowTest::testPointReplay();
    }

}
