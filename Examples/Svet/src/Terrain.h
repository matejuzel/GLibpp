#pragma once

// Rozlehly teren z kusu: nekolik urovni site podle vzdalenosti od kusu a textury,
// ktere se donacitaji za letu (backlog Funkce-94, driv priklad Tatry, Funkce-13).
// Popisuje ho cast sceny "terrain":
//
//   "terrain": {
//     "blocks": [ "kus_0_0", ... ],          jmena souboru kusu bez pripony
//     "levels": [                             site od nejpresnejsi; kazda slozka ma
//       { "folder": "presne", "to": 2000 },   soubor <kus>.glmesh (nebo .obj) pro kazdy kus
//       { "folder": "blizko", "to": 6000, "castsShadow": true },
//       { "folder": "daleko" } ],             posledni je bez "to"
//     "textures": {
//       "folder": "blizko", "base": "_r4.jpg",        <kus>_r4.jpg je vzdy v pameti
//       "streamed": [                                 od nejhorsi k nejlepsi; kus smi nektere nemit
//         { "suffix": ".jpg", "load": 3000, "release": 3600, "most": 64 }, ... ] },
//     "specular": 0.02, "shininess": 6,
//     "displacement": { "map": "presne/skala.png", "depth": 1.2, "tile": 40 },
//     "heights": "blizko/vysky.txt", "clearance": 15,
//     "earthCurvature": true, "earthRadius": 6371, "refraction": 0.13
//   }
//
// Cesty jsou vuci slozce sceny, smi z ni vest ven ("../jina"). "to" = vzdalenost
// kamery od nejblizsiho mista kusu v metrech, pod kterou se uroven kresli; zpet na
// hrubsi az kLeaveFactor krat dal, aby kus na hranici neprepinal sem a tam. Vzdalenosti
// plati pro zorny uhel kUsualFov; uzsi pohled vidi kusy v zaberu blize (Sight).
// "load" a "release" = kdy se textura zacne nacitat a kdy se pusti, "most" = u kolika
// kusu naraz. "displacement" posouva povrch nejpresnejsi urovne (Material::displacement,
// jen Direct3D 12). "heights" je hruba mrizka nejvyssich mist, nad kterou se kamera
// drzi aspon "clearance" metru; bez ni teren kameru nezastavi.
//
// "earthRadius" je v kilometrech, bez nej stredni polomer skutecne Zeme. Mensi = svet
// se driv ztraci za obzorem.
//
// "surveyed" je namereny povrch nejpresnejsi site (Funkce-106, jen Direct3D 12): slozka s
// mapou <kus>.png pro kazdy kus, ktery ji ma (tools/tatry/zmereny.py), do kolika metru od
// kamery se kresli a jak jemne (Render::Displacement):
//   "surveyed": { "folder": "zmereny", "range": 1500, "detail": 0.5 }
// Rozsah vysek ma kazdy kus svuj, v <slozka>/zmereny.txt; "depth" je nahradi jednim
// spolecnym. Mapy se nahravaji za letu, nez dorazi, ma kus povrch site. Kus s mapou se
// kresli podle ni, ostatni s "displacement"; prepina se to za behu.
//
// Cast "surroundings" ma stejna pole a popisuje sirsi okoli z vetsich a hrubsich kusu
// (Funkce-108, tools/tatry/okruh.py); smi to byt i seznam nejvys dvou takovych prstencu,
// od blizsiho (Funkce-112, tools/tatry/vyhled_cr.py). Stin nevrha a zakriveni zeme bere z "terrain".
//
// Povinne jsou "blocks", "levels" a "textures". Do terenu se neda narazit ani po
// nem chodit, drzi jen kameru nad sebou.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "AssetLoader.h"
#include "Color.h"
#include "DrawCommand.h"
#include "FragmentShaderId.h"
#include "FreeLook.h"
#include "GameLogic.h"
#include "Json.h"
#include "Log.h"
#include "Material.h"
#include "MeshInstance.h"
#include "MeshSplit.h"
#include "ModelImporter.h"
#include "Mtx4.h"
#include "ResourceManager.h"
#include "SceneReader.h"
#include "TaskSystem.h"
#include "TerrainDetails.h"
#include "TextureStreaming.h"
#include "Utf8Path.h"
#include "Vec4.h"
#include "VertexEarthCurvature.h"

namespace Terrain
{

    namespace Assets = GLibpp::Assets;
    namespace Core = GLibpp::Core;
    namespace Geometry = GLibpp::Geometry;
    namespace Host = GLibpp::Host;
    namespace Render = GLibpp::Render;

    inline constexpr const char* kTerrainSection = "terrain";
    inline constexpr const char* kSurroundingsSection = "surroundings";

    inline constexpr size_t kMaxLevels = 4;
    inline constexpr size_t kMaxRings = 2;          // kolik prstencu okoli smi scena mit
    inline constexpr size_t kMaxBlocks = 1024;      // pro tolik kusu nese stav volbu urovne
    inline constexpr float kLongestLevel = 60000.0f;   // m
    inline constexpr float kLongestRelief = 3000.0f;    // m, meze "surveyed"
    inline constexpr float kFinestRelief = 0.1f;
    inline constexpr float kCoarsestRelief = 10.0f;
    inline constexpr float kSmallestEarth = 50.0f;      // km, polomer
    inline constexpr float kLargestEarth = 1000000.0f;

    // Jak se zblizka kresli povrch nejpresnejsi site.
    enum class Relief : uint8_t
    {
        Combined,   // namereny tvar, kde je ("surveyed"), a na nem vypocitana hrubost
        Measured,   // jen namereny, kde je; jinde vypocitana
        Rock,       // vsude vypocitany vzorek skaly ("displacement")
        None,       // jen sit
    };

    // Co se na terenu meni za behu; patri do stavu sveta, proto zadna halda.
    struct View
    {
        // Uroven site po kusech. Interpolace bere novejsi stav.
        std::array<uint8_t, kMaxBlocks> level{};
        std::array<float, kMaxLevels> reach{};   // m, "to" urovni; u posledni nic neznamena
        bool curved = true;                      // zakriveni Zeme
        float earthRadius = kEarthRadiusMeters / 1000.0f;   // km
        float refraction = kStandardRefraction;
        Relief relief = Relief::Combined;
        float surveyedRange = 1500.0f;           // m od kamery
        float surveyedDetail = 0.5f;             // m, nejkratsi delena hrana
        bool showsTextureQuality = false;        // cim lepsi textura se kresli, tim cervenejsi

        // Okoli lezi na teze Zemi jako hlavni teren.
        void setEarthAs(const View& other)
        {
            curved = other.curved;
            earthRadius = other.earthRadius;
            refraction = other.refraction;
        }
    };

