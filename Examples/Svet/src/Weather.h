#pragma once

// Pocasi, denni doba a obloha prohlizece Svet (Funkce-39).
//
// Je to cast sceny (obvykle v pocasi.json, ktery scena vklada; pro Risen ho vyrobi
// tools/risen/risenpocasi.py), bez ni ma svet pevne svetlo:
//   "weather": [ {
//       "name", "rain": 0..1, "thunder": sila, "wind": 0..1 (sila vetru ve stromech),
//       "zoneOnly": true = plati jen v zonach, klavesa P ho nenabizi,
//       "curves": { "<krivka>": [ [hodina, hodnota | r, g, b], ... ] } }, ... ]
//            hodnota behem dne: hodiny 0..24 vzestupne, mezi body linearne a pres pulnoc
//            dokola; misto seznamu smi byt jedina hodnota pro cely den. Jmena viz
//            kCurves. S "curvesBy": "sun" je misto hodiny vyska slunce nad obzorem ve
//            stupnich (-90..90, za krajnim bodem plati krajni hodnota); potrebuje skutecne
//            slunce (Daylight.h). Barvy a sily svetla smi presahnout 1: na rozsah obrazu je
//            prevede lightingAt.
//   "weatherZones": [ { "weather", "shape": "sphere" | "box", "center", "inner",
//       "outer", "fogEnd" }, ... ]
//            misto s vlastnim vzduchem (bazina, jeskyne). Uvnitr inner plati uplne,
//            k outer slabne; koule ma polomery, kvadr pulrozmery [x, y, z] podel "axes"
//            (9 cisel, tri jednotkove smery). fogEnd 0 = podle pocasi. Metry.
//   "stars": [ [rektascenze, deklinace (stupne), magnituda, barevny index B-V], ... ]
//            skutecne hvezdy; bez nich jsou nahodne. Spravne natocene jsou se skutecnym
//            sluncem.
//   "moon": { "texture", "normalMap" }
//            privracena strana Mesice (delka a sirka -90 az 90 stupnu); je to pak koule
//            osvetlena skutecnym sluncem, tedy i s fazi. Jen se skutecnym sluncem.
// Ve slozce sceny jsou k tomu obloha_mraky.png a obloha_mesic.png (barva a pruhlednost).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "AssetLoader.h"
#include "DrawCommand.h"
#include "Json.h"
#include "Mathematics.h"
#include "MeshData.h"
#include "MeshInstance.h"
#include "Mtx4.h"
#include "ResourceManager.h"
#include "SceneDescription.h"
#include "SceneReader.h"
#include "Vec4.h"

namespace Weather
{

    namespace Assets = GLibpp::Assets;
    namespace Core = GLibpp::Core;

    using Light = GLibpp::Render::LightColor;

    // casti sceny, ktere sem patri
    inline constexpr const char* kWeatherSection = "weather";
    inline constexpr const char* kZonesSection = "weatherZones";
    inline constexpr const char* kStarsSection = "stars";
    inline constexpr const char* kMoonSection = "moon";

    inline constexpr float kPi = static_cast<float>(GLibpp::Math::pi);
    inline constexpr float kHours = 24.0f;   // hodin za den
    inline constexpr float kTwoPi = static_cast<float>(2.0 * GLibpp::Math::pi);

    inline Light operator*(const Light& color, float factor)
    {
        return { color.r * factor, color.g * factor, color.b * factor };
    }

    inline Light operator+(const Light& a, const Light& b)
    {
        return { a.r + b.r, a.g + b.g, a.b + b.b };
    }

    inline Light mix(const Light& a, const Light& b, float t)
    {
        return a * (1.0f - t) + b * t;
    }

