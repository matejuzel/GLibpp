#pragma once

// Pocasi, denni doba a obloha prohlizece Svet (Funkce-39).
//
// Data jsou v souboru pocasi.txt vedle scena.txt (pro Risen ho vyrobi
// tools/risen/risenpocasi.py), bez nej ma svet pevne svetlo:
//   radky "pocasi <jmeno>" a za nim jeho hodnoty:
//   "dest <0..1>", "hrom <sila>"
//   "krivka <jmeno> <cas> <hodnota | r g b>  <cas> ..." - hodnota behem dne,
//            cas 0..1 (0 = pulnoc) ostre vzestupne, mezi body linearne a pres pulnoc
//            dokola. Jmena viz kCurves. Barvy a sily svetla smi presahnout 1:
//            na rozsah obrazu je prevede lightingAt.
//   "vitr <0..1>" se zatim nepouziva, jine slovo je chyba
//   "pocasizony <jmeno>" - totez pro pocasi, ktere je jen v zonach (klavesa P
//            ho nenabizi)
//   radky "zona koule <pocasi> <stred> <vnitrni> <vnejsi polomer> <dohled>" a
//   "zona kvadr <pocasi> <stred> <3 osy> <vnitrni> <vnejsi pulrozmery> <dohled>":
//            misto s vlastnim vzduchem (bazina, jeskyne). Uvnitr plati uplne,
//            k vnejsi mezi slabne; dohled 0 = podle pocasi. Metry.
// Vedle nej obloha_mraky.png a obloha_mesic.png (barva a pruhlednost).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "AssetLoader.h"
#include "DrawCommand.h"
#include "MeshData.h"
#include "MeshInstance.h"
#include "Mtx4.h"
#include "ResourceManager.h"
#include "Utf8Path.h"
#include "Vec4.h"

namespace Weather
{

    using Light = GLibpp::Render::LightColor;

    inline Light operator*(const Light& c, float k)
    {
        return { c.r * k, c.g * k, c.b * k };
    }

    inline Light operator+(const Light& a, const Light& b)
    {
        return { a.r + b.r, a.g + b.g, a.b + b.b };
    }

    inline Light mix(const Light& a, const Light& b, float t)
    {
        return a * (1.0f - t) + b * t;
    }