    // Odkud, kam a jak priblizene se kamera diva. V priblizeni je kus v zaberu v obraze
    // tak velky, jako by byl bliz, a podle toho dostane sit i textury; kusy mimo zaber
    // naopak ustoupi, aby jemnych textur nebylo v pameti vic nez bez priblizeni.
    struct Sight
    {
        Vec4 position;
        Vec4 forward;           // jednotkovy
        float zoom = 1.0f;      // kolikrat blize vidi: 1 = obvykly uhel a sirsi, mensi = priblizeni
        float cosHalfAngle = 1.0f;   // kuzel kolem celeho obrazu
        float sinHalfAngle = 0.0f;

        static constexpr float kUsualFov = 60.0f;       // stupne
        static constexpr float kWidestAspect = 2.4f;    // sirka ku vysce, radsi vic nez okno

        // fov = svisly zorny uhel ve stupnich
        static Sight through(const Vec4& position, const Vec4& forward, float fov)
        {
            const float halfHeight = std::tan(GLibpp::Math::deg2rad(fov) * 0.5f);
            const float usualHeight = std::tan(GLibpp::Math::deg2rad(kUsualFov) * 0.5f);
            const float halfAngle = std::atan(halfHeight * std::sqrt(1.0f + kWidestAspect * kWidestAspect));
            return Sight{
                .position = position,
                .forward = forward,
                .zoom = std::min(1.0f, halfHeight / usualHeight),
                .cosHalfAngle = std::cos(halfAngle),
                .sinHalfAngle = std::sin(halfAngle),
            };
        }

        // Jak daleko se kvadr zda v obraze; bez priblizeni je to skutecna vzdalenost.
        float distanceTo(const Vec4& low, const Vec4& high) const
        {
            constexpr float kStepBack = 500.0f;   // m, aby ustoupil i kvadr primo pod kamerou
            const float dx = std::max({ low.x - position.x, 0.0f, position.x - high.x });
            const float dy = std::max({ low.y - position.y, 0.0f, position.y - high.y });
            const float dz = std::max({ low.z - position.z, 0.0f, position.z - high.z });
            const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (zoom >= 1.0f)
            {
                return distance;
            }
            const Vec4 center = (low + high) * 0.5f;
            const float radius = (high - low).length() * 0.5f;
            return meets(center, radius) ? distance * zoom : (distance + kStepBack) / zoom - kStepBack;
        }

        // zda kuzel zasahne kouli; kdyz je kamera uvnitr, vzdy
        bool meets(const Vec4& center, float radius) const
        {
            const Vec4 toCenter = center - position;
            const float distance = toCenter.length();
            if (distance <= radius)
            {
                return true;
            }
            // uhel ke stredu < halfAngle + asin(radius / distance), bez goniometrie: vola se pro tisice kusu
            const float sine = radius / distance;
            const float cosine = std::sqrt(1.0f - sine * sine);
            return Vec4::dot(toCenter, forward) > distance * (cosHalfAngle * cosine - sinHalfAngle * sine);
        }
    };

    // Hruba mrizka nejvyssich mist terenu, radek 0 = sever. Soubor: radek
    // "grid sloupcu radku krok x z" a za nim vysky po radcich.
    class HeightGrid
    {
    public:

        // vadny nebo chybejici soubor = std::runtime_error
        static HeightGrid read(const std::string& path)
        {
            std::ifstream file(Core::pathFromUtf8(path));
            if (!file)
            {
                throw std::runtime_error("Svet: nelze otevrit " + path);
            }
            HeightGrid grid;
            std::string line;
            while (std::getline(file, line))
            {
                if (line.rfind("grid", 0) == 0)
                {
                    std::istringstream in(line.substr(4));
                    in >> grid.m_columns >> grid.m_rows >> grid.m_step >> grid.m_left >> grid.m_top;
                    break;
                }
            }
            const bool validHeader = grid.m_columns > 0 && grid.m_rows > 0 && grid.m_step > 0.0f;
            float height = 0.0f;
            while (validHeader && file >> height)
            {
                grid.m_heights.push_back(height);
            }
            if (!validHeader || grid.m_heights.size() != static_cast<size_t>(grid.m_columns) * grid.m_rows)
            {
                throw std::runtime_error("Svet: " + path + " ma neplatnou hlavicku nebo jiny pocet vysek, nez rika");
            }
            return grid;
        }

        bool empty() const
        {
            return m_heights.empty();
        }

        // nejvyssi teren v okoli bodu (x, z); nullopt = mimo mrizku
        std::optional<float> highestAround(float x, float z) const
        {
            if (m_heights.empty())
            {
                return std::nullopt;
            }
            const float columnAt = std::floor((x - m_left) / m_step);
            const float rowAt = std::floor((z - m_top) / m_step);
            const bool inside = columnAt >= 0.0f && rowAt >= 0.0f && columnAt < float(m_columns) && rowAt < float(m_rows);
            if (!inside)   // az pak prevod: z konzole muze prijit jakakoli poloha
            {
                return std::nullopt;
            }
            const int column = static_cast<int>(columnAt);
            const int row = static_cast<int>(rowAt);
            const int firstColumn = std::max(column - 1, 0);
            const int lastColumn = std::min(column + 1, m_columns - 1);
            const int firstRow = std::max(row - 1, 0);
            const int lastRow = std::min(row + 1, m_rows - 1);
            float highest = std::numeric_limits<float>::lowest();
            for (int r = firstRow; r <= lastRow; ++r)
            {
                for (int c = firstColumn; c <= lastColumn; ++c)
                {
                    highest = std::max(highest, m_heights[static_cast<size_t>(r) * m_columns + c]);
                }
            }
            return highest;
        }

    private:

        int m_columns = 0;
        int m_rows = 0;
        float m_step = 1.0f;   // m mezi radky i sloupci
        float m_left = 0.0f;   // x prvniho sloupce
        float m_top = 0.0f;    // z prvniho radku
        std::vector<float> m_heights;
    };

    // Teren sceny. Nacte se v setup, pak se nemeni a smi ho cist vic vlaken.
    // Prazdny (scena ho nema) nic nekresli a nic nedela.
    class Ground
    {
    public:

        // Neuplny popis nebo chybejici soubor = std::runtime_error. S details (musi teren
        // prezit) se blizsi site rozrezou, aby je dlazdice mohly nahradit (drawPieces).
        void load(const Core::JsonValue& section, Host::SetupContext& context, TerrainDetails::Tiles* details = nullptr)
        {
            readDescription(section);
            m_split = details && !details->empty() && m_levels.size() > 1;
            if (m_split && (m_shadowLevel || !m_reliefMap.empty()))
            {
                // blizsi site jsou rozrezane, stin ani relief nemaji celou sit, ze ktere by vysly
                throw section.error("okoli s podrobnymi dlazdicemi nemuze vrhat stin ani mit relief");
            }
            prepareFiles(context);
            prepareSurvey(context);
            if (!m_heightsFile.empty())
            {
                m_heights = HeightGrid::read(context.assets.path(m_heightsFile));
            }
            const Assets::TextureHandle relief = m_reliefMap.empty()
                ? Assets::TEXTURE_HANDLE_INVALID
                : context.assets.texture(m_reliefMap);
            m_blocks.reserve(m_names.size());
            for (const std::string& name : m_names)
            {
                m_blocks.push_back(loadBlock(context, name, relief));
            }
            if (m_split)
            {
                splitBlocks(context, *details);
            }
            Core::Log::info("Svet: teren %zu kusu v %zu urovnich", m_blocks.size(), m_levels.size());
        }