    // Plynuly prechod z 0 (x = from) do 1 (x = to), na obou koncich bez zlomu.
    inline float smooth(float from, float to, float x)
    {
        const float t = std::clamp((x - from) / (to - from), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    // Vzduch v jednom okamziku: hodnoty vsech krivek a pocasi. Samy float, takze
    // prechod mezi pocasimi i mezi stavy logiky je jedina smycka (mix).
    struct Air
    {
        Light sun{};
        Light around{};
        Light fog{};
        Light sky{};
        Light haze{};
        Light clouds{};
        Light glow{};              // zare nad obzorem na strane slunce
        float sunPower = 0.0f;
        float aroundPower = 0.0f;
        float fogStart = 0.0f;     // m; mlha houstne linearne od fogStart (0) k fogEnd (fogPower)
        float fogEnd = 1000.0f;    // m
        float fogPower = 0.0f;
        float cloudiness = 0.0f;
        float rain = 0.0f;
        float thunder = 0.0f;
        float wind = 0.0f;         // 0..1
        float glowPower = 0.0f;    // 0..1
        float fogBase = 0.0f;      // m, vyska, ve ktere plati hustota mlhy
        float fogFalloff = 0.0f;   // m, o kolik vys je mlha 2,7x ridsi; 0 = vsude stejna
    };
    inline constexpr size_t kAirFloats = sizeof(Air) / sizeof(float);
    static_assert(std::is_standard_layout_v<Air> && kAirFloats == 7 * 3 + 12);   // cte se jako pole floatu

    inline float* floats(Air& air)
    {
        return &air.sun.r;
    }

    inline const float* floats(const Air& air)
    {
        return &air.sun.r;
    }

    inline Air mix(const Air& a, const Air& b, float t)
    {
        Air out;
        for (size_t i = 0; i < kAirFloats; ++i)
        {
            floats(out)[i] = floats(a)[i] + (floats(b)[i] - floats(a)[i]) * t;
        }
        return out;
    }

    // Kam v Air patri krivka daneho jmena.
    struct CurveInfo
    {
        const char* name;
        size_t byteOffset;
        size_t valueCount;   // 3 = barva, 1 = cislo

        size_t firstFloat() const
        {
            return byteOffset / sizeof(float);
        }
    };

    inline constexpr CurveInfo kCurves[] = {
        { "sun", offsetof(Air, sun), 3 },
        { "sunPower", offsetof(Air, sunPower), 1 },
        { "ambient", offsetof(Air, around), 3 },
        { "ambientPower", offsetof(Air, aroundPower), 1 },
        { "fog", offsetof(Air, fog), 3 },
        { "fogPower", offsetof(Air, fogPower), 1 },
        { "fogStart", offsetof(Air, fogStart), 1 },
        { "fogEnd", offsetof(Air, fogEnd), 1 },
        { "sky", offsetof(Air, sky), 3 },
        { "haze", offsetof(Air, haze), 3 },
        { "clouds", offsetof(Air, cloudiness), 1 },
        { "cloudColor", offsetof(Air, clouds), 3 },
        { "glow", offsetof(Air, glow), 3 },
        { "glowPower", offsetof(Air, glowPower), 1 },
        { "fogBase", offsetof(Air, fogBase), 1 },
        { "fogFalloff", offsetof(Air, fogFalloff), 1 },
    };

    // Na cem krivky zavisi.
    struct Moment
    {
        float dayTime = 0.0f;        // cas dne v <0, 1)
        float sunElevation = 0.0f;   // stupne nad obzorem
    };

    struct Kind
    {
        struct Key
        {
            float time;
            std::array<float, 3> value;
        };

        struct Curve
        {
            const CurveInfo* info;
            std::vector<Key> keys;

            // zapise do air hodnotu krivky podle vysky slunce (stupne)
            void evaluateBySun(float elevation, Air& air) const
            {
                size_t next = 0;
                while (next < keys.size() && keys[next].time <= elevation)
                {
                    ++next;
                }
                const Key& following = keys[std::min(next, keys.size() - 1)];
                const Key& previous = keys[next > 0 ? next - 1 : 0];
                const float length = following.time - previous.time;
                write(previous, following, length > 0.0f ? (elevation - previous.time) / length : 0.0f, air);
            }

            // zapise do air hodnotu krivky v case dne dayTime
            void evaluate(float dayTime, Air& air) const
            {
                size_t next = 0;
                while (next < keys.size() && keys[next].time <= dayTime)
                {
                    ++next;
                }
                // za poslednim klicem nasleduje prvni a naopak
                const Key& following = keys[next % keys.size()];
                const Key& previous = keys[(next + keys.size() - 1) % keys.size()];

                float length = following.time - previous.time;
                if (length <= 0.0f)
                {
                    length += 1.0f;   // pres pulnoc
                }
                float passed = dayTime - previous.time;
                if (passed < 0.0f)
                {
                    passed += 1.0f;
                }
                // klice v case 0 i 1 a dayTime presne 1: usek nulove delky
                const float part = length > 0.0f ? std::min(passed / length, 1.0f) : 0.0f;
                write(previous, following, part, air);
            }

        private:

            void write(const Key& previous, const Key& following, float part, Air& air) const
            {
                float* const target = floats(air) + info->firstFloat();
                for (size_t i = 0; i < info->valueCount; ++i)
                {
                    target[i] = previous.value[i] + (following.value[i] - previous.value[i]) * part;
                }
            }
        };

        std::string name;
        bool bySun = false;   // klice krivek jsou vyska slunce ve stupnich, ne cas dne
        bool selectable = true;
        float rain = 0.0f;
        float thunder = 0.0f;
        float wind = 0.0f;
        std::vector<Curve> curves;

        Air at(const Moment& moment) const
        {
            Air air;
            air.rain = rain;
            air.thunder = thunder;
            air.wind = wind;
            for (const Curve& curve : curves)
            {
                if (bySun)
                {
                    curve.evaluateBySun(moment.sunElevation, air);
                }
                else
                {
                    curve.evaluate(moment.dayTime, air);
                }
            }
            return air;
        }
    };

    struct Zone
    {
        size_t kind = 0;
        bool box = false;
        Vec4 center{ 0.0f, 0.0f, 0.0f, 1.0f };
        Vec4 axes[3];        // kvadr: jednotkove smery hran
        float inner[3]{};    // pulrozmery; koule ma polomer v [0]
        float outer[3]{};
        float fogEnd = 0.0f;

        // jak moc plati v danem miste: 0 mimo, 1 uvnitr
        float weight(const Vec4& position) const
        {
            const Vec4 fromCenter(position.x - center.x, position.y - center.y, position.z - center.z, 0.0f);
            const int sizeCount = box ? 3 : 1;
            float result = 1.0f;
            for (int i = 0; i < sizeCount; ++i)
            {
                const float distance = box ? distanceAlong(axes[i], fromCenter) : fromCenter.length();
                if (distance >= outer[i])
                {
                    return 0.0f;
                }
                if (distance > inner[i])
                {
                    result = std::min(result, (outer[i] - distance) / (outer[i] - inner[i]));
                }
            }
            return result;
        }

    private:

        static float distanceAlong(const Vec4& axis, const Vec4& v)
        {
            return std::fabs(v.x * axis.x + v.y * axis.y + v.z * axis.z);
        }
    };

    struct Climate
    {
        std::vector<Kind> kinds;    // ty, ktere nabizi klavesa P, jsou prvni
        std::vector<Zone> zones;

        size_t selectable() const
        {
            return size_t(std::count_if(kinds.begin(), kinds.end(), [](const Kind& kind) { return kind.selectable; }));
        }

        bool needsSun() const
        {
            return std::any_of(kinds.begin(), kinds.end(), [](const Kind& kind) { return kind.bySun; });
        }

        // vzduch v danem miste a okamziku, kdyz venku panuje pocasi weather
        Air at(size_t weather, const Moment& moment, const Vec4& position) const
        {
            Air air = kinds[weather].at(moment);
            for (const Zone& zone : zones)
            {
                const float weight = zone.weight(position);
                if (weight <= 0.0f)
                {
                    continue;
                }
                Air inside = kinds[zone.kind].at(moment);
                if (zone.fogEnd > 0.0f)
                {
                    inside.fogEnd = zone.fogEnd;
                }
                if (!zone.box)
                {
                    // koule je misto pod sirym nebem: prsi tam dal
                    inside.rain = air.rain;
                    inside.thunder = air.thunder;
                    inside.wind = air.wind;
                }
                air = mix(air, inside, weight);
            }
            return air;
        }
    };

    // ---- cteni ze sceny ----

    // Seznam, ktery zacina cislem, je barva; seznam klicu zacina seznamem.
    inline bool startsWithNumber(const Core::JsonValue& list)
    {
        const Core::JsonItems items = list.items();
        return items.begin() != items.end() && (*items.begin()).isNumber();
    }

    // Klice krivky, nebo jedina hodnota, ktera plati porad.
    inline Kind::Curve readCurve(const CurveInfo& info, const Core::JsonValue& value, bool bySun)
    {
        Kind::Curve curve{
            .info = &info,
            .keys = {},
        };
        std::array<float, 4> numbers{};   // cas a nejvys tri hodnoty
        const std::span<float> values = std::span(numbers).subspan(1, info.valueCount);
        const bool isColor = info.valueCount > 1;
        const bool isConstant = value.isNumber() || (isColor && startsWithNumber(value));
        if (isConstant)
        {
            if (isColor)
            {
                value.reals(values);
            }
            else
            {
                values[0] = value.real();
            }
            curve.keys.push_back({ .time = 0.0f, .value = { numbers[1], numbers[2], numbers[3] } });
            return curve;
        }
        for (const Core::JsonValue key : value.items())
        {
            key.reals(std::span(numbers).first(1 + info.valueCount));
            const float time = bySun ? numbers[0] : numbers[0] / kHours;
            const float lowest = bySun ? -90.0f : 0.0f;
            const float highest = bySun ? 90.0f : 1.0f;
            const bool grows = curve.keys.empty() || time > curve.keys.back().time;
            if (!(time >= lowest && time <= highest) || !grows)
            {
                if (bySun)
                {
                    throw key.error("vysky slunce v krivce musi jit od -90 do 90 a rust");
                }
                throw key.error("hodiny krivky musi jit od 0 do 24 a rust");
            }
            curve.keys.push_back({ .time = time, .value = { numbers[1], numbers[2], numbers[3] } });
        }
        if (curve.keys.empty())
        {
            throw value.error("krivka nema zadny klic");
        }
        return curve;
    }

    inline Kind readKind(const Core::JsonValue& value)
    {
        Assets::warnUnknownMembers(value, "pocasi", { "name", "zoneOnly", "rain", "thunder", "wind", "curvesBy", "curves" });
        Kind kind;
        kind.name = value.required("name").text();
        if (const Core::JsonValue by = value.find("curvesBy"))
        {
            kind.bySun = by.text() == "sun";
            if (!kind.bySun && by.text() != "hour")
            {
                throw by.error("krivky jsou podle \"hour\", nebo \"sun\"");
            }
        }
        if (const Core::JsonValue zoneOnly = value.find("zoneOnly"))
        {
            kind.selectable = !zoneOnly.flag();
        }
        if (const Core::JsonValue rain = value.find("rain"))
        {
            kind.rain = rain.realIn(0.0f, 1.0f);
        }
        if (const Core::JsonValue thunder = value.find("thunder"))
        {
            kind.thunder = thunder.real();
        }
        if (const Core::JsonValue wind = value.find("wind"))
        {
            kind.wind = wind.realIn(0.0f, 1.0f);
        }
        for (const Core::JsonMember& member : value.required("curves").members())
        {
            const auto isWanted = [&member](const CurveInfo& candidate) { return member.name == candidate.name; };
            const auto info = std::find_if(std::begin(kCurves), std::end(kCurves), isWanted);
            if (info == std::end(kCurves))
            {
                throw member.value.error("krivku \"" + member.name + "\" neznam");
            }
            kind.curves.push_back(readCurve(*info, member.value, kind.bySun));
        }
        return kind;
    }

    // koule ma jeden polomer, kvadr tri pulrozmery
    inline void readExtent(const Core::JsonValue& value, bool box, float (&out)[3])
    {
        if (box)
        {
            value.reals(out);
        }
        else
        {
            out[0] = value.real();
        }
    }

    inline Zone readZone(const Core::JsonValue& value, const std::vector<Kind>& kinds)
    {
        Assets::warnUnknownMembers(value, "zony", { "weather", "shape", "center", "axes", "inner", "outer", "fogEnd" });
        Zone zone;
        const Core::JsonValue name = value.required("weather");
        const auto isWanted = [wanted = name.text()](const Kind& kind) { return kind.name == wanted; };
        const auto kind = std::find_if(kinds.begin(), kinds.end(), isWanted);
        if (kind == kinds.end())
        {
            throw name.error("takove pocasi neni");
        }
        zone.kind = size_t(kind - kinds.begin());

        const Core::JsonValue shape = value.required("shape");
        zone.box = shape.text() == "box";
        if (!zone.box && shape.text() != "sphere")
        {
            throw shape.error("tvar zony je \"sphere\", nebo \"box\"");
        }
        float center[3] = {};
        value.required("center").reals(center);
        zone.center = Vec4(center[0], center[1], center[2], 1.0f);
        if (zone.box)
        {
            float axes[9] = {};
            value.required("axes").reals(axes);
            for (int i = 0; i < 3; ++i)
            {
                zone.axes[i] = Vec4(axes[3 * i], axes[3 * i + 1], axes[3 * i + 2], 0.0f);
            }
        }
        readExtent(value.required("inner"), zone.box, zone.inner);
        readExtent(value.required("outer"), zone.box, zone.outer);
        if (const Core::JsonValue fogEnd = value.find("fogEnd"))
        {
            zone.fogEnd = fogEnd.real();
        }
        return zone;
    }

    // Pocasi ze sceny; scena bez casti "weather" = prazdne. Chyba je vyjimka.
    inline Climate load(const Assets::SceneDescription& scene)
    {
        Climate climate;
        const Assets::SceneSection* const weather = scene.section(kWeatherSection);
        if (weather == nullptr)
        {
            return climate;
        }
        for (const Core::JsonValue kind : weather->value.items())
        {
            climate.kinds.push_back(readKind(kind));
        }
        const auto isSelectable = [](const Kind& kind) { return kind.selectable; };
        std::stable_partition(climate.kinds.begin(), climate.kinds.end(), isSelectable);
        if (climate.selectable() == 0)
        {
            throw weather->value.error("aspon jedno pocasi musi byt bez zoneOnly");
        }
        if (const Assets::SceneSection* const zones = scene.section(kZonesSection))
        {
            for (const Core::JsonValue zone : zones->value.items())
            {
                climate.zones.push_back(readZone(zone, climate.kinds));
            }
        }
        return climate;
    }

    // ---- slunce, mesic a svetlo ----

    // podle krivek hry
    inline constexpr float kSunrise = 0.26f;   // 06:15
    inline constexpr float kSunset = 0.89f;    // 21:20

    // Kam na obloze: way 0 = vychod (+X), 0,5 = nejvys na jihu (+Z), 1 = zapad.
    inline Vec4 arc(float way, float height)
    {
        const float angle = way * kPi;
        const Vec4 direction(std::cos(angle), std::sin(angle) * height, 0.45f * std::sin(angle), 0.0f);
        return direction * (1.0f / direction.length());
    }

    inline Vec4 sunDirection(float dayTime)
    {
        return arc((dayTime - kSunrise) / (kSunset - kSunrise), 1.1f);
    }

    inline Vec4 moonDirection(float dayTime)
    {
        const float throughMidnight = dayTime < 0.5f ? 1.0f : 0.0f;
        const float nightLength = 1.0f - kSunset + kSunrise;
        return arc((dayTime - kSunset + throughMidnight) / nightLength, 0.8f);
    }

    // Co je na obloze a kde.
    struct Heavens
    {
        Vec4 sun;                    // jednotkove smery od pozorovatele
        Vec4 moon;
        Vec4 moonNorth{ 0.0f, 1.0f, 0.0f, 0.0f };   // kam miri severni pol Mesice
        float moonLight = 1.0f;      // kolik sviti proti uplnku
        bool sunUp = false;          // sviti slunce, jinak mesic
        float night = 0.0f;          // 0 den, 1 hluboka noc
        Mtx4 starsTurn = Mtx4::Identity();   // ze souradnic hvezd do sveta
        float fadeHeight = 0.10f;    // sinus vysky, pod kterou svetlo nad obzorem slabne
        bool real = false;           // slunce ve skutecne velikosti a zare kolem nej
    };

    // Obloha podle hry: slunce i mesic obihaji kazdy den stejne.
    inline Heavens gameHeavens(float dayTime)
    {
        const bool morning = dayTime < 0.5f;
        return {
            .sun = sunDirection(dayTime),
            .moon = moonDirection(dayTime),
            .sunUp = dayTime >= kSunrise && dayTime < kSunset,
            .night = morning ? 1.0f - smooth(0.20f, 0.27f, dayTime) : smooth(0.89f, 0.94f, dayTime),
            .starsTurn = Mtx4::RotationX(dayTime * kTwoPi),
        };
    }

    // Obloha se skutecnym sluncem a mesicem.
    inline Heavens realHeavens(const Vec4& towardSun, float sunElevation, const Vec4& towardMoon, const Vec4& moonNorth,
        const Mtx4& starsTurn)
    {
        const float between = towardSun.x * towardMoon.x + towardSun.y * towardMoon.y + towardSun.z * towardMoon.z;
        const float lit = 0.5f - 0.5f * between;   // osvetlena cast kotouce
        return {
            .sun = towardSun,
            .moon = towardMoon,
            .moonNorth = moonNorth,
            .moonLight = std::pow(lit, 1.5f),
            .sunUp = towardSun.y > 0.0f,
            .night = 1.0f - smooth(-12.0f, -3.0f, sunElevation),
            .starsTurn = starsTurn,
            .fadeHeight = 0.03f,
            .real = true,
        };
    }

    struct Flash
    {
        float power = 0.0f;                       // 0 = nic, 1 = nejjasnejsi
        Vec4 toward{ 0.0f, 1.0f, 0.0f, 0.0f };    // smer k blesku
    };

    // Blesk v case behu. Rozhoduje se po usecich 2,5 s z cisla useku, takze
    // stejny cas da vzdy stejny obraz a smer se behem zablesku nemeni.
    inline Flash lightning(double seconds, float thunder)
    {
        constexpr double kSlotSeconds = 2.5;
        constexpr float kHalfMax = 65535.0f;   // nejvyssi hodnota poloviny hashe
        const double slot = std::floor(seconds / kSlotSeconds);

        // nahodna cisla useku: promichane bity jeho poradi (konstanty bezneho hashe)
        uint32_t hash = static_cast<uint32_t>(static_cast<int64_t>(slot)) * 2654435761u;
        hash ^= hash >> 15;
        hash *= 2246822519u;
        hash ^= hash >> 13;
        const float chance = float(hash & 0xFFFFu) / kHalfMax;
        if (chance >= thunder * 45.0f)
        {
            return {};
        }

        const float startsAt = float(hash >> 16) / kHalfMax * 1.5f;
        const float sinceFirst = static_cast<float>(seconds - slot * kSlotSeconds) - startsAt;
        if (sinceFirst < 0.0f)
        {
            return {};
        }
        const float first = std::exp(-sinceFirst * 11.0f);
        const float sinceSecond = sinceFirst - 0.16f;   // druhy, slabsi zablesk
        const float second = sinceSecond > 0.0f ? 0.7f * std::exp(-sinceSecond * 6.0f) : 0.0f;

        // odkudkoli z okoli, 25 az 50 stupnu nad obzorem: dlouhe stiny
        hash = (hash ^ (hash >> 16)) * 3266489917u;
        const float around = float(hash & 0xFFFFu) / kHalfMax * kTwoPi;
        const float height = 0.44f + 0.43f * float(hash >> 16) / kHalfMax;
        const float horizontal = std::cos(height);

        Flash flash;
        flash.power = std::min(1.0f, first + second);
        flash.toward = Vec4(std::cos(around) * horizontal, std::sin(height), std::sin(around) * horizontal, 0.0f);
        return flash;
    }

    struct Lighting
    {
        Vec4 toward{ 0.0f, 1.0f, 0.0f, 0.0f };
        Light diffuse{};
        Light ambient{};
        // barvy oblohy 0..1
        Light sky{};
        Light haze{};
        Light fog{};
        Light clouds{};
        Light glow{};
        float fogDensity = 0.0f;
        float night = 0.0f;    // 0 den, 1 hluboka noc
    };

    // Jedna slozka barvy na rozsah obrazu: hra sviti silou az kolem 5 a obraz
    // pak stlaci; tady totez udela se souctem slunce a okoli krivka 1 - e^(-x).
    inline void compressLight(float direct, float around, float& diffuse, float& ambient)
    {
        const float total = direct + around;
        const float shown = 1.0f - std::exp(-1.5f * total);
        ambient = total > 0.0f ? shown * around / total : 0.0f;
        diffuse = shown - ambient;
    }

    // Hra obraz nakonec zesvetli (HDR a zare); stredni tony se tu zvednou.
    inline float brightened(float value)
    {
        return 1.0f - std::pow(1.0f - std::clamp(value, 0.0f, 1.0f), 1.6f);
    }

    inline Light brightened(const Light& color)
    {
        return { brightened(color.r), brightened(color.g), brightened(color.b) };
    }

    // Smerove svetlo (a mapa stinu) je jen jedno: dokud blesk sviti vic nez
    // slunce nebo mesic, patri jemu a oni zatim sviti ze vsech stran.
    inline Lighting lightingAt(const Air& air, const Heavens& heavens, const Flash& flash)
    {
        Lighting out;
        out.toward = heavens.sunUp ? heavens.sun : heavens.moon;
        out.night = heavens.night;

        // tesne nad obzorem slabne, at se slunce s mesicem vystrida bez skoku
        const Light sun = air.sun * (air.sunPower * (heavens.sunUp ? 1.0f : heavens.moonLight) * smooth(0.0f, heavens.fadeHeight, out.toward.y));
        const Light bolt = Light{ 2.6f, 2.9f, 3.6f } * flash.power;
        const Light boltGlow = Light{ 0.35f, 0.4f, 0.5f } * flash.power;
        const bool fromBolt = bolt.g > std::max({ sun.r, sun.g, sun.b });
        if (fromBolt)
        {
            out.toward = flash.toward;
        }
        const Light direct = fromBolt ? bolt : sun;
        // slabsi z obou svetel do okoli, polovicni: plochy k nemu jsou v prumeru sikmo
        const Light weaker = fromBolt ? sun : bolt;
        const Light around = air.around * air.aroundPower + boltGlow + weaker * 0.5f;
        compressLight(direct.r, around.r, out.diffuse.r, out.ambient.r);
        compressLight(direct.g, around.g, out.diffuse.g, out.ambient.g);
        compressLight(direct.b, around.b, out.diffuse.b, out.ambient.b);

        const Light sunInClouds = air.sun * (std::min(air.sunPower, 5.0f) * 0.07f);
        out.sky = brightened(air.sky + boltGlow);
        out.haze = brightened(air.haze + boltGlow);
        out.fog = brightened(air.fog + boltGlow);
        out.clouds = brightened(air.clouds + sunInClouds + boltGlow);
        out.glow = brightened(air.glow);

        // linearni mlha hry -> hustota; o neco ridsi, at blizke veci nezesednou
        out.fogDensity = 0.75f * air.fogPower / std::max(air.fogEnd - air.fogStart, 20.0f);
        return out;
    }

    // 0..1 -> 0..255
    inline uint8_t colorByte(float value)
    {
        return static_cast<uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
    }

    inline GLibpp::Core::Color color(const Light& light, float alpha = 1.0f)
    {
        return GLibpp::Core::Color(colorByte(light.r), colorByte(light.g), colorByte(light.b), colorByte(alpha));
    }

    // ---- obloha a dest ----
    //
    // Obloha jsou pruhledne vrstvy kolem kamery kreslene pred svetem: hloubku
    // nezapisuji, takze je svet prekryje. Barvu vrstvy dava odstin instance,
    // tvar prechodu alfa vrcholu.
    class Sky
    {
    public:

        // kolik prikazu nejvys prida draw + drawRain
        static constexpr size_t kLayerCommands = 20;
        static constexpr size_t kRainCommands = 1 + 3 * 4 * 3;      // svetlo a kostky blizkeho deste
        static constexpr size_t kRainFarCommands = 5 * 4 * 5;
        static constexpr float kRadius = 1000.0f;   // vzdalenost vrstev oblohy od kamery, blizka rovina musi byt pred nimi
        static constexpr size_t kCommands = kLayerCommands + kRainCommands + kRainFarCommands;

        void setup(const Assets::SceneDescription& scene, GLibpp::Assets::AssetLoader& assets, GLibpp::Assets::ResourceManager& resources)
        {
            using namespace GLibpp::Assets;
            const MaterialHandle plain = resources.materialRegister({
                .shader = FragmentShaderId::TexturedLitColored,
                .blend = true,
            });
            const MaterialHandle cloud = resources.materialRegister({
                .shader = FragmentShaderId::TexturedLitColored,
                .texture = assets.texture("obloha_mraky.png"),
                .blend = true,
                .motion = {
                    .scrollU = 0.0022f,
                    .scrollV = 0.0009f,
                },
            });
            const MaterialHandle moonFace = resources.materialRegister({
                .shader = FragmentShaderId::TexturedLitColored,
                .texture = assets.texture("obloha_mesic.png"),
                .blend = true,
            });
            const auto registerMeshInstance = [&](GLibpp::Geometry::MeshData&& mesh, MaterialHandle material)
            {
                return MeshInstance{
                    .mesh = resources.meshRegister(std::move(mesh)),
                    .material = material,
                };
            };

            m_haze = registerMeshInstance(dome(hazeOpacity), plain);
            m_horizon = registerMeshInstance(dome(horizonOpacity), plain);
            m_cover = registerMeshInstance(dome([](float) { return 1.0f; }), plain);
            // pruhlednost texturovane vrstvy dava jen alfa vrcholu, proto
            // hotove site pro kazdy stupen oblacnosti
            for (size_t i = 0; i < kCloudLevels; ++i)
            {
                const float level = float(i + 1) / float(kCloudLevels);
                const auto cloudOpacity = [level](float height) { return level * smooth(0.02f, 0.22f, height); };
                m_clouds[i] = registerMeshInstance(dome(cloudOpacity), cloud);
            }
            m_thinHorizon = registerMeshInstance(dome(thinHorizonOpacity), plain);
            m_glow = registerMeshInstance(dome([](float height, float side) { return glowOpacity(height, side); }), plain);
            m_aureole = registerMeshInstance(disc(kAureoleRadius, aureoleOpacity), plain);
            m_realDisc = registerMeshInstance(disc(kRealSunRadius, sunOpacity), plain);
            m_halo = registerMeshInstance(disc(kHaloRadius, haloOpacity), plain);
            m_disc = registerMeshInstance(disc(kSunRadius, sunOpacity), plain);
            for (size_t i = 0; i < kMoonLevels; ++i)
            {
                const float opacity = float(i + 1) / float(kMoonLevels);
                m_moon[i] = registerMeshInstance(quad(kMoonHalfSize, opacity), moonFace);
            }
            const SceneSection* const catalogue = scene.section(kStarsSection);
            m_realStars = catalogue != nullptr;
            if (const SceneSection* const moon = scene.section(kMoonSection))
            {
                warnUnknownMembers(moon->value, "moon", { "texture", "normalMap" });
                const MaterialHandle surface = resources.materialRegister({
                    .shader = FragmentShaderId::TexturedLitColored,
                    .texture = assets.texture(moon->value.required("texture").text()),
                    .blend = true,
                    .cullBack = true,
                    .normalMap = assets.texture(moon->value.required("normalMap").text()),
                });
                for (size_t i = 0; i < kGlobeLevels; ++i)
                {
                    m_globe[i] = registerMeshInstance(nearSide(float(i + 1) / float(kGlobeLevels)), surface);
                }
                m_hasGlobe = true;
            }
            m_stars[0] = registerMeshInstance(m_realStars ? starsOf(catalogue->value, 1.0f) : stars(), plain);
            for (size_t i = 1; i < kStarSizes; ++i)
            {
                m_stars[i] = m_realStars
                    ? registerMeshInstance(starsOf(catalogue->value, std::pow(kStarShrink, float(i))), plain)
                    : m_stars[0];
            }
            m_rain = registerMeshInstance(rain(), plain);
            m_rainFar = registerMeshInstance(rainFar(), plain);
        }

        // fov = svisly zorny uhel ve stupnich: v priblizeni maji byt hvezdy porad jen body
        void draw(GLibpp::Render::DrawList& out, const Vec4& eye, float fov, const Heavens& heavens, const Air& air,
            const Lighting& light, const Flash& flash) const
        {
            const Mtx4 here = Mtx4::Translation(eye.x, eye.y, eye.z);
            const float clearSky = 1.0f - smooth(0.45f, 0.95f, air.cloudiness);   // kolik oblohy je videt

            setLayerLight(out, kWhite);   // vrstvy maji primo sve barvy
            const float shrink = std::log(std::max(fov, 0.1f) / kUsualFov) / std::log(kStarShrink);
            const size_t starSize = size_t(std::clamp(std::lround(shrink), 0L, long(kStarSizes) - 1));
            drawLayer(out, m_stars[starSize], here * heavens.starsTurn, m_realStars ? kWhite : kPaleBlue, light.night * clearSky);
            drawLayer(out, m_haze, here, light.haze, 1.0f);
            if (heavens.real)
            {
                // obzor pod slunce, aby zapadalo v plne barve
                drawLayer(out, m_thinHorizon, here, light.fog, 1.0f);
                drawRealSun(out, here, heavens.sun, air, light.glow, clearSky);
            }
            else
            {
                drawSun(out, here, heavens.sun, air, clearSky);
            }
            if (heavens.real && m_hasGlobe)
            {
                drawGlobe(out, here, heavens, light, clearSky);
            }
            else
            {
                const float moonSize = heavens.real ? 0.3f : 1.0f;
                drawMoon(out, here, heavens.moon, moonSize, light.night * clearSky, light.night);
            }
            drawClouds(out, here, air.cloudiness, light.clouds);
            // zare v mracich, odkud blesk sviti
            drawLayer(out, m_halo, here * facing(flash.toward), kPaleBlue, 0.9f * flash.power);
            if (!heavens.real)
            {
                drawLayer(out, m_horizon, here, light.fog, 1.0f);   // dalka sveta mizi v teze barve
            }
        }

        // Dest: kostky s kapkami, ktere stoji ve svete a dokola padaji; kresli
        // se kolem kamery az po svete.
        void drawRain(GLibpp::Render::DrawList& out, const Vec4& eye, double seconds, const Air& air,
            const Lighting& light) const
        {
            if (air.rain < 0.01f)
            {
                return;
            }
            setLayerLight(out, kWhite);
            const Light tone = light.fog * 1.2f + Light{ 0.12f, 0.13f, 0.15f };
            const float opacity = std::min(1.0f, std::sqrt(air.rain) * 0.6f);
            MeshInstance drops = m_rain;
            drops.color = color(tone, opacity);

            const float fallen = float(std::fmod(seconds * 15.0, double(kRainBox)));
            const auto cell = [](float x) { return std::floor(x / kRainBox) * kRainBox; };
            for (int z = -1; z <= 1; ++z)
            {
                for (int y = -1; y <= 2; ++y)
                {
                    for (int x = -1; x <= 1; ++x)
                    {
                        const Mtx4 boxPlace = Mtx4::Translation(
                            cell(eye.x) + float(x) * kRainBox,
                            cell(eye.y) + float(y) * kRainBox - fallen,
                            cell(eye.z) + float(z) * kRainBox);
                        out.drawMesh(boxPlace, drops);
                    }
                }
            }
            drawRainFar(out, eye, seconds, drops.color);
        }

    private:

        using MeshData = GLibpp::Geometry::MeshData;
        using MeshInstance = GLibpp::Assets::MeshInstance;

        static constexpr float kHaloRadius = 620.0f;
        static constexpr float kSunRadius = 34.0f;
        static constexpr float kRealSunRadius = 8.0f;   // skutecny kotouc 4,65, kraj je rozplyly
        static constexpr float kAureoleRadius = 260.0f;
        static constexpr float kMoonHalfSize = 38.0f;
        static constexpr float kRainBox = 9.0f;         // hrana kostky s kapkami, m
        static constexpr float kRainFarBox = 18.0f;
        static constexpr size_t kCloudLevels = 24;
        static constexpr size_t kMoonLevels = 24;
        static constexpr size_t kStarSizes = 8;
        static constexpr float kStarShrink = 0.4f;     // kolikrat je dalsi velikost mensi
        static constexpr float kUsualFov = 60.0f;
        static constexpr size_t kGlobeLevels = 12;
        static constexpr float kGlobeRadius = 6.5f;     // skutecny mesic 4,5
        static constexpr Light kWhite{ 1.0f, 1.0f, 1.0f };
        static constexpr Light kPaleBlue{ 0.85f, 0.9f, 1.0f };

        // ---- kresleni vrstev ----

        // Svetlo jen ze vsech stran: vrstva ma vsude stejny jas.
        static void setLayerLight(GLibpp::Render::DrawList& out, const Light& ambient)
        {
            const Vec4 up(0.0f, 1.0f, 0.0f, 0.0f);
            const Light noDiffuse{};
            out.setLight(up, noDiffuse, ambient);
        }

        static void drawLayer(GLibpp::Render::DrawList& out, MeshInstance layer, const Mtx4& world,
            const Light& tone, float opacity)
        {
            if (opacity < 0.004f)
            {
                return;   // na obrazku by nebyla videt
            }
            layer.color = color(tone, opacity);
            out.drawMesh(world, layer);
        }

        // Ktera z levelCount hotovych siti odpovida pruhlednosti; -1 = zadna.
        static int levelIndex(float opacity, size_t levelCount)
        {
            return int(std::lround(opacity * float(levelCount))) - 1;
        }

        // Barva slunce v plnem jasu: zapad ma v krivkach slabou, kotouc sviti porad.
        static Light sunTone(const Air& air)
        {
            const float strongest = std::max({ air.sun.r, air.sun.g, air.sun.b, 0.05f });
            return air.sun * (1.0f / strongest);
        }

        // Zare nad obzorem na strane slunce, jasny kruh kolem nej a maly kotouc.
        void drawRealSun(GLibpp::Render::DrawList& out, const Mtx4& here, const Vec4& direction, const Air& air,
            const Light& glow, float clearSky) const
        {
            const float horizontal = std::hypot(direction.x, direction.z);
            if (horizontal > 1e-4f)
            {
                const Vec4 flat(direction.x / horizontal, 0.0f, direction.z / horizontal, 0.0f);
                drawLayer(out, m_glow, here * facing(flat), glow, air.glowPower * clearSky);
            }
            const float risen = smooth(-0.035f, -0.01f, direction.y);   // z hor je videt kus pod vodorovnou
            if (risen <= 0.0f)
            {
                return;
            }
            const Mtx4 place = here * facing(direction);
            const float high = smooth(0.0f, 0.35f, direction.y);
            const Light tone = mix(glow, sunTone(air), smooth(0.05f, 0.3f, direction.y));
            drawLayer(out, m_aureole, place, mix(tone, kWhite, 0.25f + 0.5f * high), risen * (0.25f + 0.75f * clearSky));
            drawLayer(out, m_realDisc, place, mix(tone, kWhite, 0.65f + 0.35f * high), risen * clearSky);
        }

        void drawSun(GLibpp::Render::DrawList& out, const Mtx4& here, const Vec4& direction, const Air& air,
            float clearSky) const
        {
            const Mtx4 place = here * facing(direction);
            const float risen = smooth(-0.10f, 0.02f, direction.y);
            const Light tone = sunTone(air);
            drawLayer(out, m_halo, place, mix(tone, kWhite, 0.15f), risen * (0.3f + 0.7f * clearSky));
            drawLayer(out, m_disc, place, mix(tone, kWhite, 0.6f), risen * clearSky);
        }

        // visible = jak moc je mesic videt (noc a mraky)
        void drawMoon(GLibpp::Render::DrawList& out, const Mtx4& here, const Vec4& direction, float size, float visible, float night) const
        {
            if (night <= 0.0f || direction.y <= 0.0f)
            {
                return;
            }
            const Mtx4 place = here * facing(direction) * Mtx4::Scaling(size, size, 1.0f);
            drawLayer(out, m_halo, place, Light{ 0.5f, 0.6f, 0.75f }, 0.35f * visible);
            const int level = levelIndex(visible * smooth(0.0f, 0.05f, direction.y), kMoonLevels);
            if (level >= 0)
            {
                out.drawMesh(place, m_moon[size_t(level)]);
            }
        }

        // Mesic jako koule osvetlena sluncem. Neosvetlena cast ma barvu oblohy.
        void drawGlobe(GLibpp::Render::DrawList& out, const Mtx4& here, const Heavens& heavens, const Lighting& light,
            float clearSky) const
        {
            const float visible = clearSky * (0.4f + 0.6f * light.night) * smooth(-0.03f, 0.03f, heavens.moon.y);
            const int level = levelIndex(visible, kGlobeLevels);
            if (level < 0)
            {
                return;
            }
            drawLayer(out, m_halo, here * facing(heavens.moon) * Mtx4::Scaling(0.3f, 0.3f, 1.0f), Light{ 0.5f, 0.6f, 0.75f },
                0.35f * visible * light.night * heavens.moonLight);

            // osy koule: Z k nam, Y k jejimu severu, X = Y x Z
            const Vec4 toUs = heavens.moon * -1.0f;
            const Vec4& north = heavens.moonNorth;
            const float along = north.x * toUs.x + north.y * toUs.y + north.z * toUs.z;
            const Vec4 leaning(north.x - toUs.x * along, north.y - toUs.y * along, north.z - toUs.z * along, 0.0f);
            const Vec4 up = leaning * (1.0f / std::max(leaning.length(), 1e-4f));
            Mtx4 place = Mtx4::Identity();
            const Vec4 axes[3] = { Vec4(up.y * toUs.z - up.z * toUs.y, up.z * toUs.x - up.x * toUs.z, up.x * toUs.y - up.y * toUs.x, 0.0f), up, toUs };
            for (int axis = 0; axis < 3; ++axis)
            {
                place.at(0, axis) = axes[axis].x * kGlobeRadius;
                place.at(1, axis) = axes[axis].y * kGlobeRadius;
                place.at(2, axis) = axes[axis].z * kGlobeRadius;
            }
            place.at(0, 3) = heavens.moon.x * kRadius;
            place.at(1, 3) = heavens.moon.y * kRadius;
            place.at(2, 3) = heavens.moon.z * kRadius;

            constexpr float kSurface = 0.6f;   // prumerny jas textury
            out.setLight(heavens.sun, Light{ 1.35f, 1.33f, 1.28f }, light.sky * (0.9f / kSurface) + Light{ 0.006f, 0.008f, 0.012f });
            out.drawMesh(here * place, m_globe[size_t(level)]);
            setLayerLight(out, kWhite);
        }

        void drawClouds(GLibpp::Render::DrawList& out, const Mtx4& here, float cloudiness, const Light& tone) const
        {
            drawLayer(out, m_cover, here, tone, 0.85f * smooth(0.5f, 1.0f, cloudiness));
            const int level = levelIndex(smooth(0.05f, 0.75f, cloudiness), kCloudLevels);
            if (level >= 0)
            {
                setLayerLight(out, tone);   // texturu obarvi svetlo
                out.drawMesh(here, m_clouds[size_t(level)]);
                setLayerLight(out, kWhite);
            }
        }

        // Zavoje deste v dalce: vetsi kostky s ridsimi, ale sirsimi kapkami,
        // tenke by se tam ztratily pod velikosti pixelu. Kostka u kamery a na
        // okraji mizi do ztracena (podle vodorovne vzdalenosti stredu), takze
        // siroke kapky nerusi zblizka a kostky pri letu nenaskakuji.
        void drawRainFar(GLibpp::Render::DrawList& out, const Vec4& eye, double seconds,
            const GLibpp::Core::Color& tone) const
        {
            constexpr float kHalfBox = 0.5f * kRainFarBox;
            constexpr float kVisibleTo = 2.5f * kRainFarBox;   // nova kostka prijde az v teto vzdalenosti
            const auto cell = [](float x) { return std::floor(x / kRainFarBox) * kRainFarBox; };
            const float fallen = float(std::fmod(seconds * 13.0, double(kRainFarBox)));
            const float baseX = cell(eye.x);
            const float baseY = cell(eye.y) - fallen;
            const float baseZ = cell(eye.z);
            MeshInstance drops = m_rainFar;
            for (int z = -2; z <= 2; ++z)
            {
                for (int x = -2; x <= 2; ++x)
                {
                    const float left = baseX + float(x) * kRainFarBox;
                    const float front = baseZ + float(z) * kRainFarBox;
                    const float distance = std::hypot(left + kHalfBox - eye.x, front + kHalfBox - eye.z);
                    const float fadeIn = smooth(9.0f, 22.0f, distance);
                    const float fadeOut = 1.0f - smooth(30.0f, kVisibleTo, distance);
                    drops.color = tone;
                    drops.color.a = static_cast<uint8_t>(float(tone.a) * (fadeIn * fadeOut) + 0.5f);
                    if (drops.color.a == 0)
                    {
                        continue;
                    }
                    for (int y = -1; y <= 2; ++y)
                    {
                        out.drawMesh(Mtx4::Translation(left, baseY + float(y) * kRainFarBox, front), drops);
                    }
                }
            }
        }

        // ---- kryti vrstev: 0 pruhledna, 1 plna ----
        // height = sinus vysky nad obzorem, distance = 0 stred kruhu, 1 kraj

        static float hazeOpacity(float height)
        {
            return height <= 0.0f ? 1.0f : std::pow(1.0f - height, 3.5f);
        }

        static float horizonOpacity(float height)
        {
            return 1.0f - smooth(0.0f, 0.13f, height);
        }

        static float thinHorizonOpacity(float height)
        {
            return 1.0f - smooth(-0.01f, 0.05f, height);
        }

        static float haloOpacity(float distance)
        {
            return 0.75f * std::pow(1.0f - distance, 2.2f);
        }

        // side = kosinus vodorovneho uhlu od slunce
        static float glowOpacity(float height, float side)
        {
            const float toSun = std::pow(0.5f + 0.5f * side, 3.0f);
            return toSun * (height <= 0.0f ? 1.0f : std::pow(1.0f - height, 7.0f));
        }

        static float aureoleOpacity(float distance)
        {
            return 0.95f * std::pow(1.0f - distance, 4.5f);
        }

        static float sunOpacity(float distance)
        {
            return 1.0f - smooth(0.55f, 1.0f, distance);
        }

        // ---- site ----

        // barva vrcholu: bila s danym krytim (0xAARRGGBB)
        static uint32_t white(float opacity)
        {
            return (uint32_t(colorByte(opacity)) << 24) | 0xFFFFFFu;
        }

        // Prida vrchol i jeho index: trojuhelniky, ktere vrcholy nesdileji.
        static void addVertex(MeshData& mesh, const Vec4& position, float opacity)
        {
            mesh.indices.push_back(uint32_t(mesh.positions.size()));
            mesh.positions.push_back(position);
            mesh.colors.push_back(white(opacity));
        }

        // nahodna cisla, pri kazdem behu stejna
        struct RandomSequence
        {
            uint32_t state = 12345;

            // dalsi cislo, 0 <= x < 1
            float next01()
            {
                state = state * 1664525u + 1013904223u;   // linearni kongruencni generator
                return float(state >> 8) / 16777216.0f;   // hornich 24 bitu / 2^24
            }
        };

        // Natoceni, ktere ploche tvary lezici pred kamerou (-Z) presune do
        // daneho smeru (jednotkoveho).
        static Mtx4 facing(const Vec4& direction)
        {
            const float horizontal = std::sqrt(direction.x * direction.x + direction.z * direction.z);
            // primo nahoru nebo dolu je prava strana libovolna
            const Vec4 right = horizontal > 1e-4f
                ? Vec4(-direction.z / horizontal, 0.0f, direction.x / horizontal, 0.0f)
                : Vec4(1.0f, 0.0f, 0.0f, 0.0f);
            // vektorovy soucin right x direction
            const Vec4 up(
                right.y * direction.z - right.z * direction.y,
                right.z * direction.x - right.x * direction.z,
                right.x * direction.y - right.y * direction.x,
                0.0f);
            Mtx4 rotation = Mtx4::Identity();
            rotation.at(0, 0) = right.x;
            rotation.at(1, 0) = right.y;
            rotation.at(2, 0) = right.z;
            rotation.at(0, 1) = up.x;
            rotation.at(1, 1) = up.y;
            rotation.at(2, 1) = up.z;
            rotation.at(0, 2) = -direction.x;
            rotation.at(1, 2) = -direction.y;
            rotation.at(2, 2) = -direction.z;
            return rotation;
        }

        // Koule kolem kamery; opacityAt(sinus vysky nad obzorem), nebo jeste s kosinem
        // vodorovneho uhlu od smeru -Z. UV je pohled
        // na vodorovnou vrstvu mraku nad hlavou.
        template <typename Opacity>
        static MeshData dome(const Opacity& opacityAt)
        {
            // u obzoru husteji, tam se kryti meni nejrychleji
            constexpr float kRingDegrees[] = { -90, -20, 0, 1, 2, 3.5f, 5, 7, 9, 12, 16, 21, 27, 34, 42, 52, 64, 77, 90 };
            constexpr float kDegreesToRadians = 0.01745329f;
            constexpr uint32_t kAround = 48;
            constexpr uint32_t kRings = uint32_t(std::size(kRingDegrees));
            constexpr uint32_t kRingVertices = kAround + 1;   // posledni lezi na prvnim
            MeshData mesh;
            for (const float degrees : kRingDegrees)
            {
                const float height = std::sin(degrees * kDegreesToRadians);
                const float ringRadius = std::cos(degrees * kDegreesToRadians);
                const float uvScale = 0.42f / (std::max(height, 0.0f) + 0.16f);
                for (uint32_t i = 0; i <= kAround; ++i)
                {
                    const float angle = float(i) / float(kAround) * kTwoPi;
                    const float x = std::cos(angle) * ringRadius;
                    const float z = std::sin(angle) * ringRadius;
                    mesh.positions.push_back(Vec4(x * kRadius, height * kRadius, z * kRadius, 1.0f));
                    mesh.uvs.push_back(x * uvScale);
                    mesh.uvs.push_back(z * uvScale);
                    if constexpr (std::is_invocable_v<Opacity, float, float>)
                    {
                        mesh.colors.push_back(white(opacityAt(height, -std::sin(angle))));
                    }
                    else
                    {
                        mesh.colors.push_back(white(opacityAt(height)));
                    }
                }
            }
            for (uint32_t ring = 0; ring + 1 < kRings; ++ring)
            {
                for (uint32_t i = 0; i < kAround; ++i)
                {
                    const uint32_t lower = ring * kRingVertices + i;
                    const uint32_t upper = lower + kRingVertices;
                    mesh.indices.insert(mesh.indices.end(), {
                        lower, lower + 1, upper,
                        upper, lower + 1, upper + 1,
                    });
                }
            }
            return mesh;
        }

        // Kruh ve vzdalenosti kRadius; opacityAt(0 stred .. 1 kraj).
        template <typename Opacity>
        static MeshData disc(float radius, const Opacity& opacityAt)
        {
            constexpr uint32_t kAround = 40;
            constexpr uint32_t kRings = 12;
            constexpr uint32_t kRingVertices = kAround + 1;   // posledni lezi na prvnim
            MeshData mesh;
            for (uint32_t ring = 0; ring <= kRings; ++ring)
            {
                const float distance = float(ring) / float(kRings);
                const uint32_t vertexColor = white(opacityAt(distance));
                for (uint32_t i = 0; i <= kAround; ++i)
                {
                    const float angle = float(i) / float(kAround) * kTwoPi;
                    const float x = std::cos(angle) * distance * radius;
                    const float y = std::sin(angle) * distance * radius;
                    mesh.positions.push_back(Vec4(x, y, -kRadius, 1.0f));
                    mesh.colors.push_back(vertexColor);
                }
            }
            for (uint32_t ring = 0; ring < kRings; ++ring)
            {
                for (uint32_t i = 0; i < kAround; ++i)
                {
                    const uint32_t inner = ring * kRingVertices + i;
                    const uint32_t outer = inner + kRingVertices;
                    mesh.indices.insert(mesh.indices.end(), {
                        inner, outer, outer + 1,
                        inner, outer + 1, inner + 1,
                    });
                }
            }
            return mesh;
        }

        static MeshData quad(float halfSize, float opacity)
        {
            MeshData mesh;
            mesh.positions = {
                Vec4(-halfSize, -halfSize, -kRadius, 1.0f),
                Vec4(halfSize, -halfSize, -kRadius, 1.0f),
                Vec4(halfSize, halfSize, -kRadius, 1.0f),
                Vec4(-halfSize, halfSize, -kRadius, 1.0f),
            };
            mesh.uvs = {
                0, 1,
                1, 1,
                1, 0,
                0, 0,
            };
            mesh.colors.assign(4, white(opacity));
            mesh.indices = {
                0, 1, 2,
                0, 2, 3,
            };
            return mesh;
        }

        // Privracena pulka koule o polomeru 1: +Z k nam, +Y sever, delka roste k +X.
        static MeshData nearSide(float opacity)
        {
            constexpr uint32_t kSteps = 48;
            constexpr uint32_t kRow = kSteps + 1;
            MeshData mesh;
            for (uint32_t row = 0; row <= kSteps; ++row)
            {
                const float v = float(row) / float(kSteps);
                const float latitude = (0.5f - v) * kPi;
                for (uint32_t column = 0; column <= kSteps; ++column)
                {
                    const float u = float(column) / float(kSteps);
                    const float longitude = (u - 0.5f) * kPi;
                    const Vec4 point(std::cos(latitude) * std::sin(longitude), std::sin(latitude),
                        std::cos(latitude) * std::cos(longitude), 1.0f);
                    mesh.positions.push_back(point);
                    mesh.normals.insert(mesh.normals.end(), { point.x, point.y, point.z });
                    mesh.uvs.insert(mesh.uvs.end(), { u, v });
                    mesh.colors.push_back(white(opacity));
                }
            }
            for (uint32_t row = 0; row < kSteps; ++row)
            {
                for (uint32_t column = 0; column < kSteps; ++column)
                {
                    const uint32_t upper = row * kRow + column;
                    const uint32_t lower = upper + kRow;
                    mesh.indices.insert(mesh.indices.end(), {
                        upper, lower, lower + 1,
                        upper, lower + 1, upper + 1,
                    });
                }
            }
            return mesh;
        }

        static MeshData stars()
        {
            constexpr uint32_t kStarCount = 1400;
            MeshData mesh;
            RandomSequence random;
            for (uint32_t i = 0; i < kStarCount; ++i)
            {
                // rovnomerne po kouli: nahodna vyska a uhel kolem svisle osy
                const float height = random.next01() * 2.0f - 1.0f;
                const float angle = random.next01() * kTwoPi;
                const float ringRadius = std::sqrt(1.0f - height * height);
                const Vec4 direction(std::cos(angle) * ringRadius, height, std::sin(angle) * ringRadius, 0.0f);
                const Mtx4 rotation = facing(direction);

                const float brightness = random.next01();
                const float size = 0.9f + 1.5f * brightness * brightness * brightness;   // velkych je malo
                const float opacity = 0.35f + 0.65f * brightness;
                addVertex(mesh, rotation * Vec4(-1.0f * size, -0.8f * size, -kRadius, 1.0f), opacity);
                addVertex(mesh, rotation * Vec4(1.0f * size, -0.8f * size, -kRadius, 1.0f), opacity);
                addVertex(mesh, rotation * Vec4(0.0f * size, 1.0f * size, -kRadius, 1.0f), opacity);
            }
            return mesh;
        }

        // Skutecne hvezdy v rovnikovych souradnicich: osa X k jarnimu bodu, Z k severnimu polu.
        static MeshData starsOf(const Core::JsonValue& catalogue, float scale)
        {
            MeshData mesh;
            for (const Core::JsonValue star : catalogue.items())
            {
                std::array<float, 4> numbers{};
                star.reals(numbers);
                const auto [rightAscension, declination, magnitude, colorIndex] = numbers;
                const float around = rightAscension * kPi / 180.0f;
                const float up = declination * kPi / 180.0f;
                const Vec4 direction(std::cos(up) * std::cos(around), std::cos(up) * std::sin(around), std::sin(up), 0.0f);
                const Mtx4 rotation = facing(direction);

                // jas je logaritmicky; slabe maji nejmensi velikost, ktera jeste neblika, a ubiraji na kryti
                const float size = scale * (1.1f + 2.4f * std::pow(10.0f, -0.17f * (magnitude + 1.46f)));
                const float opacity = std::clamp(std::pow(10.0f, -0.11f * (magnitude - 1.5f)), 0.3f, 1.0f);
                const size_t first = mesh.colors.size();
                addVertex(mesh, rotation * Vec4(-1.0f * size, -0.8f * size, -kRadius, 1.0f), opacity);
                addVertex(mesh, rotation * Vec4(1.0f * size, -0.8f * size, -kRadius, 1.0f), opacity);
                addVertex(mesh, rotation * Vec4(0.0f * size, 1.0f * size, -kRadius, 1.0f), opacity);
                const Light tone = starTone(colorIndex);
                const uint32_t rgb = uint32_t(colorByte(tone.r)) << 16 | uint32_t(colorByte(tone.g)) << 8 | colorByte(tone.b);
                for (size_t i = first; i < mesh.colors.size(); ++i)
                {
                    mesh.colors[i] = (mesh.colors[i] & 0xFF000000u) | rgb;
                }
            }
            return mesh;
        }

        // B-V: -0,3 modra, 0,6 jako slunce, 1,6 oranzova
        static Light starTone(float colorIndex)
        {
            constexpr Light kBlue{ 0.70f, 0.80f, 1.0f };
            constexpr Light kSunlike{ 1.0f, 0.96f, 0.90f };
            constexpr Light kOrange{ 1.0f, 0.74f, 0.50f };
            return colorIndex < 0.6f
                ? mix(kBlue, kSunlike, smooth(-0.3f, 0.6f, colorIndex))
                : mix(kSunlike, kOrange, smooth(0.6f, 1.7f, colorIndex));
        }

        // Kapky jedne kostky. Delka i kryti kapky = minimum + nahodna cast
        // hodnoty extra. Rozmery v metrech.
        struct RainDrops
        {
            uint32_t count;
            float boxSize;        // hrana kostky, ve ktere jsou kapky rozmistene
            float halfWidth;
            float minLength;
            float extraLength;
            float minOpacity;     // 0 = pruhledna, 1 = plna
            float extraOpacity;
        };

        // Hustsi a jemnejsi nez ve hre (vlastnik, 2026-12-29).
        static MeshData rain()
        {
            const RainDrops drops{
                .count = 1400,
                .boxSize = kRainBox,
                .halfWidth = 0.003f,
                .minLength = 0.3f,
                .extraLength = 0.45f,
                .minOpacity = 0.35f,
                .extraOpacity = 0.4f,
            };
            return createDropsMesh(drops);
        }

        // kostka vzdaleneho deste (drawRainFar)
        static MeshData rainFar()
        {
            const RainDrops drops{
                .count = 2200,
                .boxSize = kRainFarBox,
                .halfWidth = 0.014f,
                .minLength = 0.9f,
                .extraLength = 0.9f,
                .minOpacity = 0.35f,
                .extraOpacity = 0.35f,
            };
            return createDropsMesh(drops);
        }

        // Kapka je tenky trojuhelnik, ktery se nahoru zuzuje a rozplyva.
        static MeshData createDropsMesh(const RainDrops& drops)
        {
            constexpr float kSlant = 0.03f;   // o kolik je horni konec vychyleny ve smeru X
            MeshData mesh;
            RandomSequence random;
            for (uint32_t i = 0; i < drops.count; ++i)
            {
                const float x = random.next01() * drops.boxSize;
                const float y = random.next01() * drops.boxSize;
                const float z = random.next01() * drops.boxSize;
                const float angle = random.next01() * kPi;   // kam je kapka natocena plochou
                const float length = drops.minLength + drops.extraLength * random.next01();
                const float opacity = drops.minOpacity + drops.extraOpacity * random.next01();
                const float halfWidthX = std::cos(angle) * drops.halfWidth;
                const float halfWidthZ = std::sin(angle) * drops.halfWidth;
                addVertex(mesh, Vec4(x - halfWidthX, y, z - halfWidthZ, 1.0f), opacity);
                addVertex(mesh, Vec4(x + halfWidthX, y, z + halfWidthZ, 1.0f), opacity);
                addVertex(mesh, Vec4(x + kSlant, y + length, z, 1.0f), 0.0f);
            }
            return mesh;
        }

        MeshInstance m_haze;
        MeshInstance m_horizon;
        MeshInstance m_cover;
        MeshInstance m_halo;
        MeshInstance m_thinHorizon;   // tahle vrstva a dalsi tri jsou jen pro skutecne slunce
        MeshInstance m_glow;
        MeshInstance m_aureole;
        MeshInstance m_realDisc;
        MeshInstance m_disc;
        std::array<MeshInstance, kStarSizes> m_stars;   // cim vyssi index, tim mensi trojuhelniky
        bool m_realStars = false;
        MeshInstance m_rain;
        MeshInstance m_rainFar;
        std::array<MeshInstance, kCloudLevels> m_clouds;   // cim vyssi index, tim vic zatazeno
        std::array<MeshInstance, kGlobeLevels> m_globe;    // mesic jako koule, cim vyssi index, tim jasnejsi
        bool m_hasGlobe = false;
        std::array<MeshInstance, kMoonLevels> m_moon;      // cim vyssi index, tim jasnejsi mesic
    };

}