    inline float smooth(float from, float to, float x)
    {
        const float t = std::clamp((x - from) / (to - from), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    // Vzduch v jednom okamziku: hodnoty vsech krivek a pocasi. Samy float, takze
    // prechod mezi pocasimi i mezi stavy logiky je jedina smycka (mix).
    struct Air
    {
        Light sun{}, around{}, fog{}, sky{}, haze{}, clouds{};
        float sunPower = 0.0f, aroundPower = 0.0f;
        float fogStart = 0.0f, fogEnd = 1000.0f, fogPower = 0.0f;   // m; mlha od start k end linearne na power
        float cloudiness = 0.0f;
        float rain = 0.0f, thunder = 0.0f;
    };
    inline constexpr size_t kAirFloats = sizeof(Air) / sizeof(float);
    static_assert(std::is_standard_layout_v<Air> && kAirFloats == 6 * 3 + 8);   // cte se jako pole floatu

    inline float* floats(Air& a)
    {
        return &a.sun.r;
    }

    inline const float* floats(const Air& a)
    {
        return &a.sun.r;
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

    // offset ve floatech Air
    struct CurveInfo
    {
        const char* name;
        size_t offset;
        size_t size;
    };

    inline constexpr CurveInfo kCurves[] = {
        { "slunce", offsetof(Air, sun) / 4, 3 },          { "slunce_sila", offsetof(Air, sunPower) / 4, 1 },
        { "okoli", offsetof(Air, around) / 4, 3 },        { "okoli_sila", offsetof(Air, aroundPower) / 4, 1 },
        { "mlha", offsetof(Air, fog) / 4, 3 },            { "mlha_sila", offsetof(Air, fogPower) / 4, 1 },
        { "zacatek", offsetof(Air, fogStart) / 4, 1 },    { "dohled", offsetof(Air, fogEnd) / 4, 1 },
        { "obloha", offsetof(Air, sky) / 4, 3 },          { "opar", offsetof(Air, haze) / 4, 3 },
        { "mraky", offsetof(Air, cloudiness) / 4, 1 },    { "mraky_barva", offsetof(Air, clouds) / 4, 3 },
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
        };

        std::string name;
        bool selectable = true;
        float rain = 0.0f, thunder = 0.0f;
        std::vector<Curve> curves;

        // hodnoty v case dne t v <0, 1)
        Air at(float t) const
        {
            Air air;
            air.rain = rain;
            air.thunder = thunder;
            for (const Curve& c : curves)
            {
                size_t next = 0;
                while (next < c.keys.size() && c.keys[next].time <= t)
                {
                    ++next;
                }
                const Key& b = c.keys[next % c.keys.size()];
                const Key& a = c.keys[(next + c.keys.size() - 1) % c.keys.size()];
                float length = b.time - a.time, passed = t - a.time;
                if (length <= 0.0f)
                {
                    length += 1.0f;   // pres pulnoc
                }
                if (passed < 0.0f)
                {
                    passed += 1.0f;
                }
                // klice v case 0 i 1 a t presne 1: usek nulove delky
                const float part = length > 0.0f ? std::min(passed / length, 1.0f) : 0.0f;
                for (size_t i = 0; i < c.info->size; ++i)
                {
                    floats(air)[c.info->offset + i] = a.value[i] + (b.value[i] - a.value[i]) * part;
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
        Vec4 axes[3];               // kvadr: jednotkove smery hran
        float inner[3]{}, outer[3]{};   // pulrozmery; koule ma polomer v [0]
        float fogEnd = 0.0f;

        // jak moc plati v miste p: 0 mimo, 1 uvnitr
        float weight(const Vec4& p) const
        {
            const Vec4 d(p.x - center.x, p.y - center.y, p.z - center.z, 0.0f);
            float w = 1.0f;
            for (int i = 0; i < (box ? 3 : 1); ++i)
            {
                const float x = box ? std::fabs(d.x * axes[i].x + d.y * axes[i].y + d.z * axes[i].z) : d.length();
                if (x >= outer[i])
                {
                    return 0.0f;
                }
                if (x > inner[i])
                {
                    w = std::min(w, (outer[i] - x) / (outer[i] - inner[i]));
                }
            }
            return w;
        }
    };

    struct Climate
    {
        std::vector<Kind> kinds;    // ty, ktere nabizi klavesa P, jsou prvni
        std::vector<Zone> zones;

        size_t selectable() const
        {
            return size_t(std::count_if(kinds.begin(), kinds.end(), [](const Kind& k) { return k.selectable; }));
        }

        // vzduch v miste p v case dne t, kdyz venku panuje pocasi weather
        Air at(size_t weather, float t, const Vec4& p) const
        {
            Air air = kinds[weather].at(t);
            for (const Zone& z : zones)
            {
                const float w = z.weight(p);
                if (w <= 0.0f)
                {
                    continue;
                }
                Air inside = kinds[z.kind].at(t);
                if (z.fogEnd > 0.0f)
                {
                    inside.fogEnd = z.fogEnd;
                }
                if (!z.box)
                {
                    inside.rain = air.rain;
                    inside.thunder = air.thunder;
                }   // pod sirym nebem prsi dal
                air = mix(air, inside, w);
            }
            return air;
        }
    };

    // Pocasi ze souboru; soubor neexistuje = prazdne.
    inline Climate load(const std::string& path)
    {
        Climate climate;
        std::vector<Kind>& kinds = climate.kinds;
        std::ifstream file(GLibpp::Core::pathFromUtf8(path));
        std::string line;
        while (file && std::getline(file, line))
        {
            std::istringstream in(line);
            std::string keyword;
            in >> keyword;
            if (keyword.empty() || keyword[0] == '#')
            {
                continue;
            }
            const auto wrong = [&] { return std::runtime_error("Svet: " + path + " ma neplatny radek: " + line.substr(0, 80)); };
            if (keyword == "pocasi" || keyword == "pocasizony")
            {
                kinds.emplace_back();
                in >> kinds.back().name;
                kinds.back().selectable = keyword == "pocasi";
                if (kinds.size() > 1 && kinds.back().selectable && !kinds[kinds.size() - 2].selectable)
                {
                    throw wrong();
                }
                continue;
            }
            if (keyword == "zona")
            {
                Zone z;
                std::string shape, name;
                in >> shape >> name >> z.center.x >> z.center.y >> z.center.z;
                z.box = shape == "kvadr";
                const int sizes = z.box ? 3 : 1;
                if (z.box)
                {
                    for (Vec4& a : z.axes)
                    {
                        in >> a.x >> a.y >> a.z;
                    }
                }
                for (int i = 0; i < sizes; ++i)
                {
                    in >> z.inner[i];
                }
                for (int i = 0; i < sizes; ++i)
                {
                    in >> z.outer[i];
                }
                in >> z.fogEnd;
                const auto kind = std::find_if(kinds.begin(), kinds.end(), [&](const Kind& k) { return k.name == name; });
                if (in.fail() || kind == kinds.end() || (!z.box && shape != "koule"))
                {
                    throw wrong();
                }
                z.kind = size_t(kind - kinds.begin());
                climate.zones.push_back(z);
                continue;
            }
            if (kinds.empty())
            {
                throw wrong();
            }
            if (keyword == "dest")
            {
                in >> kinds.back().rain;
            }
            else if (keyword == "hrom")
            {
                in >> kinds.back().thunder;
            }
            else if (keyword == "krivka")
            {
                std::string name;
                in >> name;
                const auto info = std::find_if(std::begin(kCurves), std::end(kCurves), [&](const CurveInfo& c) { return name == c.name; });
                if (info == std::end(kCurves))
                {
                    throw wrong();
                }
                Kind::Curve curve{ info, {} };
                for (Kind::Key key{}; in >> key.time;)
                {
                    for (size_t i = 0; i < info->size; ++i)
                    {
                        in >> key.value[i];
                    }
                    const float previous = curve.keys.empty() ? -1.0f : curve.keys.back().time;
                    if (!in || !(key.time >= 0.0f && key.time <= 1.0f && key.time > previous))
                    {
                        throw wrong();
                    }
                    curve.keys.push_back(key);
                }
                if (curve.keys.empty())
                {
                    throw wrong();
                }
                kinds.back().curves.push_back(std::move(curve));
                continue;
            }
            else if (keyword == "vitr")
            {
                continue;
            }
            else
            {
                throw wrong();
            }
            if (in.fail())
            {
                throw wrong();
            }
        }
        if (!kinds.empty() && climate.selectable() == 0)
        {
            throw std::runtime_error("Svet: " + path + " nema zadny radek pocasi");
        }
        return climate;
    }

    // ---- slunce, mesic a svetlo ----

    inline constexpr float kSunrise = 0.26f, kSunset = 0.89f;   // podle krivek hry (06:15 a 21:20)

    // Kam na obloze: 0 = vychod (+X), 0,5 = nejvys na jihu (+Z), 1 = zapad.
    inline Vec4 arc(float way, float height)
    {
        const float a = way * 3.14159265f;
        const Vec4 d(std::cos(a), std::sin(a) * height, 0.45f * std::sin(a), 0.0f);
        return d * (1.0f / d.length());
    }

    inline Vec4 sunDirection(float t)
    {
        return arc((t - kSunrise) / (kSunset - kSunrise), 1.1f);
    }

    inline Vec4 moonDirection(float t)
    {
        return arc((t - kSunset + (t < 0.5f ? 1.0f : 0.0f)) / (1.0f - kSunset + kSunrise), 0.8f);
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
        constexpr double kSlot = 2.5;
        const double slot = std::floor(seconds / kSlot);
        uint32_t h = static_cast<uint32_t>(static_cast<int64_t>(slot)) * 2654435761u;
        h ^= h >> 15;
        h *= 2246822519u;
        h ^= h >> 13;
        if (float(h & 0xFFFFu) / 65535.0f >= thunder * 45.0f)
        {
            return {};
        }
        const float since = static_cast<float>(seconds - slot * kSlot) - float(h >> 16) / 65535.0f * 1.5f;
        if (since < 0.0f)
        {
            return {};
        }
        const float again = since - 0.16f;   // druhy, slabsi zablesk
        Flash flash;
        flash.power = std::min(1.0f, std::exp(-since * 11.0f) + (again > 0.0f ? 0.7f * std::exp(-again * 6.0f) : 0.0f));

        // odkudkoli z okoli, 25 az 50 stupnu nad obzorem: dlouhe stiny
        h = (h ^ (h >> 16)) * 3266489917u;
        const float around = float(h & 0xFFFFu) / 65535.0f * 6.2831853f;
        const float up = 0.44f + 0.43f * float(h >> 16) / 65535.0f;
        flash.toward = Vec4(std::cos(around) * std::cos(up), std::sin(up), std::sin(around) * std::cos(up), 0.0f);
        return flash;
    }

    struct Lighting
    {
        Vec4 toward{ 0.0f, 1.0f, 0.0f, 0.0f };
        Light diffuse{}, ambient{};
        Light sky{}, haze{}, fog{}, clouds{};   // barvy oblohy 0..1
        float fogDensity = 0.0f;
        float night = 0.0f;                     // 0 den, 1 hluboka noc
    };

    // Barvy na rozsah obrazu: hra sviti silou az kolem 5 a obraz pak stlaci;
    // tady totez delaji slozky souctu slunce a okoli krivkou 1 - e^(-x).
    // Smerove svetlo (a mapa stinu) je jen jedno: dokud blesk sviti vic nez
    // slunce nebo mesic, patri jemu a oni zatim sviti ze vsech stran.
    inline Lighting lightingAt(const Air& air, float t, const Flash& flash)
    {
        Lighting out;
        const bool day = t >= kSunrise && t < kSunset;
        out.toward = day ? sunDirection(t) : moonDirection(t);
        out.night = t < 0.5f ? 1.0f - smooth(0.20f, 0.27f, t) : smooth(0.89f, 0.94f, t);

        // tesne nad obzorem slabne, at se slunce s mesicem vystrida bez skoku
        const Light sun = air.sun * (air.sunPower * smooth(0.0f, 0.10f, out.toward.y));
        const Light bolt = Light{ 2.6f, 2.9f, 3.6f } * flash.power;
        const bool fromBolt = bolt.g > std::max({ sun.r, sun.g, sun.b });
        // slabsi z obou svetel do okoli, polovicni: plochy k nemu jsou v prumeru sikmo
        const Light around = air.around * air.aroundPower + Light{ 0.35f, 0.4f, 0.5f } * flash.power + (fromBolt ? sun : bolt) * 0.5f;
        const Light direct = fromBolt ? bolt : sun;
        if (fromBolt)
        {
            out.toward = flash.toward;
        }
        const auto split = [](float s, float a, float& diffuse, float& ambient)
        {
            const float all = s + a, shown = 1.0f - std::exp(-1.5f * all);
            ambient = all > 0.0f ? shown * a / all : 0.0f;
            diffuse = shown - ambient;
        };
        split(direct.r, around.r, out.diffuse.r, out.ambient.r);
        split(direct.g, around.g, out.diffuse.g, out.ambient.g);
        split(direct.b, around.b, out.diffuse.b, out.ambient.b);

        const Light glow = Light{ 0.35f, 0.4f, 0.5f } * flash.power;
        // hra obraz nakonec zesvetli (HDR a zare); stredni tony se tu zvednou
        const auto lifted = [](const Light& c)
        {
            const auto up = [](float x) { return 1.0f - std::pow(1.0f - std::clamp(x, 0.0f, 1.0f), 1.6f); };
            return Light{ up(c.r), up(c.g), up(c.b) };
        };
        out.sky = lifted(air.sky + glow);
        out.haze = lifted(air.haze + glow);
        out.fog = lifted(air.fog + glow);
        out.clouds = lifted(air.clouds + air.sun * (std::min(air.sunPower, 5.0f) * 0.07f) + glow);

        // linearni mlha hry -> hustota; o neco ridsi, at blizke veci nezesednou
        out.fogDensity = 0.75f * air.fogPower / std::max(air.fogEnd - air.fogStart, 20.0f);
        return out;
    }

    inline GLibpp::Core::Color color(const Light& c, float alpha = 1.0f)
    {
        const auto byte = [](float x) { return static_cast<uint8_t>(std::clamp(x, 0.0f, 1.0f) * 255.0f + 0.5f); };
        return GLibpp::Core::Color(byte(c.r), byte(c.g), byte(c.b), byte(alpha));
    }

    // ---- obloha a dest ----
    //
    // Obloha jsou pruhledne vrstvy kolem kamery kreslene pred svetem: hloubku
    // nezapisuji, takze je svet prekryje. Barvu vrstvy dava odstin instance,
    // tvar prechodu alfa vrcholu.
    class Sky
    {
    public:

        // kolik prikazu nejvys prida draw (16) + drawRain (svetlo, blizky a vzdaleny dest)
        static constexpr size_t kCommands = 16 + 1 + 3 * 4 * 3 + 5 * 4 * 5;

        void setup(GLibpp::Assets::AssetLoader& assets, GLibpp::Assets::ResourceManager& resources)
        {
            using namespace GLibpp::Assets;
            const auto shader = FragmentShaderId::TexturedLitColored;
            const MaterialHandle plain = resources.materialRegister({ .shader = shader, .blend = true });
            const MaterialHandle cloud = resources.materialRegister({ .shader = shader, .texture = assets.texture("obloha_mraky.png"),
                .blend = true, .motion = { .scrollU = 0.0022f, .scrollV = 0.0009f } });
            const MaterialHandle face = resources.materialRegister({ .shader = shader, .texture = assets.texture("obloha_mesic.png"), .blend = true });
            const auto registerMeshInstance = [&](GLibpp::Geometry::MeshData&& mesh, MaterialHandle material)
            {
                return MeshInstance{ .mesh = resources.meshRegister(std::move(mesh)), .material = material };
            };

            m_haze = registerMeshInstance(
                dome([](float y) { return y <= 0.0f ? 1.0f : std::pow(1.0f - y, 3.5f); }), plain);
            m_horizon = registerMeshInstance(dome([](float y) { return 1.0f - smooth(0.0f, 0.13f, y); }), plain);
            m_cover = registerMeshInstance(dome([](float) { return 1.0f; }), plain);
            // pruhlednost texturovane vrstvy dava jen alfa vrcholu, proto
            // hotove site pro kazdy stupen oblacnosti
            for (size_t i = 0; i < kCloudLevels; ++i)
            {
                const float level = float(i + 1) / float(kCloudLevels);
                m_clouds[i] = registerMeshInstance(
                    dome([level](float y) { return level * smooth(0.02f, 0.22f, y); }), cloud);
            }
            m_halo = registerMeshInstance(
                disc(620.0f, [](float r) { return 0.75f * std::pow(1.0f - r, 2.2f); }), plain);
            m_disc = registerMeshInstance(disc(34.0f, [](float r) { return 1.0f - smooth(0.55f, 1.0f, r); }), plain);
            for (size_t i = 0; i < kMoonLevels; ++i)
            {
                m_moon[i] = registerMeshInstance(quad(38.0f, float(i + 1) / float(kMoonLevels)), face);
            }
            m_stars = registerMeshInstance(stars(), plain);
            m_rain = registerMeshInstance(rain(), plain);
            m_rainFar = registerMeshInstance(rainFar(), plain);
        }

        void draw(GLibpp::Render::DrawList& out, const Vec4& eye, float t, const Air& air, const Lighting& light, const Flash& flash) const
        {
            const Mtx4 here = Mtx4::Translation(eye.x, eye.y, eye.z);
            const Light one{ 1.0f, 1.0f, 1.0f };
            const auto layer = [&](GLibpp::Assets::MeshInstance m, const Mtx4& world, const Light& c, float alpha)
            {
                if (alpha < 0.004f)
                {
                    return;
                }
                m.color = color(c, alpha);
                out.drawMesh(world, m);
            };
            const float clear = 1.0f - smooth(0.45f, 0.95f, air.cloudiness);   // kolik oblohy je videt

            out.setLight(Vec4(0.0f, 1.0f, 0.0f, 0.0f), Light{}, one);   // vrstvy maji primo sve barvy
            layer(m_stars, here * Mtx4::RotationX(t * 6.2831853f), Light{ 0.85f, 0.9f, 1.0f }, light.night * clear);
            layer(m_haze, here, light.haze, 1.0f);

            const Vec4 sun = sunDirection(t);
            if (t > kSunrise - 0.03f && t < kSunset + 0.03f)
            {
                const float up = smooth(-0.10f, 0.02f, sun.y);
                // zapad ma v krivkach slabou barvu; kotouc sviti plne, jen v jejim tonu
                const Light tone = air.sun * (1.0f / std::max({ air.sun.r, air.sun.g, air.sun.b, 0.05f }));
                const Light warm = mix(tone, one, 0.15f);
                layer(m_halo, here * facing(sun), warm, up * (0.3f + 0.7f * clear));
                layer(m_disc, here * facing(sun), mix(tone, one, 0.6f), up * clear);
            }
            if (light.night > 0.0f)
            {
                const Vec4 moon = moonDirection(t);
                if (moon.y > 0.0f)
                {
                    layer(m_halo, here * facing(moon), Light{ 0.5f, 0.6f, 0.75f }, 0.35f * light.night * clear);
                    const int level = int(std::lround(light.night * clear * smooth(0.0f, 0.05f, moon.y) * float(kMoonLevels))) - 1;
                    if (level >= 0)
                    {
                        out.drawMesh(here * facing(moon), m_moon[size_t(level)]);
                    }
                }
            }

            layer(m_cover, here, light.clouds, 0.85f * smooth(0.5f, 1.0f, air.cloudiness));
            const int level = int(std::lround(smooth(0.05f, 0.75f, air.cloudiness) * float(kCloudLevels))) - 1;
            if (level >= 0)
            {
                out.setLight(Vec4(0.0f, 1.0f, 0.0f, 0.0f), Light{}, light.clouds);   // texturu obarvi svetlo
                out.drawMesh(here, m_clouds[size_t(level)]);
                out.setLight(Vec4(0.0f, 1.0f, 0.0f, 0.0f), Light{}, one);
            }
            layer(m_halo, here * facing(flash.toward), Light{ 0.85f, 0.9f, 1.0f }, 0.9f * flash.power);   // zare v mracich, odkud blesk sviti
            layer(m_horizon, here, light.fog, 1.0f);   // dalka sveta mizi v teze barve
        }

        // Dest: kostky s kapkami, ktere stoji ve svete a dokola padaji; kresli
        // se kolem kamery az po svete.
        void drawRain(GLibpp::Render::DrawList& out, const Vec4& eye, double seconds, const Air& air, const Lighting& light) const
        {
            if (air.rain < 0.01f)
            {
                return;
            }
            out.setLight(Vec4(0.0f, 1.0f, 0.0f, 0.0f), Light{}, Light{ 1.0f, 1.0f, 1.0f });
            GLibpp::Assets::MeshInstance drops = m_rain;
            drops.color = color(light.fog * 1.2f + Light{ 0.12f, 0.13f, 0.15f }, std::min(1.0f, std::sqrt(air.rain) * 0.6f));
            const float fallen = float(std::fmod(seconds * 15.0, double(kRainBox)));
            const auto cell = [](float x) { return std::floor(x / kRainBox) * kRainBox; };
            for (int z = -1; z <= 1; ++z)
            {
                for (int y = -1; y <= 2; ++y)
                {
                    for (int x = -1; x <= 1; ++x)
                    {
                        out.drawMesh(Mtx4::Translation(cell(eye.x) + float(x) * kRainBox, cell(eye.y) + float(y) * kRainBox - fallen,
                         cell(eye.z) + float(z) * kRainBox), drops);
                    }
                }
            }
            drawRainFar(out, eye, seconds, drops.color);
        }

    private:

        using MeshData = GLibpp::Geometry::MeshData;
        using MeshInstance = GLibpp::Assets::MeshInstance;

        static constexpr float kRadius = 1000.0f;
        static constexpr float kRainBox = 9.0f;
        static constexpr float kRainFarBox = 18.0f;
        static constexpr size_t kCloudLevels = 24, kMoonLevels = 24;

        // Zavoje deste v dalce: vetsi kostky s ridsimi, ale sirsimi kapkami,
        // tenke by se tam ztratily pod velikosti pixelu. Kostka u kamery a na
        // okraji mizi do ztracena (podle vodorovne vzdalenosti stredu), takze
        // siroke kapky nerusi zblizka a kostky pri letu nenaskakuji.
        void drawRainFar(GLibpp::Render::DrawList& out, const Vec4& eye, double seconds, const GLibpp::Core::Color& tone) const
        {
            const auto cell = [](float x) { return std::floor(x / kRainFarBox) * kRainFarBox; };
            const float baseX = cell(eye.x);
            const float baseY = cell(eye.y) - float(std::fmod(seconds * 13.0, double(kRainFarBox)));
            const float baseZ = cell(eye.z);
            MeshInstance drops = m_rainFar;
            for (int z = -2; z <= 2; ++z)
            {
                for (int x = -2; x <= 2; ++x)
                {
                    const float left = baseX + float(x) * kRainFarBox;
                    const float front = baseZ + float(z) * kRainFarBox;
                    const float away = std::hypot(left + 0.5f * kRainFarBox - eye.x, front + 0.5f * kRainFarBox - eye.z);
                    // nova kostka prijde az ve 2,5 delky hrany
                    const float shown = smooth(9.0f, 22.0f, away) * (1.0f - smooth(30.0f, 2.5f * kRainFarBox, away));
                    drops.color = tone;
                    drops.color.a = static_cast<uint8_t>(float(tone.a) * shown + 0.5f);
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

        static uint32_t white(float alpha)
        {
            return (uint32_t(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f) << 24) | 0xFFFFFFu;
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

        // natoceni, ktere ploche tvary lezici pred kamerou (-Z) presune do smeru d
        static Mtx4 facing(const Vec4& d)
        {
            const float flat = std::sqrt(d.x * d.x + d.z * d.z);
            const Vec4 x = flat > 1e-4f ? Vec4(-d.z / flat, 0.0f, d.x / flat, 0.0f) : Vec4(1.0f, 0.0f, 0.0f, 0.0f);
            const Vec4 y(x.y * d.z - x.z * d.y, x.z * d.x - x.x * d.z, x.x * d.y - x.y * d.x, 0.0f);
            Mtx4 m = Mtx4::Identity();
            m.at(0, 0) = x.x;
            m.at(1, 0) = x.y;
            m.at(2, 0) = x.z;
            m.at(0, 1) = y.x;
            m.at(1, 1) = y.y;
            m.at(2, 1) = y.z;
            m.at(0, 2) = -d.x;
            m.at(1, 2) = -d.y;
            m.at(2, 2) = -d.z;
            return m;
        }

        // Koule kolem kamery; alpha(y) podle sinu vysky nad obzorem. UV je pohled
        // na vodorovnou vrstvu mraku nad hlavou.
        template <typename Alpha>
        static MeshData dome(const Alpha& alpha)
        {
            constexpr float kDegrees[] = { -90, -20, 0, 1, 2, 3.5f, 5, 7, 9, 12, 16, 21, 27, 34, 42, 52, 64, 77, 90 };
            constexpr uint32_t kAround = 48, kRings = uint32_t(std::size(kDegrees));
            MeshData m;
            for (const float degrees : kDegrees)
            {
                const float e = degrees * 0.01745329f, y = std::sin(e), flat = std::cos(e);
                for (uint32_t i = 0; i <= kAround; ++i)
                {
                    const float a = float(i) / float(kAround) * 6.2831853f;
                    const float x = std::cos(a) * flat, z = std::sin(a) * flat;
                    m.positions.push_back(Vec4(x * kRadius, y * kRadius, z * kRadius, 1.0f));
                    const float k = 0.42f / (std::max(y, 0.0f) + 0.16f);
                    m.uvs.insert(m.uvs.end(), { x * k, z * k });
                    m.colors.push_back(white(alpha(y)));
                }
            }
            for (uint32_t r = 0; r + 1 < kRings; ++r)
            {
                for (uint32_t i = 0; i < kAround; ++i)
                {
                    const uint32_t a = r * (kAround + 1) + i, b = a + kAround + 1;
                    m.indices.insert(m.indices.end(), { a, a + 1, b, b, a + 1, b + 1 });
                }
            }
            return m;
        }

        // Kruh o polomeru radius ve vzdalenosti kRadius; alpha(r), r 0 stred, 1 kraj.
        template <typename Alpha>
        static MeshData disc(float radius, const Alpha& alpha)
        {
            constexpr uint32_t kAround = 40, kRings = 12;
            MeshData m;
            for (uint32_t r = 0; r <= kRings; ++r)
            {
                for (uint32_t i = 0; i <= kAround; ++i)
                {
                    const float part = float(r) / float(kRings), a = float(i) / float(kAround) * 6.2831853f;
                    m.positions.push_back(Vec4(std::cos(a) * part * radius, std::sin(a) * part * radius, -kRadius, 1.0f));
                    m.colors.push_back(white(alpha(part)));
                }
            }
            for (uint32_t r = 0; r < kRings; ++r)
            {
                for (uint32_t i = 0; i < kAround; ++i)
                {
                    const uint32_t a = r * (kAround + 1) + i, b = a + kAround + 1;
                    m.indices.insert(m.indices.end(), { a, b, b + 1, a, b + 1, a + 1 });
                }
            }
            return m;
        }

        static MeshData quad(float half, float alpha)
        {
            MeshData m;
            m.positions = { Vec4(-half, -half, -kRadius, 1.0f), Vec4(half, -half, -kRadius, 1.0f), Vec4(half, half, -kRadius, 1.0f), Vec4(-half, half, -kRadius, 1.0f) };
            m.uvs = { 0, 1, 1, 1, 1, 0, 0, 0 };
            m.colors.assign(4, white(alpha));
            m.indices = { 0, 1, 2, 0, 2, 3 };
            return m;
        }

        static MeshData stars()
        {
            MeshData m;
            RandomSequence random;
            for (uint32_t i = 0; i < 1400; ++i)
            {
                const float y = random.next01() * 2.0f - 1.0f;
                const float a = random.next01() * 6.2831853f;
                const float flat = std::sqrt(1.0f - y * y);
                const float bright = random.next01(), size = 0.9f + 1.5f * bright * bright * bright;
                const Mtx4 turn = facing(Vec4(std::cos(a) * flat, y, std::sin(a) * flat, 0.0f));
                for (const auto& [cx, cy] : { std::pair{ -1.0f, -0.8f }, std::pair{ 1.0f, -0.8f }, std::pair{ 0.0f, 1.0f } })
                {
                    m.indices.push_back(uint32_t(m.positions.size()));
                    m.positions.push_back(turn * Vec4(cx * size, cy * size, -kRadius, 1.0f));
                    m.colors.push_back(white(0.35f + 0.65f * bright));
                }
            }
            return m;
        }

        // Kapky jedne kostky: tenke trojuhelniky, ktere se nahoru zuzuji a
        // rozplyvaji. Hustsi a jemnejsi nez ve hre (vlastnik, 2026-12-29).
        static MeshData rain()
        {
            return drops({ .count = 1400, .box = kRainBox, .halfWidth = 0.003f, .length = 0.3f, .longer = 0.45f, .bright = 0.35f, .brighter = 0.4f });
        }

        // kostka vzdaleneho deste (drawRainFar)
        static MeshData rainFar()
        {
            return drops({ .count = 2200, .box = kRainFarBox, .halfWidth = 0.014f, .length = 0.9f, .longer = 0.9f, .bright = 0.35f, .brighter = 0.35f });
        }

        // rozmery v metrech; delka a jas kapky = zaklad + nahodna cast druheho cisla
        struct Drops
        {
            uint32_t count;
            float box, halfWidth, length, longer, bright, brighter;
        };

        static MeshData drops(const Drops& d)
        {
            MeshData m;
            RandomSequence random;
            for (uint32_t i = 0; i < d.count; ++i)
            {
                const float x = random.next01() * d.box;
                const float y = random.next01() * d.box;
                const float z = random.next01() * d.box;
                const float a = random.next01() * 3.14159265f;
                const float length = d.length + d.longer * random.next01();
                const float dx = std::cos(a) * d.halfWidth, dz = std::sin(a) * d.halfWidth;
                const float bright = d.bright + d.brighter * random.next01();
                for (const Vec4& p : { Vec4(x - dx, y, z - dz, 1.0f), Vec4(x + dx, y, z + dz, 1.0f), Vec4(x + 0.03f, y + length, z, 1.0f) })
                {
                    m.indices.push_back(uint32_t(m.positions.size()));
                    m.positions.push_back(p);
                    m.colors.push_back(white(p.y > y ? 0.0f : bright));
                }
            }
            return m;
        }

        MeshInstance m_haze, m_horizon, m_cover, m_halo, m_disc, m_stars, m_rain, m_rainFar;
        std::array<MeshInstance, kCloudLevels> m_clouds;
        std::array<MeshInstance, kMoonLevels> m_moon;
    };

}