        bool empty() const
        {
            return m_blocks.empty();
        }

        // nejvic prikazu, ktere prida setCasterCurvature a draw
        size_t drawListCapacity() const
        {
            return std::max(m_blocks.size(), m_mostPieces) + 4;   // parametry shaderu zeme a stinici zeme, dvakrat nastaveni reliefu
        }

        bool hasSurveyed() const
        {
            return !m_surveyedFolder.empty();
        }

        size_t levelCount() const
        {
            return m_levels.size();
        }

        View startView() const
        {
            return m_start;
        }

        // Co z terenu vrha stin: site urovne "castsShadow", zakrivene jako ty kreslene
        // (setCasterCurvature).
        std::vector<Assets::MeshInstance> shadowCasters(Assets::ResourceManager& resources) const
        {
            std::vector<Assets::MeshInstance> casters;
            if (!m_shadowLevel || m_blocks.empty())
            {
                return casters;
            }
            const Assets::MaterialHandle material = resources.materialRegister({
                .shader = Assets::FragmentShaderId::Solid,
                .vertexShader = &Assets::kVertexProgram<VertexEarthCurvatureCaster>,
            });
            casters.reserve(m_blocks.size());
            for (const Block& block : m_blocks)
            {
                Assets::MeshInstance caster = block.levels[*m_shadowLevel];
                caster.material = material;
                casters.push_back(caster);
            }
            return casters;
        }

        // ---- krok logiky ----

        void clampAbove(WorldPosition& position) const
        {
            const std::optional<float> highest = m_heights.highestAround(float(position.x), float(position.z));
            if (highest)
            {
                position.y = std::max(position.y, double(*highest + m_clearance));
            }
        }

        // Vzdalenost (m) ve smeru direction (jednotkovy), kde paprsek od eye potka teren
        // tak, jak se kresli zakriveny (bendOf); nullopt = do limit ho nepotka. Meri se na
        // nejhrubsi siti, od presnejsi se lisi asi o metr.
        std::optional<float> distanceAlong(const WorldPosition& eye, const Vec4& direction, float bend, float limit) const
        {
            struct Crossing
            {
                float entry;
                uint32_t block;
            };
            std::array<Crossing, kMaxBlocks> crossings;
            size_t count = 0;
            for (size_t i = 0; i < m_blocks.size(); ++i)
            {
                const std::optional<float> entry = Box{ m_blocks[i].boundsMin, m_blocks[i].boundsMax }.entryOf(eye, direction, bend);
                if (entry && *entry < limit)
                {
                    crossings[count++] = { .entry = *entry, .block = uint32_t(i) };
                }
            }
            std::sort(crossings.begin(), crossings.begin() + count, [](const Crossing& a, const Crossing& b)
            {
                return a.entry < b.entry;
            });
            std::optional<float> nearest;
            for (size_t i = 0; i < count; ++i)
            {
                if (nearest && crossings[i].entry > *nearest)
                {
                    break;
                }
                const std::optional<float> hit = m_blocks[crossings[i].block].shape.distanceAlong(eye, direction, bend, nearest.value_or(limit));
                if (hit)
                {
                    nearest = hit;
                }
            }
            return nearest;
        }

        // Hloubka (m ve smeru pohledu), pred kterou v obraze zadny teren neni, nejvyse
        // limit. Jde po spodnim okraji obrazu: teren pod nim videt neni a nad nim az za
        // mistem, kde okraj teren potka. nullopt = neda se rict: pohled moc strmy, kamera
        // v terenu, teren bez "heights".
        std::optional<float> emptyDepth(const Geometry::FreeLook& look, float fovRad, float aspect, float limit) const
        {
            constexpr float kSteepest = 1.3f;      // rad, krajni paprsky od vodorovne
            constexpr float kStep = 25.0f;         // m, mensi nez bunka mrizky vysek
            constexpr float kRoughness = 15.0f;    // m, o kolik smi povrch presahnout mrizku (namereny relief)
            constexpr float kSafety = 0.7f;
            constexpr int kSideSteps = 4;          // na kazdou stranu od stredu
            const float top = look.pitch + fovRad * 0.5f;
            const float bottom = look.pitch - fovRad * 0.5f;
            if (m_heights.empty() || top > kSteepest || bottom < -kSteepest)
            {
                return std::nullopt;
            }
            const float halfHeight = std::tan(fovRad * 0.5f);
            const Vec4 forward = look.forward();
            const Vec4 right = look.right();
            const Vec4 up = look.up();
            float depth = 0.0f;
            for (; depth < limit; depth += kStep)
            {
                bool meetsGround = false;
                for (int side = -kSideSteps; side <= kSideSteps; ++side)
                {
                    const float across = halfHeight * aspect * float(side) / float(kSideSteps);
                    const Vec4 edge = (look.position + (forward - up * halfHeight + right * across) * depth).rounded();
                    const std::optional<float> highest = m_heights.highestAround(edge.x, edge.z);
                    meetsGround = meetsGround || (highest && edge.y < *highest + kRoughness);
                }
                if (meetsGround)
                {
                    break;
                }
            }
            if (depth == 0.0f)
            {
                return std::nullopt;
            }
            // nad okrajem muze byt tentyz svah v mensi hloubce, nejmensi u horniho kraje
            const float slope = std::tan(look.pitch);
            const float nearer = (1.0f + std::tan(top) * slope) / (1.0f + std::tan(bottom) * slope);
            return std::min(limit, (depth - kStep) * std::min(1.0f, nearer) * kSafety);
        }

        void selectLevels(View& view, const Sight& sight) const
        {
            for (size_t i = 0; i < m_blocks.size(); ++i)
            {
                const float distance = m_blocks[i].distanceIn(sight);
                const size_t before = view.level[i];
                size_t wanted = 0;
                while (wanted + 1 < m_levels.size())
                {
                    const float limit = view.reach[wanted] * (before <= wanted ? kLeaveFactor : 1.0f);
                    if (distance < limit)
                    {
                        break;
                    }
                    ++wanted;
                }
                view.level[i] = static_cast<uint8_t>(wanted);
            }
        }

