#pragma once

#include "Mtx4.h"
#include "ShadowSettings.h"
#include "TargetHandle.h"
#include "Vec4.h"
#include "Viewport.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

namespace GLibpp::Render
{

    // Stiny smeroveho svetla (backlog Funkce-41): kudy se diva svetlo a kde v
    // jedine hloubkove mape lezi ktera cast zaberu. Obycejna hodnota, soucast
    // DrawingState; plni ji prehrani commandu CastShadows, ctou backendy.
    //
    // Zaber do vzdalenosti distance je rozdeleny na pasma (nejvys kMaxCascades), vzdalenejsi
    // jsou delsi a hrubsi. Kazde ma v mape ctvrtinu (jedine celou mapu; tile) a kryje kouli kolem
    // sve casti zaberu: velikost koule nezavisi na natoceni kamery a stred se
    // zaokrouhluje na cele texely, takze se okraje stinu pri pohybu kamery
    // nechveji. Texely se pocitaji od kotvy blizko kamery (bod site s krokem
    // jako polomer pasma): od vzdaleneho pocatku sveta by se mrizka pri kazdem
    // pootoceni slunce posunula o mnoho texelu a stiny by blikaly. Pasma se prekryvaji, plati prvni, do ktereho bod padne.
    //
    // Vzdalena pasma se nemusi kreslit kazdy snimek (ShadowSettings::farInterval):
    // reuse() misto noveho pasma necha to, ktere uz v mape je. Kazde pasmo ma
    // proto vlastni osy svetla - mezitim se slunce pootocilo.
    struct ShadowMap
    {
        static constexpr uint32_t kMaxCascades = ShadowSettings::kMaxCascades;
        static constexpr uint32_t kMinSize = 256;     // mensi strana mapy se nepouzije
        static constexpr float kEdgeTexels = 4.0f;    // okraj pasma, do ktereho saha rozmazani stinu
        // Pasmo se posouva po tolika texelech, aby vzorek 3 x 3 poloprusvitneho
        // stinu (Material::shadowOpacity) stal ve svete.
        static constexpr int kSieveTexels = 3;

        static constexpr float kNormalTexels = 1.5f; // odsazeni po normale pri bias 1 (Mesh.frag, Mesh.ps.hlsl)

        static constexpr float kFarSlack = 0.1f;      // o kolik je vzdalene pasmo vetsi, aby vydrzelo pohyb kamery
        static constexpr float kMaxTurnCos = 0.99995f; // o 0.01 rad otocene svetlo uz stare pasmo nesnese

        // osy svetla ve svete; toward = ke svetlu
        struct Axes
        {
            Vec4 right, up, toward;
        };

        // stred v osach svetla a polomer
        struct Cascade
        {
            float x, y, z, radius;
            Axes axes;
        };

        TargetHandle map = TARGET_INVALID;            // INVALID = bez stinu
        uint32_t count = 0;                           // pasem
        uint32_t tileSize = 0;                        // strana jednoho pasma v texelech
        ShadowSettings settings;                      // platne zadani, podle ktereho pasma vznikla
        float depthHalf = 0.0f;                       // polovina rozsahu hloubky, spolecna vsem pasmum
        Cascade cascades[kMaxCascades] = {};

        bool enabled() const noexcept
        {
            return map != TARGET_INVALID;
        }

