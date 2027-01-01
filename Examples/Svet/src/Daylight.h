#pragma once

// Skutecne slunce nad danym mistem na Zemi, barva oblohy podle jeho vysky a opar
// (backlog Funkce-94, driv priklad Tatry). Scena bez pocasi ho zapne casti "daylight":
//
//   "daylight": {
//     "latitude": 49.22,        zemepisna sirka ve stupnich
//     "dayOfYear": 172,         1 az 365 (172 = 21. cervna)
//     "northTurn": 3.58,        o kolik stupnu na vychod od osy -Z lezi skutecny sever
//     "hour": 3.5,              mistni slunecni cas na zacatku
//     "dayMinutes": 4,          za kolik minut ubehne cely den
//     "haze": 60000,            m, v teto vzdalenosti zbude z barvy 37 %
//     "valleyFog": { "range": 1000, "base": 700, "falloff": 250 }
//   }                           mlha v udolich: dohled ve vysce base, o falloff metru
//                               vys je 2,7x ridsi; kresli se misto oparu
//
// Povinna je jen sirka. Scena s pocasim (Weather.h) tuhle cast nepouzije.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>

#include "Color.h"
#include "DrawCommand.h"
#include "Json.h"
#include "Mathematics.h"
#include "SceneReader.h"
#include "Vec4.h"

namespace Daylight
{

    namespace Assets = GLibpp::Assets;
    namespace Core = GLibpp::Core;
    namespace Math = GLibpp::Math;
    namespace Render = GLibpp::Render;

    inline constexpr const char* kDaylightSection = "daylight";
    inline constexpr float kSunSize = 0.0093f;   // zdanlivy prumer slunce v radianech

    enum class Fog : uint8_t
    {
        Distance,   // opar v dalce
        Valley,     // mlha v udolich
        None,
    };

    struct ValleyFog
    {
        float range = 1000.0f;     // m, dohled ve vysce base
        float base = 0.0f;         // m
        float falloff = 250.0f;    // m
    };

    struct Settings
    {
        double latitude = 0.0;       // stupne
        int dayOfYear = 172;
        double northTurn = 0.0;      // stupne
        float startHour = 9.5f;
        double daySeconds = 24.0 * 60.0;
        float haze = 0.0f;           // m, 0 = bez oparu
        std::optional<ValleyFog> valleyFog;
    };

    inline Settings read(const Core::JsonValue& section)
    {
        Assets::warnUnknownMembers(section, "daylight",
            { "latitude", "dayOfYear", "northTurn", "hour", "dayMinutes", "haze", "valleyFog" });
        Settings settings;
        settings.latitude = section.required("latitude").realIn(-90.0f, 90.0f);
        if (const Core::JsonValue day = section.find("dayOfYear"))
        {
            settings.dayOfYear = int(day.wholeIn(1, 365));
        }
        if (const Core::JsonValue turn = section.find("northTurn"))
        {
            settings.northTurn = turn.realIn(-180.0f, 180.0f);
        }
        if (const Core::JsonValue hour = section.find("hour"))
        {
            settings.startHour = hour.realIn(0.0f, 24.0f);
        }
        if (const Core::JsonValue minutes = section.find("dayMinutes"))
        {
            settings.daySeconds = 60.0 * minutes.realIn(0.1f, 24.0f * 60.0f);
        }
        if (const Core::JsonValue haze = section.find("haze"))
        {
            settings.haze = haze.realIn(0.0f, 1e7f);
        }
        if (const Core::JsonValue fog = section.find("valleyFog"))
        {
            Assets::warnUnknownMembers(fog, "valleyFog", { "range", "base", "falloff" });
            settings.valleyFog = ValleyFog{
                .range = fog.required("range").realIn(1.0f, 1e6f),
                .base = fog.required("base").real(),
                .falloff = fog.required("falloff").realIn(1.0f, 1e5f),
            };
        }
        return settings;
    }

    // Poloha slunce na obloze, v radianech. Zjednodusene vzorce: deklinace podle
    // dne v roce kosinovou aproximaci, hodinovy uhel z mistniho slunecniho casu bez
    // casove rovnice - chyba do ~15 minut, na pohled nepodstatna.
    struct SunPosition
    {
        double elevation = 0.0;   // nad obzorem
        double azimuth = 0.0;     // od skutecneho severu po smeru hodin
    };