        // Kazdy krok rekne streamingu, co chce: blizke kusy load, vzdalene release.
        // Opakovany load streaming odfiltruje; neprijaty pozadavek (plna fronta,
        // odstup po selhani) se sam zopakuje v dalsim kroku. Dokud textura neni v
        // backendu, kresli engine nahradni.
        void streamTextures(const Sight& sight, Render::TextureStreaming& textures) const
        {
            for (size_t quality = 0; quality < m_streamed.size(); ++quality)
            {
                streamQuality(m_streamed[quality], textures,
                    [this, quality](uint32_t block) { return m_blocks[block].slots[quality]; },
                    [this, quality](uint32_t block) -> const std::string& { return m_blocks[block].files[quality]; },
                    [this, &sight](uint32_t block) { return m_blocks[block].distanceIn(sight); });
            }
        }

        // Mapy namereneho povrchu kolem kamery, o kus dal, nez kam se kresli. Priblizeni nic
        // nemeni: povrch se posouva podle skutecne vzdalenosti.
        void streamSurvey(const View& view, const Vec4& camera, Render::TextureStreaming& textures) const
        {
            if (!hasSurveyed())
            {
                return;
            }
            constexpr float kAhead = 500.0f;      // m
            constexpr float kBehind = 1000.0f;    // m
            constexpr uint32_t kMost = 24;        // kusu, po 27 MB
            const bool wanted = view.relief == Relief::Combined || view.relief == Relief::Measured;
            const StreamedTexture limits{
                .suffix = {},
                .load = wanted ? view.surveyedRange + kAhead : 0.0f,
                .release = wanted ? view.surveyedRange + kBehind : 0.0f,
                .most = kMost,
            };
            streamQuality(limits, textures,
                [this](uint32_t block) { return m_blocks[block].surveySlot; },
                [this](uint32_t block) -> const std::string& { return m_blocks[block].surveyFile; },
                [this, &camera](uint32_t block) { return m_blocks[block].distanceTo(camera); });
        }

        // Kresli se pod dlazdici sit, kterou jde vynechat?
        bool canReplace(const View& view, uint32_t tile) const
        {
            return tile < m_ownerOfTile.size() && m_ownerOfTile[tile] != kNoBlock
                && view.level[m_ownerOfTile[tile]] + 1u < m_levels.size();
        }

        // ---- kresleni ----

        // Pokles zeme na ctverec vzdalenosti od kamery, i pro vysku mlhy.
        float bendOf(const View& view) const
        {
            return view.curved ? earthBend(view.earthRadius * 1000.0f, view.refraction) : 0.0f;
        }

        // Zakriveni zeme, ktera vrha stin; pred kazdym DrawList::castShadows.
        void setCasterCurvature(Render::DrawList& out, const View& view, const Vec4& camera) const
        {
            if (!m_shadowLevel || m_blocks.empty())
            {
                return;
            }
            out.setVertexParams<VertexEarthCurvatureCaster>({
                .bend = bendOf(view),
                .viewerX = camera.x,
                .viewerY = camera.y,
                .viewerZ = camera.z,
            });
        }

        // Nastavi parametry sveho vertex shaderu: kdo kresli po terenu jinym shaderem s
        // parametry, musi je nastavit znovu (DrawList::setVertexParams).
        void draw(Render::DrawList& out, const View& view, const Vec4& camera, const Render::Displacement& displacement,
                  const TerrainDetails::View* details = nullptr) const
        {
            if (m_blocks.empty())
            {
                return;
            }
            out.setVertexParams<VertexEarthCurvature>({ .bend = bendOf(view) });
            bool anySurveyed = false;
            for (size_t i = 0; i < m_blocks.size(); ++i)
            {
                const Block& block = m_blocks[i];
                const size_t level = view.level[i];
                if (m_split && level + 1 < m_levels.size())
                {
                    drawPieces(out, block, level, details);
                    continue;
                }
                if (drawsSurveyed(block, view, level, camera))
                {
                    anySurveyed = true;
                    continue;
                }
                // Delit trojuhelniky stoji na karte cas, i kdyz je kus cely za dosahem reliefu.
                const bool displaced = level == 0 && block.hasRelief && view.relief != Relief::None
                    && displacement.scale > 0.0f && block.distanceTo(camera) < displacement.reach;
                out.drawMesh(Mtx4::Identity(), displaced ? block.relief : block.levels[level]);
            }
            if (!anySurveyed)
            {
                return;
            }
            out.setDisplacement({
                .scale = view.relief == Relief::Combined ? displacement.scale : 0.0f,
                .reach = view.surveyedRange,
                .finest = view.surveyedDetail,
            });
            for (size_t i = 0; i < m_blocks.size(); ++i)
            {
                if (drawsSurveyed(m_blocks[i], view, view.level[i], camera))
                {
                    out.drawMesh(Mtx4::Identity(), m_blocks[i].surveyed);
                }
            }
            out.setDisplacement(displacement);
        }

    private:

        static constexpr float kLeaveFactor = 1.4f;
        static constexpr uint32_t kNoBlock = 0xFFFFFFFFu;

        struct Level
        {
            std::string folder;
        };

        struct StreamedTexture
        {
            std::string suffix;
            float load = 0.0f;      // m
            float release = 0.0f;   // m
            uint32_t most = 0;      // kusu naraz
        };

        // Obalka ve svete; dokud ji nic nerozsiri, je obracena (prazdna).
        struct Box
        {
            Vec4 min{ 1e30f, 1e30f, 1e30f, 1.0f };
            Vec4 max{ -1e30f, -1e30f, -1e30f, 1.0f };

            void extend(const Vec4& point)
            {
                min = Vec4(std::min(min.x, point.x), std::min(min.y, point.y), std::min(min.z, point.z), 1.0f);
                max = Vec4(std::max(max.x, point.x), std::max(max.y, point.y), std::max(max.z, point.z), 1.0f);
            }

            // Kde paprsek vstoupi do obalky rozsirene dolu o pokles zakriveni; uvnitr 0, mimo nullopt.
            std::optional<float> entryOf(const WorldPosition& eye, const Vec4& direction, float bend) const
            {
                const Vec4 low = WorldPosition(min) - eye;
                const Vec4 high = WorldPosition(max) - eye;
                const float farX = std::max(std::fabs(low.x), std::fabs(high.x));
                const float farZ = std::max(std::fabs(low.z), std::fabs(high.z));
                const float drop = bend * (farX * farX + farZ * farZ);
                const float from[3] = { low.x, low.y - drop, low.z };
                const float to[3] = { high.x, high.y, high.z };
                const float along[3] = { direction.x, direction.y, direction.z };
                float entry = 0.0f;
                float exit = std::numeric_limits<float>::max();
                for (int axis = 0; axis < 3; ++axis)
                {
                    if (std::fabs(along[axis]) < 1e-9f)
                    {
                        if (from[axis] > 0.0f || to[axis] < 0.0f)
                        {
                            return std::nullopt;
                        }
                        continue;
                    }
                    const float first = from[axis] / along[axis];
                    const float second = to[axis] / along[axis];
                    entry = std::max(entry, std::min(first, second));
                    exit = std::min(exit, std::max(first, second));
                }
                return entry <= exit ? std::optional<float>(entry) : std::nullopt;
            }
        };