        // Pasma pro pohled view (bez meritka), soumernou perspektivni projekci
        // a smer ke svetlu. Vrati false a out nezmeni, kdyz stiny byt nemuzou:
        // jina projekce, svetlo bez smeru, neplatne nastaveni, mala mapa.
        // mapSize = strana ctvercove mapy v texelech.
        static bool fit(ShadowMap& out, const Mtx4& view, const Mtx4& projection, const Vec4& towardLight, const ShadowSettings& settings,
                        uint32_t mapSize) noexcept
        {
            if (mapSize < kMinSize || !settings.valid())
            {
                return false;
            }
            if (projection.at(3, 2) != -1.0f || projection.at(3, 3) != 0.0f || !(projection.at(0, 0) > 0.0f) || !(projection.at(1, 1) > 0.0f))
            {
                return false;
            }
            const float largest = std::fmax(std::fabs(towardLight.x), std::fmax(std::fabs(towardLight.y), std::fabs(towardLight.z)));
            if (!(largest > 0.0f) || !std::isfinite(largest))
            {
                return false;
            }

            ShadowMap s;
            s.map = out.map;
            s.count = settings.cascades;
            s.tileSize = s.count == 1 ? mapSize : mapSize / 2;
            s.settings = settings;
            Axes axes;
            axes.toward = unit(towardLight.x / largest, towardLight.y / largest, towardLight.z / largest);
            // vedlejsi osy: kolmo na svetlo a na tu osu sveta, se kterou nesplyva
            const Vec4& toward = axes.toward;
            axes.right = std::fabs(toward.y) < 0.99f ? unit(toward.z, 0.0f, -toward.x) : unit(0.0f, -toward.z, toward.y);
            axes.up = Vec4(toward.y * axes.right.z - toward.z * axes.right.y, toward.z * axes.right.x - toward.x * axes.right.z,
                           toward.x * axes.right.y - toward.y * axes.right.x, 0.0f);

            const Vec4 eye = eyeOf(view);
            const Vec4 ahead(-view.at(2, 0), -view.at(2, 1), -view.at(2, 2), 0.0f);
            const float tx = 1.0f / projection.at(0, 0), ty = 1.0f / projection.at(1, 1), k2 = tx * tx + ty * ty;

            float from = 0.0f, largestRadius = 0.0f;
            for (uint32_t i = 0; i < s.count; ++i)
            {
                const float to = splitEnd(i, settings);
                // nejmensi koule kolem casti zaberu mezi from a to, stred na ose pohledu
                const float c = std::fmin(to, 0.5f * (from + to) * (1.0f + k2));
                const float r = std::sqrt(std::fmax((to - c) * (to - c) + to * to * k2, (c - from) * (c - from) + from * from * k2));
                // rezerva: okraj, zaokrouhleni stredu, odsazeni po normale (lightReaching)
                // a mekky okraj, ktery nesmi cist ze sousedniho pasma
                const float spare = kEdgeTexels + 0.5f * float(kSieveTexels) + kNormalTexels * std::fmin(settings.bias, ShadowSettings::kMaxBias);
                const float slack = s.mayStay(i) ? kFarSlack : 0.0f;
                const float radius = (r + s.softReach()) / (1.0f - 2.0f * spare / float(s.tileSize)) * (1.0f + slack);
                const float step = float(kSieveTexels) * 2.0f * radius / float(s.tileSize);
                const Vec4 p(eye.x + ahead.x * c, eye.y + ahead.y * c, eye.z + ahead.z * c, 1.0f);
                const Vec4 anchor(std::round(eye.x / radius) * radius, std::round(eye.y / radius) * radius, std::round(eye.z / radius) * radius, 1.0f);
                const Vec4 d(p.x - anchor.x, p.y - anchor.y, p.z - anchor.z, 0.0f);
                s.cascades[i] = { dot(axes.right, anchor) + std::floor(dot(axes.right, d) / step + 0.5f) * step,
                                  dot(axes.up, anchor) + std::floor(dot(axes.up, d) / step + 0.5f) * step, dot(axes.toward, p), radius, axes };
                largestRadius = std::fmax(largestRadius, radius);
                from = to;
            }
            // sahne i na nejvzdalenejsi roh zaberu; dal by byl za vrstvou = ve stinu
            s.depthHalf = 2.0f * largestRadius + settings.casterReach;
            out = s;
            return true;
        }

        // Ktera pasma je v snimku frame potreba nakreslit (bit i = pasmo i).
        // Ostatni prevezme z drawn, tedy z toho, co uz v mape je. drawn bez mapy
        // nebo z jineho zadani = vsechna.
        uint32_t reuse(const ShadowMap& drawn, uint32_t frame) noexcept
        {
            const uint32_t all = (1u << count) - 1u;
            if (!(drawn.map == map) || drawn.count != count || drawn.tileSize != tileSize || drawn.depthHalf != depthHalf
                || !(drawn.settings == settings))
            {
                return all;
            }
            uint32_t draw = 0;
            for (uint32_t i = 0; i < count; ++i)
            {
                if (!mayStay(i) || due(i, frame) || !covers(drawn.cascades[i], cascades[i]))
                {
                    draw |= 1u << i;
                }
                else
                {
                    cascades[i] = drawn.cascades[i];
                }
            }
            return draw;
        }