    // hours = 0 az 24
    inline SunPosition sunPosition(const Settings& settings, double hours)
    {
        constexpr double kPi = Math::pi;
        const double latitude = settings.latitude * kPi / 180.0;
        const double yearAngle = 2.0 * kPi / 365.0 * (settings.dayOfYear + 10);
        const double declination = -23.44 * kPi / 180.0 * std::cos(yearAngle);
        const double hourAngle = (hours - 12.0) * 15.0 * kPi / 180.0;   // rano zaporny

        const double sinElevation = std::sin(latitude) * std::sin(declination)
            + std::cos(latitude) * std::cos(declination) * std::cos(hourAngle);
        // rano (hourAngle < 0) na vychode, v poledne na jihu
        const double east = -std::sin(hourAngle);
        const double north = std::tan(declination) * std::cos(latitude) - std::sin(latitude) * std::cos(hourAngle);
        return SunPosition{
            .elevation = std::asin(std::clamp(sinElevation, -1.0, 1.0)),
            .azimuth = std::atan2(east, north),
        };
    }

    // Smer KE slunci v osach sceny (X vychod, Y nahoru, Z jih).
    inline Vec4 sunDirection(const Settings& settings, const SunPosition& sun)
    {
        const double turn = Math::deg2rad(settings.northTurn);
        const double horizontal = std::cos(sun.elevation);
        const double north = std::cos(sun.azimuth) * horizontal;   // slozka ke skutecnemu severu
        const double east = std::sin(sun.azimuth) * horizontal;    // slozka ke skutecnemu vychodu
        // skutecny sever = (sin t, 0, -cos t), skutecny vychod = (cos t, 0, sin t)
        const double x = north * std::sin(turn) + east * std::cos(turn);
        const double y = std::sin(sun.elevation);
        const double z = -north * std::cos(turn) + east * std::sin(turn);
        return Vec4(float(x), float(y), float(z), 0.0f);
    }

    // Ambientni svetlo podle vysky slunce (stupne): ve dne rozptylene svetlo z
    // oblohy prosviti i stiny (0,45), v noci jen 0,2; plynuly prechod mezi 0 a 20 stupni.
    inline float ambientLight(double elevationDeg)
    {
        constexpr double kNight = 0.2;
        constexpr double kDay = 0.45;
        const double part = std::clamp(elevationDeg / 20.0, 0.0, 1.0);
        const double smoothPart = part * part * (3.0 - 2.0 * part);
        return float(kNight + smoothPart * (kDay - kNight));
    }

    // Barva oblohy podle vysky slunce (stupne): den, zlata hodinka, soumrak, noc.
    inline Core::Color skyColor(double elevationDeg)
    {
        struct Key
        {
            double elevation;   // stupne
            float r;
            float g;
            float b;

            Core::Color color() const
            {
                return Core::Color(uint8_t(r), uint8_t(g), uint8_t(b));
            }
        };
        static constexpr Key kKeys[] = {
            { -12.0,  10.0f,  12.0f,  28.0f },  // noc
            {  -4.0,  45.0f,  50.0f,  95.0f },  // soumrak
            {   0.0, 225.0f, 135.0f,  90.0f },  // vychod / zapad
            {   8.0, 220.0f, 190.0f, 150.0f },  // zlata hodinka
            {  20.0, 150.0f, 185.0f, 225.0f },  // den
        };
        const Key& lowest = kKeys[0];
        if (elevationDeg <= lowest.elevation)
        {
            return lowest.color();
        }
        for (size_t i = 1; i < std::size(kKeys); ++i)
        {
            const Key& below = kKeys[i - 1];
            const Key& above = kKeys[i];
            if (elevationDeg <= above.elevation)
            {
                const float t = float((elevationDeg - below.elevation) / (above.elevation - below.elevation));
                const Key between{
                    .elevation = elevationDeg,
                    .r = below.r + (above.r - below.r) * t,
                    .g = below.g + (above.g - below.g) * t,
                    .b = below.b + (above.b - below.b) * t,
                };
                return between.color();
            }
        }
        return std::end(kKeys)[-1].color();
    }

    // groundBend = pokles zeme na ctverec vzdalenosti, kdyz je svet zakriveny
    inline void setFog(Render::DrawList& out, const Settings& settings, Fog fog, const Core::Color& sky, float groundBend)
    {
        // barva oblohy, jinak by vzdaleny teren koncil viditelnou hranou
        if (fog == Fog::Distance && settings.haze > 0.0f)
        {
            out.setFog(sky, 1.0f / settings.haze);
        }
        if (fog == Fog::Valley && settings.valleyFog)
        {
            const ValleyFog& valley = *settings.valleyFog;
            out.setHeightFog(sky, 1.0f / valley.range, valley.base, valley.falloff, groundBend);
        }
    }

}