        // Nejhrubsi sit kusu k mereni; site v ResourceManageru smi za behu cist jen vykreslovani.
        struct Shape
        {
            std::vector<std::array<float, 3>> points;   // od center
            std::vector<uint32_t> indices;              // trojuhelniky serazene podle policek
            WorldPosition center;

            // indexy [first, end) jednoho policka site
            struct Cell
            {
                Box box;
                size_t first = 0;
                size_t end = 0;
            };
            std::vector<Cell> cells;

            void copyFrom(const Geometry::MeshData& mesh, const Vec4& meshCenter)
            {
                points.reserve(mesh.positions.size());
                for (const Vec4& point : mesh.positions)
                {
                    points.push_back({ point.x, point.y, point.z });
                }
                center = meshCenter;
                splitToCells(mesh.indices);
            }

            // Policka 16 x 16 podle prvniho vrcholu: paprsek pak zkousi jen trojuhelniky kolem sebe.
            void splitToCells(const std::vector<uint32_t>& triangles)
            {
                constexpr int kPerSide = 16;
                Box whole;
                for (const std::array<float, 3>& point : points)
                {
                    whole.extend(Vec4(point[0], point[1], point[2], 1.0f));
                }
                const auto stepOf = [](float value, float low, float high)
                {
                    const float part = high > low ? (value - low) / (high - low) : 0.0f;
                    return std::clamp(static_cast<int>(part * kPerSide), 0, kPerSide - 1);
                };
                std::vector<std::vector<uint32_t>> sorted(kPerSide * kPerSide);
                for (size_t i = 0; i + 2 < triangles.size(); i += 3)
                {
                    const std::array<float, 3>& corner = points[triangles[i]];
                    const int column = stepOf(corner[0], whole.min.x, whole.max.x);
                    const int row = stepOf(corner[2], whole.min.z, whole.max.z);
                    std::vector<uint32_t>& cell = sorted[size_t(row) * kPerSide + column];
                    cell.insert(cell.end(), { triangles[i], triangles[i + 1], triangles[i + 2] });
                }
                indices.reserve(triangles.size());
                for (const std::vector<uint32_t>& cell : sorted)
                {
                    if (cell.empty())
                    {
                        continue;
                    }
                    Cell added;
                    added.first = indices.size();
                    added.end = added.first + cell.size();
                    for (const uint32_t index : cell)
                    {
                        const std::array<float, 3>& point = points[index];
                        added.box.extend((center + Vec4(point[0], point[1], point[2], 0.0f)).rounded());
                    }
                    indices.insert(indices.end(), cell.begin(), cell.end());
                    cells.push_back(added);
                }
            }

            // viz Ground::distanceAlong; blizsi nez limit
            std::optional<float> distanceAlong(const WorldPosition& eye, const Vec4& direction, float bend, float limit) const
            {
                constexpr float kTolerance = 1e-3f;   // at paprsek nepropadne hranou mezi trojuhelniky
                const Vec4 offset = WorldPosition(center) - eye;
                const auto seen = [&](uint32_t index)
                {
                    const std::array<float, 3>& point = points[index];
                    const float x = point[0] + offset.x;
                    const float z = point[2] + offset.z;
                    return Vec4(x, point[1] + offset.y - bend * (x * x + z * z), z, 0.0f);
                };
                std::optional<float> nearest;
                for (const Cell& cell : cells)
                {
                    const std::optional<float> entry = cell.box.entryOf(eye, direction, bend);
                    if (!entry || *entry > nearest.value_or(limit))
                    {
                        continue;
                    }
                    for (size_t i = cell.first; i < cell.end; i += 3)
                    {
                        const Vec4 corner = seen(indices[i]);
                        const Vec4 edge1 = seen(indices[i + 1]) - corner;
                        const Vec4 edge2 = seen(indices[i + 2]) - corner;
                        const Vec4 across = Vec4::cross(direction, edge2);
                        const float determinant = Vec4::dot(edge1, across);
                        if (std::fabs(determinant) < 1e-9f)
                        {
                            continue;
                        }
                        const float u = -Vec4::dot(corner, across) / determinant;
                        if (u < -kTolerance || u > 1.0f + kTolerance)
                        {
                            continue;
                        }
                        const Vec4 upright = Vec4::cross(corner * -1.0f, edge1);
                        const float v = Vec4::dot(direction, upright) / determinant;
                        if (v < -kTolerance || u + v > 1.0f + kTolerance)
                        {
                            continue;
                        }
                        const float distance = Vec4::dot(edge2, upright) / determinant;
                        if (distance > 0.0f && distance < nearest.value_or(limit))
                        {
                            nearest = distance;
                        }
                    }
                }
                return nearest;
            }
        };

        // kousek site kusu v rozmeru podrobne dlazdice
        struct Piece
        {
            uint32_t tile = TerrainDetails::kNoTile;
            std::array<Assets::MeshInstance, kMaxLevels> levels;   // posledni uroven se nereze
        };

        struct Block
        {
            Shape shape;
            std::vector<Piece> pieces;
            std::array<Assets::MeshInstance, kMaxLevels> levels;
            Assets::MeshInstance relief;      // nejpresnejsi sit s posunutym povrchem
            bool hasRelief = false;
            Assets::MeshInstance surveyed;    // a s povrchem podle namerene mapy
            bool hasSurveyed = false;
            Assets::TextureHandle surveySlot = Assets::TEXTURE_HANDLE_INVALID;   // misto pro tu mapu
            std::string surveyFile;
            std::vector<Assets::TextureHandle> slots;   // mista podle m_streamed; INVALID = kus ji nema
            std::vector<std::string> files;             // a jejich soubory

            // obalka ve svete; dokud ji zadna sit nerozsiri, je obracena (prazdna)
            Vec4 boundsMin{ 1e30f, 1e30f, 1e30f, 1.0f };
            Vec4 boundsMax{ -1e30f, -1e30f, -1e30f, 1.0f };

            // bounds jsou od bodu center
            void extendBounds(const Geometry::MeshBounds& bounds, const Vec4& center)
            {
                if (!bounds.bounded)
                {
                    return;
                }
                boundsMin.x = std::min(boundsMin.x, center.x + bounds.min.x);
                boundsMin.y = std::min(boundsMin.y, center.y + bounds.min.y);
                boundsMin.z = std::min(boundsMin.z, center.z + bounds.min.z);
                boundsMax.x = std::max(boundsMax.x, center.x + bounds.max.x);
                boundsMax.y = std::max(boundsMax.y, center.y + bounds.max.y);
                boundsMax.z = std::max(boundsMax.z, center.z + bounds.max.z);
            }