        // Pasma merena od pocatku kresleni, ktery se posunul o by: lezi ve svete tam, kde
        // lezela, takze se jejich obraz v mape smi dal pouzit (reuse).
        void moveOrigin(const Vec4& by) noexcept
        {
            for (uint32_t i = 0; i < count; ++i)
            {
                Cascade& c = cascades[i];
                c.x -= dot(c.axes.right, by);
                c.y -= dot(c.axes.up, by);
                c.z -= dot(c.axes.toward, by);
            }
        }

        // konec i-teho pasma od kamery: mezi rovnomernym a logaritmickym delenim
        static float splitEnd(uint32_t i, const ShadowSettings& settings) noexcept
        {
            const float part = float(i + 1) / float(settings.cascades), k = settings.nearDetail;
            return i + 1 == settings.cascades ? settings.distance
                : settings.distance * (k * std::pow(100.0f, part - 1.0f) + (1.0f - k) * part);
        }

        // Kam az od bodu saha cteni mapy kvuli mekkemu okraji (jednotky sveta).
        float softReach() const noexcept
        {
            return settings.soft() ? settings.softLimit : 0.0f;
        }

        // Pohled a projekce svetla pro i-te pasmo a jeho misto v mape.
        Mtx4 lightView(uint32_t i) const noexcept
        {
            Mtx4 m = Mtx4::Identity();
            const Axes& a = cascades[i].axes;
            const Vec4* const axes[] = { &a.right, &a.up, &a.toward };
            for (int r = 0; r < 3; ++r)
            {
                m.at(r, 0) = axes[r]->x;
                m.at(r, 1) = axes[r]->y;
                m.at(r, 2) = axes[r]->z;
            }
            return m;
        }

        Mtx4 lightProjection(uint32_t i) const noexcept
        {
            const Cascade& c = cascades[i];
            Mtx4 m = Mtx4::Identity();
            m.at(0, 0) = 1.0f / c.radius;
            m.at(0, 3) = -c.x / c.radius;
            m.at(1, 1) = 1.0f / c.radius;
            m.at(1, 3) = -c.y / c.radius;
            m.at(2, 2) = -1.0f / depthHalf;
            m.at(2, 3) = c.z / depthHalf;
            return m;
        }

        Viewport tile(uint32_t i) const noexcept
        {
            return Viewport{ (i % 2) * tileSize, (i / 2) * tileSize, tileSize, tileSize };
        }

        // Kresli se pasmo kazdy snimek? Jen v takovem se stin smi hybat, v
        // ostatnich by se trhal.
        bool everyFrame(uint32_t i) const noexcept
        {
            return interval(i) == 1;
        }

        // Ma koule (stred a polomer ve svete) v pasmu co delat? Ne, kdyz lezi
        // mimo nej, nebo kdyz je mensi nez ShadowSettings::minCasterTexels: tak maly stin by
        // v mape jen zrnil. Nekonecny polomer = ano.
        bool largeEnough(uint32_t i, float r) const noexcept
        {
            return r * float(tileSize) >= settings.minCasterTexels * cascades[i].radius;
        }

        bool casts(uint32_t i, const Vec4& center, float r) const noexcept
        {
            const Cascade& c = cascades[i];
            const float reach = c.radius + r;
            return largeEnough(i, r) && std::fabs(dot(c.axes.right, center) - c.x) <= reach
                && std::fabs(dot(c.axes.up, center) - c.y) <= reach && std::fabs(dot(c.axes.toward, center) - c.z) <= depthHalf + r;
        }

