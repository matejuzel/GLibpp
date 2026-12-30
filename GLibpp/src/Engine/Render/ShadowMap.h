#pragma once

#include "Mtx4.h"
#include "ShadowSettings.h"
#include "TargetHandle.h"
#include "Vec4.h"
#include "Viewport.h"

#include <algorithm>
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
    struct ShadowMap
    {
        static constexpr uint32_t kMaxCascades = ShadowSettings::kMaxCascades;
        static constexpr uint32_t kMinSize = 256;     // mensi strana mapy se nepouzije
        static constexpr float kEdgeTexels = 4.0f;    // okraj pasma, do ktereho saha rozmazani stinu
        // Pasmo se posouva po tolika texelech, aby vzorek 3 x 3 poloprusvitneho
        // stinu (Material::shadowOpacity) stal ve svete.
        static constexpr int kSieveTexels = 3;

        static constexpr float kNormalTexels = 1.5f; // odsazeni po normale pri bias 1 (Mesh.frag, Mesh.ps.hlsl)

        // stred v osach svetla a polomer
        struct Cascade
        {
            float x, y, z, radius;
        };

        TargetHandle map = TARGET_INVALID;            // INVALID = bez stinu
        uint32_t count = 0;                           // pasem
        uint32_t tileSize = 0;                        // strana jednoho pasma v texelech
        ShadowSettings settings;                      // platne zadani, podle ktereho pasma vznikla
        float depthHalf = 0.0f;                       // polovina rozsahu hloubky, spolecna vsem pasmum
        Vec4 right, up, toward;                       // osy svetla ve svete; toward = ke svetlu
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
            s.toward = unit(towardLight.x / largest, towardLight.y / largest, towardLight.z / largest);
            // vedlejsi osy: kolmo na svetlo a na tu osu sveta, se kterou nesplyva
            s.right = std::fabs(s.toward.y) < 0.99f ? unit(s.toward.z, 0.0f, -s.toward.x) : unit(0.0f, -s.toward.z, s.toward.y);
            s.up = Vec4(s.toward.y * s.right.z - s.toward.z * s.right.y, s.toward.z * s.right.x - s.toward.x * s.right.z,
                        s.toward.x * s.right.y - s.toward.y * s.right.x, 0.0f);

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
                const float radius = (r + s.softReach()) / (1.0f - 2.0f * spare / float(s.tileSize));
                const float step = float(kSieveTexels) * 2.0f * radius / float(s.tileSize);
                const Vec4 p(eye.x + ahead.x * c, eye.y + ahead.y * c, eye.z + ahead.z * c, 1.0f);
                const Vec4 anchor(std::round(eye.x / radius) * radius, std::round(eye.y / radius) * radius, std::round(eye.z / radius) * radius, 1.0f);
                const Vec4 d(p.x - anchor.x, p.y - anchor.y, p.z - anchor.z, 0.0f);
                s.cascades[i] = { dot(s.right, anchor) + std::floor(dot(s.right, d) / step + 0.5f) * step,
                                  dot(s.up, anchor) + std::floor(dot(s.up, d) / step + 0.5f) * step, dot(s.toward, p), radius };
                largestRadius = std::fmax(largestRadius, radius);
                from = to;
            }
            // sahne i na nejvzdalenejsi roh zaberu; dal by byl za vrstvou = ve stinu
            s.depthHalf = 2.0f * largestRadius + settings.casterReach;
            out = s;
            return true;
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
        Mtx4 lightView() const noexcept
        {
            Mtx4 m = Mtx4::Identity();
            const Vec4* const axes[] = { &right, &up, &toward };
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
            return largeEnough(i, r) && std::fabs(dot(right, center) - c.x) <= reach
                && std::fabs(dot(up, center) - c.y) <= reach && std::fabs(dot(toward, center) - c.z) <= depthHalf + r;
        }

        // Radky konstant pro shadery (DrawConstants.h): 0 az 2 z prostoru kamery
        // do os svetla s pocatkem v kamere, 3 az 6 pasma (stred od kamery,
        // polomer), 7 = pocet pasem, 1 / (2 * depthHalf), strana pasma, dosah,
        // 8 = ShadowSettings: lightSize (0 = okraj vsude stejny), softLimit, bias, fade.
        static constexpr int kConstantRows = 9;
        void constants(const Mtx4& view, float (*rows)[4]) const noexcept
        {
            const Vec4 eye = eyeOf(view);
            const Vec4* const axes[] = { &right, &up, &toward };
            float origin[3];
            for (int r = 0; r < 3; ++r)
            {
                const Vec4& a = *axes[r];
                for (int c = 0; c < 3; ++c)
                {
                    rows[r][c] = view.at(c, 0) * a.x + view.at(c, 1) * a.y + view.at(c, 2) * a.z;
                }
                rows[r][3] = 0.0f;
                origin[r] = dot(a, eye);
            }
            for (uint32_t i = 0; i < count; ++i)
            {
                const Cascade& c = cascades[i];
                float* const row = rows[3 + i];
                row[0] = c.x - origin[0];
                row[1] = c.y - origin[1];
                row[2] = c.z - origin[2];
                row[3] = c.radius;
            }
            float* const last = rows[7];
            last[0] = float(count);
            last[1] = 0.5f / depthHalf;
            last[2] = float(tileSize);
            last[3] = settings.distance;
            float* const look = rows[8];
            look[0] = settings.soft() ? settings.lightSize : 0.0f;
            look[1] = softReach();
            look[2] = std::fmin(settings.bias, ShadowSettings::kMaxBias);
            look[3] = std::fmax(settings.fade, 1e-4f);
        }

    private:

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