            // vzdalenost bodu od nejblizsiho mista obalky, uvnitr 0
            float distanceTo(const Vec4& point) const
            {
                const float dx = std::max({ boundsMin.x - point.x, 0.0f, point.x - boundsMax.x });
                const float dy = std::max({ boundsMin.y - point.y, 0.0f, point.y - boundsMax.y });
                const float dz = std::max({ boundsMin.z - point.z, 0.0f, point.z - boundsMax.z });
                return std::sqrt(dx * dx + dy * dy + dz * dz);
            }

            // Jak daleko se kus zda v obraze; bez priblizeni je to skutecna vzdalenost.
            float distanceIn(const Sight& sight) const
            {
                return sight.distanceTo(boundsMin, boundsMax);
            }
        };

        static bool drawsSurveyed(const Block& block, const View& view, size_t level, const Vec4& camera)
        {
            return level == 0 && block.hasSurveyed
                && (view.relief == Relief::Combined || view.relief == Relief::Measured)
                && block.distanceTo(camera) < view.surveyedRange;
        }

        // ---- popis ----

        void readDescription(const Core::JsonValue& section)
        {
            Assets::warnUnknownMembers(section, "terrain", { "blocks", "levels", "textures", "specular", "shininess",
                "displacement", "surveyed", "heights", "clearance", "earthCurvature", "earthRadius", "refraction" });
            for (const Core::JsonValue& name : section.required("blocks").items())
            {
                m_names.push_back(name.text());
            }
            if (m_names.empty() || m_names.size() > kMaxBlocks)
            {
                throw section.error("teren smi mit 1 az " + std::to_string(kMaxBlocks) + " kusu");
            }
            readLevels(section.required("levels"));
            readTextures(section.required("textures"));
            m_specular = realOr(section, "specular", 0.0f);
            m_shininess = realOr(section, "shininess", m_shininess);
            if (const Core::JsonValue relief = section.find("displacement"))
            {
                Assets::warnUnknownMembers(relief, "displacement", { "map", "depth", "tile" });
                m_reliefMap = relief.required("map").text();
                m_reliefDepth = relief.required("depth").real();
                m_reliefTile = relief.required("tile").real();
            }
            if (const Core::JsonValue surveyed = section.find("surveyed"))
            {
                Assets::warnUnknownMembers(surveyed, "surveyed", { "folder", "depth", "range", "detail" });
                m_surveyedFolder = surveyed.required("folder").text();
                m_surveyedDepth = realOr(surveyed, "depth", 0.0f);
                m_start.surveyedRange = surveyed.required("range").realIn(1.0f, kLongestRelief);
                m_start.surveyedDetail = surveyed.required("detail").realIn(kFinestRelief, kCoarsestRelief);
            }
            if (const Core::JsonValue heights = section.find("heights"))
            {
                m_heightsFile = heights.text();
            }
            m_clearance = realOr(section, "clearance", m_clearance);
            const Core::JsonValue curvature = section.find("earthCurvature");
            m_start.curved = curvature && curvature.flag();
            if (const Core::JsonValue radius = section.find("earthRadius"))
            {
                m_start.earthRadius = radius.realIn(kSmallestEarth, kLargestEarth);
            }
            if (const Core::JsonValue refraction = section.find("refraction"))
            {
                m_start.refraction = refraction.realIn(0.0f, 1.0f);
            }
        }

        static float realOr(const Core::JsonValue& section, std::string_view name, float missing)
        {
            const Core::JsonValue value = section.find(name);
            return value ? value.real() : missing;
        }

        void readLevels(const Core::JsonValue& levels)
        {
            bool closed = false;   // uroven bez "to" uz byla
            for (const Core::JsonValue& item : levels.items())
            {
                Assets::warnUnknownMembers(item, "levels", { "folder", "to", "castsShadow" });
                if (closed || m_levels.size() == kMaxLevels)
                {
                    throw item.error("urovni smi byt nejvys " + std::to_string(kMaxLevels) + " a jen posledni je bez \"to\"");
                }
                const Core::JsonValue to = item.find("to");
                closed = !to;
                if (to)
                {
                    m_start.reach[m_levels.size()] = to.realIn(0.0f, kLongestLevel);
                }
                const Core::JsonValue castsShadow = item.find("castsShadow");
                if (castsShadow && castsShadow.flag())
                {
                    m_shadowLevel = m_levels.size();
                }
                m_levels.push_back({ .folder = item.required("folder").text() });
            }
            if (!closed)
            {
                throw levels.error("posledni uroven ma byt bez \"to\", aby se kreslilo i v dalce");
            }
        }

        void readTextures(const Core::JsonValue& textures)
        {
            Assets::warnUnknownMembers(textures, "textures", { "folder", "base", "streamed" });
            m_textureFolder = textures.required("folder").text();
            m_baseSuffix = textures.required("base").text();
            const Core::JsonValue streamed = textures.find("streamed");
            if (!streamed)
            {
                return;
            }
            for (const Core::JsonValue& item : streamed.items())
            {
                Assets::warnUnknownMembers(item, "streamed", { "suffix", "load", "release", "most" });
                m_streamed.push_back({
                    .suffix = item.required("suffix").text(),
                    .load = item.required("load").real(),
                    .release = item.required("release").real(),
                    .most = item.required("most").wholeIn(1, kMaxBlocks),
                });
                if (m_streamed.back().release < m_streamed.back().load)
                {
                    throw item.error("release nesmi byt bliz nez load, textura by se porad nacitala a poustela");
                }
            }
        }

        // ---- nacteni ----

        std::string meshFile(const Assets::AssetLoader& assets, size_t level, const std::string& block) const
        {
            const std::string file = m_levels[level].folder + "/" + block;
            const std::string binary = file + ".glmesh";   // jen se precte; .obj se v Debugu parsuje radove dele
            return assets.exists(binary) ? binary : file + ".obj";
        }

        std::string textureFile(const std::string& block, const std::string& suffix) const
        {
            return m_textureFolder + "/" + block + suffix;
        }

        std::string surveyFile(const std::string& block) const
        {
            return m_surveyedFolder + "/" + block + ".png";
        }

        bool hasSurvey(const Assets::AssetLoader& assets, const std::string& block) const
        {
            return !m_surveyedFolder.empty() && assets.exists(surveyFile(block));
        }

        // Soubory vsech kusu najednou na vice vlaknech.
        void prepareFiles(Host::SetupContext& context) const
        {
            std::vector<std::string> meshes;
            std::vector<std::string> images;
            for (const std::string& name : m_names)
            {
                for (size_t level = m_split ? m_levels.size() - 1 : 0; level < m_levels.size(); ++level)
                {
                    meshes.push_back(meshFile(context.assets, level, name));
                }
                images.push_back(textureFile(name, m_baseSuffix));
            }
            context.assets.prepare(meshes, images, context.tasks);
        }