        // Radky konstant pro shadery (DrawConstants.h): 3 * i az 3 * i + 2 z
        // prostoru kamery do os svetla pasma i s pocatkem v jeho stredu,
        // 12 polomery pasem, 13 = pocet pasem, 1 / (2 * depthHalf), strana pasma, dosah,
        // 14 = ShadowSettings: lightSize (0 = okraj vsude stejny), softLimit, bias, fade.
        static constexpr int kConstantRows = 3 * kMaxCascades + 3;
        void constants(const Mtx4& view, float (*rows)[4]) const noexcept
        {
            const Vec4 eye = eyeOf(view);
            float* const radii = rows[3 * kMaxCascades];
            for (uint32_t i = 0; i < count; ++i)
            {
                const Cascade& c = cascades[i];
                const Vec4* const axes[] = { &c.axes.right, &c.axes.up, &c.axes.toward };
                const float middle[] = { c.x, c.y, c.z };
                for (int r = 0; r < 3; ++r)
                {
                    const Vec4& a = *axes[r];
                    float* const row = rows[3 * i + r];
                    for (int k = 0; k < 3; ++k)
                    {
                        row[k] = view.at(k, 0) * a.x + view.at(k, 1) * a.y + view.at(k, 2) * a.z;
                    }
                    row[3] = dot(a, eye) - middle[r];
                }
                radii[i] = c.radius;
            }
            float* const last = rows[3 * kMaxCascades + 1];
            last[0] = float(count);
            last[1] = 0.5f / depthHalf;
            last[2] = float(tileSize);
            last[3] = settings.distance;
            float* const look = rows[3 * kMaxCascades + 2];
            look[0] = settings.soft() ? settings.lightSize : 0.0f;
            look[1] = softReach();
            look[2] = std::fmin(settings.bias, ShadowSettings::kMaxBias);
            look[3] = std::fmax(settings.fade, 1e-4f);
        }

    private:

        // Smi pasmo zustat v mape i pro dalsi snimky?
        bool mayStay(uint32_t i) const noexcept
        {
            return !everyFrame(i);
        }

        // Po kolika snimcich se pasmo i kresli: nejvzdalenejsi po farInterval,
        // kazde blizsi dvakrat casteji, prvni vzdy.
        uint32_t interval(uint32_t i) const noexcept
        {
            return i == 0 ? 1u : std::max(std::bit_floor(settings.farInterval) >> (count - 1 - i), 1u);
        }

        // Je pasmo i v snimku frame na rade? Diky posunu o pul obdobi nevyjdou
        // na jeden snimek dve pasma s ruznym obdobim.
        bool due(uint32_t i, uint32_t frame) const noexcept
        {
            const uint32_t period = interval(i);
            return frame % period == period / 2;
        }

        // Kryje pasmo nakreslene driv i to, co ma kryt nove? Obe jsou o
        // kFarSlack vetsi, nez zaber potrebuje; o tolik se smi rozejit stredy.
        bool covers(const Cascade& drawn, const Cascade& wanted) const noexcept
        {
            const Axes& to = wanted.axes;
            const Axes& from = drawn.axes;
            if (drawn.radius != wanted.radius || !(dot(from.toward, to.toward) >= kMaxTurnCos))
            {
                return false;
            }
            const Vec4 middle(to.right.x * wanted.x + to.up.x * wanted.y + to.toward.x * wanted.z,
                              to.right.y * wanted.x + to.up.y * wanted.y + to.toward.y * wanted.z,
                              to.right.z * wanted.x + to.up.z * wanted.y + to.toward.z * wanted.z, 1.0f);
            // stred wanted je zaokrouhleny na mrizku, skutecny je az o pul kroku vedle
            const float rounding = float(kSieveTexels) * wanted.radius / float(tileSize);
            const float allowed = wanted.radius * (1.0f - 1.0f / (1.0f + kFarSlack)) - rounding;
            return std::fabs(dot(from.right, middle) - drawn.x) <= allowed && std::fabs(dot(from.up, middle) - drawn.y) <= allowed
                && std::fabs(dot(from.toward, middle) - drawn.z) <= allowed;
        }

        static float dot(const Vec4& a, const Vec4& b) noexcept
        {
            return a.x * b.x + a.y * b.y + a.z * b.z;
        }

        static Vec4 unit(float x, float y, float z) noexcept
        {
            const float inv = 1.0f / std::sqrt(x * x + y * y + z * z);
            return Vec4(x * inv, y * inv, z * inv, 0.0f);
        }

        // poloha kamery; pohled bez meritka ma inverzi rotace rovnou transpozici
        static Vec4 eyeOf(const Mtx4& v) noexcept
        {
            const float x = v.at(0, 3), y = v.at(1, 3), z = v.at(2, 3);
            return Vec4(-(v.at(0, 0) * x + v.at(1, 0) * y + v.at(2, 0) * z), -(v.at(0, 1) * x + v.at(1, 1) * y + v.at(2, 1) * z),
                        -(v.at(0, 2) * x + v.at(1, 2) * y + v.at(2, 2) * z), 1.0f);
        }
    };

}