        // Rozsahy vysek kusu a textura, ktera povrch nemeni, pro misto bez nahrane mapy.
        void prepareSurvey(Host::SetupContext& context)
        {
            if (!hasSurveyed())
            {
                return;
            }
            constexpr uint32_t kUnchanged = 0x80808080u;   // vyska uprostred, normala site
            m_unchangedSurface = context.resources.textureRegister({ .width = 1, .height = 1, .pixels = { kUnchanged } });
            if (m_surveyedDepth > 0.0f)
            {
                return;
            }
            const std::string path = context.assets.path(m_surveyedFolder + "/zmereny.txt");
            std::ifstream file(Core::pathFromUtf8(path));
            std::string name;
            float depth = 0.0f;
            while (file >> name >> depth)
            {
                m_surveyedDepths[name] = depth;
            }
            const bool known = std::any_of(m_names.begin(), m_names.end(), [this](const std::string& block)
            {
                return m_surveyedDepths.contains(block);
            });
            if (!known)   // i soubor od starsiho nastroje, ktery mel jeden spolecny rozsah
            {
                throw std::runtime_error("Svet: v " + path + " neni rozsah vysek zadneho kusu terenu");
            }
        }

        // 0 = kus namereny povrch nema
        float surveyedDepthOf(const std::string& block) const
        {
            if (m_surveyedDepth > 0.0f)
            {
                return m_surveyedDepth;
            }
            const auto found = m_surveyedDepths.find(block);
            return found == m_surveyedDepths.end() ? 0.0f : found->second;
        }

        // Vsechny urovne kusu maji stejne UV, takze i spolecny material.
        Block loadBlock(Host::SetupContext& context, const std::string& name, Assets::TextureHandle relief) const
        {
            Block block;
            const Assets::Material plain{
                .shader = Assets::FragmentShaderId::TexturedLit,
                .texture = registerTextures(context, name, block),
                .specular = m_specular,       // leskly povrch bere normaly vrcholu, jinak by kazdy trojuhelnik mel svuj odstin
                .shininess = m_shininess,
                .vertexShader = &Assets::kVertexProgram<VertexEarthCurvature>,
            };
            const Assets::MaterialHandle material = context.resources.materialRegister(plain);
            // relief se opakuje v souradnicich site: sousedni kusy navazi jen se stredy o cele dlazdice
            const float centerGrid = m_reliefMap.empty() ? 1.0f : m_reliefTile;
            for (size_t level = m_split ? m_levels.size() - 1 : 0; level < m_levels.size(); ++level)
            {
                const auto [mesh, center] = context.assets.centeredMesh(meshFile(context.assets, level, name), centerGrid);
                block.extendBounds(context.resources.meshBounds(mesh), center);
                if (level + 1 == m_levels.size())
                {
                    block.shape.copyFrom(context.resources.meshGet(mesh), center);
                }
                block.levels[level] = Assets::MeshInstance{
                    .mesh = mesh,
                    .localTransform = Mtx4::Translation(center.x, center.y, center.z),
                    .color = Core::Color(255, 255, 255),   // jen kdyby textura chybela
                    .material = material,
                };
            }
            if (relief != Assets::TEXTURE_HANDLE_INVALID)
            {
                Assets::Material displaced = plain;
                displaced.displacement = m_reliefDepth;
                displaced.displacementMap = relief;
                displaced.displacementTile = m_reliefTile;
                block.relief = block.levels[0];
                block.relief.material = context.resources.materialRegister(displaced);
                block.hasRelief = true;
            }
            const float surveyedDepth = surveyedDepthOf(name);
            if (!m_split && surveyedDepth > 0.0f && hasSurvey(context.assets, name))
            {
                // krajni body mapy lezi presne na krajnich vrcholech site, obdelnik presahuje o pul bodu (1 m)
                const Geometry::MeshBounds& bounds = context.resources.meshBounds(block.levels[0].mesh);
                block.surveySlot = context.resources.textureRegisterStreamed(m_unchangedSurface);
                block.surveyFile = context.assets.path(surveyFile(name));
                Assets::Material measured = block.hasRelief ? context.resources.materialGet(block.relief.material) : plain;
                measured.measured = {
                    .map = block.surveySlot,
                    .heightRange = surveyedDepth,
                    .x = bounds.min.x - 0.5f,
                    .z = bounds.min.z - 0.5f,
                    .width = bounds.max.x - bounds.min.x + 1.0f,
                    .depth = bounds.max.z - bounds.min.z + 1.0f,
                };
                block.surveyed = block.levels[0];
                block.surveyed.material = context.resources.materialRegister(measured);
                block.hasSurveyed = true;
            }
            return block;
        }

        // Blizsi urovne po kouscich v mrizce dlazdic. Cte a reze se na vice vlaknech, registruje se tady.
        void splitBlocks(Host::SetupContext& context, TerrainDetails::Tiles& details)
        {
            struct Cut
            {
                Vec4 center;
                std::vector<Geometry::MeshData> pieces;
            };
            const size_t cutLevels = m_levels.size() - 1;
            std::vector<Cut> cuts(m_blocks.size() * cutLevels);
            std::vector<MeshSplit::Grid> grids(m_blocks.size());
            std::vector<std::string> files;
            for (size_t i = 0; i < m_blocks.size(); ++i)
            {
                // kusy i dlazdice lezi na stejne mrizce, sukne a pul bodu navic se zaokrouhli
                const Block& block = m_blocks[i];
                grids[i] = MeshSplit::Grid{
                    .left = block.boundsMin.x,
                    .top = block.boundsMin.z,
                    .width = details.tileWidth(),
                    .depth = details.tileDepth(),
                    .columns = std::max(1, int(std::lround((block.boundsMax.x - block.boundsMin.x) / details.tileWidth()))),
                    .rows = std::max(1, int(std::lround((block.boundsMax.z - block.boundsMin.z) / details.tileDepth()))),
                };
                details.alignToTiles(grids[i].left, grids[i].top);
                for (size_t level = 0; level < cutLevels; ++level)
                {
                    files.push_back(context.assets.path(meshFile(context.assets, level, m_names[i])));
                }
            }
            const Assets::ModelImporter importer;
            context.tasks.parallelFor(cuts.size(), 1, [&](size_t first, size_t end)
            {
                for (size_t i = first; i < end; ++i)
                {
                    Geometry::MeshData mesh = importer.load(files[i]).mesh;
                    cuts[i].center = mesh.recenter();
                    MeshSplit::Grid grid = grids[i / cutLevels];
                    grid.left -= cuts[i].center.x;
                    grid.top -= cuts[i].center.z;
                    cuts[i].pieces = MeshSplit::Splitter::split(mesh, grid);
                }
            });
            m_ownerOfTile.assign(details.count(), kNoBlock);
            m_mostPieces = 0;
            for (size_t i = 0; i < m_blocks.size(); ++i)
            {
                Block& block = m_blocks[i];
                block.pieces.resize(size_t(grids[i].columns) * grids[i].rows);
                m_mostPieces += block.pieces.size();
                for (size_t k = 0; k < block.pieces.size(); ++k)
                {
                    Piece& piece = block.pieces[k];
                    const float left = grids[i].left + float(k % grids[i].columns) * grids[i].width;
                    const float top = grids[i].top + float(k / grids[i].columns) * grids[i].depth;
                    piece.tile = details.tileAt(left, top);
                    float low = std::numeric_limits<float>::max();
                    float high = std::numeric_limits<float>::lowest();
                    for (size_t level = 0; level < cutLevels; ++level)
                    {
                        Cut& cut = cuts[i * cutLevels + level];
                        const Geometry::MeshBounds bounds = Geometry::computeBounds(cut.pieces[k].positions);
                        block.extendBounds(bounds, cut.center);
                        if (bounds.bounded)
                        {
                            low = std::min(low, cut.center.y + bounds.min.y);
                            high = std::max(high, cut.center.y + bounds.max.y);
                        }
                        piece.levels[level] = block.levels[cutLevels];
                        piece.levels[level].mesh = context.resources.meshRegister(std::move(cut.pieces[k]));
                        piece.levels[level].localTransform = Mtx4::Translation(cut.center.x, cut.center.y, cut.center.z);
                    }
                    if (piece.tile != TerrainDetails::kNoTile && low <= high)
                    {
                        details.setHeights(piece.tile, low, high);
                        m_ownerOfTile[piece.tile] = uint32_t(i);
                    }
                }
            }
        }

        static void drawPieces(Render::DrawList& out, const Block& block, size_t level, const TerrainDetails::View* details)
        {
            for (const Piece& piece : block.pieces)
            {
                const bool replaced = details && piece.tile != TerrainDetails::kNoTile && details->shown[piece.tile] != 0;
                if (!replaced)
                {
                    out.drawMesh(Mtx4::Identity(), piece.levels[level]);
                }
            }
        }

        // Zakladni textura je vzdy v backendu. Kvalitnejsi jsou jen mista, kazde s
        // predchozi jako nahradni; nacitaji se az za letu. Vraci nejlepsi, kterou kus ma:
        // dokud neni v backendu, kresli engine sam nahradni z retezu.
        Assets::TextureHandle registerTextures(Host::SetupContext& context, const std::string& name, Block& block) const
        {
            Assets::TextureHandle best = context.assets.texture(textureFile(name, m_baseSuffix));
            context.resources.textureSetDebugTint(best, tintOf(0));
            for (size_t quality = 0; quality < m_streamed.size(); ++quality)
            {
                const std::string file = textureFile(name, m_streamed[quality].suffix);
                const bool exists = context.assets.exists(file);
                if (exists)
                {
                    best = context.resources.textureRegisterStreamed(best);
                    context.resources.textureSetDebugTint(best, tintOf(quality + 1));
                }
                block.slots.push_back(exists ? best : Assets::TEXTURE_HANDLE_INVALID);
                block.files.push_back(exists ? context.assets.path(file) : std::string());
            }
            return best;
        }

        // Odstin do pohledu na kvalitu textur: zakladni (0) skoro bily, nejlepsi cerveny.
        uint32_t tintOf(size_t quality) const
        {
            constexpr float kPalest = 224.0f;
            constexpr float kDeepest = 40.0f;
            const float part = m_streamed.empty() ? 0.0f : float(quality) / float(m_streamed.size());
            const uint32_t rest = static_cast<uint32_t>(kPalest + (kDeepest - kPalest) * part);
            return 0xFFFF0000u | (rest << 8) | rest;
        }

        // Nejvyse "most" kusu, prednost maji nejblizsi. Kdyz jsou mista plna a ceka kus
        // vyrazne blizsi, uvolni se v jednom kroku jedno, to nejvzdalenejsi.
        // slotOf, fileOf a distanceOf = misto, soubor a vzdalenost kusu podle poradi.
        template<typename SlotOf, typename FileOf, typename DistanceOf>
        void streamQuality(const StreamedTexture& limits, Render::TextureStreaming& textures,
                           const SlotOf& slotOf, const FileOf& fileOf, const DistanceOf& distanceOf) const
        {
            constexpr float kWorthSwapping = 0.7f;
            struct Waiting
            {
                float distance;
                uint32_t block;
            };
            std::array<Waiting, kMaxBlocks> waiting;
            size_t waitingCount = 0;
            uint32_t active = 0;   // kolik kusu o ni uz zada
            float farthest = 0.0f;
            Assets::TextureHandle farthestSlot = Assets::TEXTURE_HANDLE_INVALID;
            for (size_t i = 0; i < m_blocks.size(); ++i)
            {
                const Assets::TextureHandle slot = slotOf(uint32_t(i));
                if (slot == Assets::TEXTURE_HANDLE_INVALID)
                {
                    continue;
                }
                const float distance = distanceOf(uint32_t(i));
                if (!textures.isLoadRequested(slot))
                {
                    if (distance < limits.load)
                    {
                        waiting[waitingCount++] = { .distance = distance, .block = uint32_t(i) };
                    }
                    continue;
                }
                if (distance >= limits.release && textures.release(slot))
                {
                    continue;
                }
                ++active;
                if (distance >= farthest)
                {
                    farthest = distance;
                    farthestSlot = slot;
                }
            }

            const auto end = waiting.begin() + waitingCount;
            std::sort(waiting.begin(), end, [](const Waiting& a, const Waiting& b)
            {
                return a.distance < b.distance;
            });
            auto next = waiting.begin();
            for (; next != end && active < limits.most; ++next)
            {
                if (textures.load(slotOf(next->block), fileOf(next->block)))
                {
                    ++active;
                }
            }
            if (next != end && next->distance < farthest * kWorthSwapping)
            {
                textures.release(farthestSlot);
            }
        }

        std::vector<std::string> m_names;
        std::vector<Level> m_levels;               // od nejpresnejsi
        std::optional<size_t> m_shadowLevel;
        std::string m_textureFolder;
        std::string m_baseSuffix;
        std::vector<StreamedTexture> m_streamed;   // od nejhorsi
        float m_specular = 0.0f;
        float m_shininess = 32.0f;
        std::string m_reliefMap;                   // prazdna = bez reliefu
        float m_reliefDepth = 0.0f;                // m
        float m_reliefTile = 1.0f;                 // m
        std::string m_surveyedFolder;              // prazdna = bez namereneho povrchu
        float m_surveyedDepth = 0.0f;              // m, spolecny rozsah; 0 = kazdy kus ma svuj
        std::unordered_map<std::string, float> m_surveyedDepths;
        Assets::TextureHandle m_unchangedSurface = Assets::TEXTURE_HANDLE_INVALID;
        std::string m_heightsFile;
        float m_clearance = 15.0f;                 // m
        View m_start;

        bool m_split = false;
        size_t m_mostPieces = 0;
        std::vector<uint32_t> m_ownerOfTile;       // ktery kus ma kousek pod dlazdici

        std::vector<Block> m_blocks;
        HeightGrid m_heights;
    };

}
