#pragma once

// Podrobny teren kolem kamery (backlog Funkce-113): dlazdice s presnou siti a jemnym
// snimkem, ktere se nacitaji za letu primo z dat, ktera na disku uz jsou. Kde dlazdice
// zrovna je, nahradi hruby teren prstencu okoli (Terrain::Ground::load). Cast sceny
// "details" (pise ji tools/tatry/podrobne.py):
//
//   "details": {
//     "tile": [ 2500, 2000 ],                    rozmer dlazdice v m (vychod, sever)
//     "origin": [ x, z ],                        kde ma svet pocatek souradnic souboru siti
//     "meshFolder": "E:/.../tin",
//     "levels": [ { "load": 900, "release": 1100, "most": 4 }, ... ],   od nejpresnejsi
//     "imageFolder": "E:/.../pyr",
//     "images": [ { "folder": "r4", "load": ..., "release": ..., "most": ... }, ... ],   od nejhorsi
//     "blocks": [ [ "AS00", x, z, [ "", "", "cz_dmr5g_1m_r1_e050/AS00.ply" ] ], ... ] }
//
// x, z = levy horni (severozapadni) roh dlazdice ve svete. Vzdalenosti jsou v metrech a v
// priblizeni se meni jako u ostatniho terenu (Terrain::Sight). Kresli se nejpresnejsi sit,
// ktera je na karte; dokud dlazdice nema aspon nejhorsi snimek, zustava hruby teren.
// Jen backend, ktery umi site nahravat za behu (Direct3D 12), jinak se nic nenahrazuje.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "Color.h"
#include "DrawCommand.h"
#include "FragmentShaderId.h"
#include "GameLogic.h"
#include "Json.h"
#include "Log.h"
#include "Material.h"
#include "MeshInstance.h"
#include "MeshStreaming.h"
#include "Mtx4.h"
#include "ResourceManager.h"
#include "SceneReader.h"
#include "TextureStreaming.h"
#include "TileMesh.h"
#include "VertexEarthCurvature.h"

namespace TerrainDetails
{

    namespace Assets = GLibpp::Assets;
    namespace Core = GLibpp::Core;
    namespace Geometry = GLibpp::Geometry;
    namespace Host = GLibpp::Host;
    namespace Render = GLibpp::Render;

    inline constexpr const char* kSection = "details";
    inline constexpr size_t kMaxTiles = 16384;   // tolik jich nese stav
    inline constexpr size_t kLevels = 3;
    inline constexpr size_t kMaxImages = 6;
    inline constexpr uint32_t kNoTile = 0xFFFFFFFFu;

    // Co se meni za behu; patri do stavu sveta, proto zadna halda.
    // Tolik kroku po zmene uz stary stav nekresli ani obraz s nejvetsim zpozdenim (MeshStreaming).
    inline constexpr uint8_t kSettledSteps = 10;

    struct View
    {
        std::array<uint8_t, kMaxTiles> shown{};   // 0 = hruby teren, jinak uroven site + 1
        std::array<uint8_t, kMaxTiles> settled{};   // kroku od posledni zmeny shown, nejvys kSettledSteps
        bool enabled = true;
        uint32_t shownCount = 0;
    };

    class Tiles
    {
    public:

        // Vadny popis = std::runtime_error. Soubory se tu nectou.
        void load(const Core::JsonValue& section, Host::SetupContext& context)
        {
            Assets::warnUnknownMembers(section, kSection, { "tile", "origin", "meshFolder", "levels", "imageFolder", "images", "blocks" });
            const auto pairOf = [&section](const char* name)
            {
                const Core::JsonValue value = section.required(name);
                std::vector<float> numbers;
                for (const Core::JsonValue& item : value.items())
                {
                    numbers.push_back(item.real());
                }
                if (numbers.size() != 2)
                {
                    throw value.error("maji tu byt dve cisla");
                }
                return std::pair(numbers[0], numbers[1]);
            };
            std::tie(m_width, m_depth) = pairOf("tile");
            std::tie(m_originX, m_originZ) = pairOf("origin");
            if (!(m_width > 1.0f && m_depth > 1.0f))
            {
                throw section.error("tile ma byt vetsi nez metr");
            }
            m_meshFolder = section.required("meshFolder").text();
            for (const Core::JsonValue& item : section.required("levels").items())
            {
                if (m_levelCount == kLevels)
                {
                    throw item.error("urovni smi byt nejvys " + std::to_string(kLevels));
                }
                m_levels[m_levelCount++] = readLimits(item);
            }
            m_imageFolder = section.required("imageFolder").text();
            for (const Core::JsonValue& item : section.required("images").items())
            {
                if (m_images.size() == kMaxImages)
                {
                    throw item.error("jakosti snimku smi byt nejvys " + std::to_string(kMaxImages));
                }
                m_images.push_back({ .folder = item.required("folder").text(), .limits = readLimits(item) });
            }
            if (m_levelCount == 0 || m_images.empty())
            {
                throw section.error("levels ani images nesmi byt prazdne");
            }
            Assets::TextureData gray;
            gray.width = 1;
            gray.height = 1;
            gray.pixels = { 0xFF606060u };
            const Assets::TextureHandle missing = context.resources.textureRegister(std::move(gray));
            for (const Core::JsonValue& item : section.required("blocks").items())
            {
                addTile(item, context.resources, missing);
            }
            Core::Log::info("Svet: %zu podrobnych dlazdic, nacitaji se za letu", m_tiles.size());
        }

        bool empty() const
        {
            return m_tiles.empty();
        }

        float tileWidth() const
        {
            return m_width;
        }

        float tileDepth() const
        {
            return m_depth;
        }

        // Dlazdice se severozapadnim rohem v (x, z); kNoTile = tam neni.
        uint32_t tileAt(float x, float z) const
        {
            const auto found = m_byCorner.find(cornerKey(x, z));
            return found == m_byCorner.end() ? kNoTile : found->second;
        }

        size_t count() const
        {
            return m_tiles.size();
        }

        // Posune roh na nejblizsi roh mrizky dlazdic.
        void alignToTiles(float& x, float& z) const
        {
            if (m_tiles.empty())
            {
                return;
            }
            const Tile& any = m_tiles.front();
            x = any.left + std::round((x - any.left) / m_width) * m_width;
            z = any.top + std::round((z - any.top) / m_depth) * m_depth;
        }

        // Prstence rekly, ze dlazdici maji cim nahradit, a v jakych vyskach teren je.
        void setHeights(uint32_t tile, float low, float high)
        {
            constexpr float kMargin = 150.0f;   // m, hruba sit se od presne lisi
            m_tiles[tile].low = low - kMargin;
            m_tiles[tile].high = high + kMargin;
            m_tiles[tile].replaceable = true;
        }

        size_t drawListCapacity() const
        {
            size_t most = 0;
            for (const Limits& limits : m_levels)
            {
                most += limits.most + spareOf(limits);
            }
            return m_tiles.empty() ? 0 : 1 + std::min(most, m_tiles.size());
        }

        // Krok logiky: co nacist, co pustit a co kreslit. distanceOf(nejnizsi
        // roh, nejvyssi roh) = jak daleko se kvadr zda kamere; canReplace(dlazdice) = hruby teren pod ni jde vynechat.
        //
        // Pousti se az to, co uz minuly (publikovany) stav nekreslil (Render::MeshStreaming).
        template <typename DistanceOf, typename CanReplace>
        void update(View& view, Render::MeshStreaming& meshes, Render::TextureStreaming& textures,
                    const DistanceOf& distanceOf, const CanReplace& canReplace) const
        {
            if (m_tiles.empty())
            {
                return;
            }
            thread_local std::vector<float> distances;
            thread_local std::vector<float> inReach;
            distances.resize(m_tiles.size());
            constexpr float kNever = 1e30f;
            for (size_t i = 0; i < m_tiles.size(); ++i)
            {
                const Tile& tile = m_tiles[i];
                distances[i] = view.enabled && tile.replaceable
                    ? distanceOf(Vec4(tile.left, tile.low, tile.top, 1.0f), Vec4(tile.left + m_width, tile.high, tile.top + m_depth, 1.0f))
                    : kNever;
            }

            std::array<Reach, kLevels> meshReach;
            for (size_t level = 0; level < m_levelCount; ++level)
            {
                meshReach[level] = reachOf(m_levels[level], distances, [&, level](uint32_t i)
                {
                    return m_tiles[i].meshes[level];
                }, inReach);
            }
            std::array<Reach, kMaxImages> imageReach;
            for (size_t quality = 0; quality < m_images.size(); ++quality)
            {
                imageReach[quality] = reachOf(m_images[quality].limits, distances, [&, quality](uint32_t i)
                {
                    return m_tiles[i].images[quality];
                }, inReach);
            }

            View next = view;
            next.shownCount = 0;
            for (uint32_t i = 0; i < m_tiles.size(); ++i)
            {
                next.shown[i] = canReplace(i) ? bestOf(i, distances[i], meshReach, imageReach[0], meshes, textures) : uint8_t(0);
                next.shownCount += next.shown[i] != 0 ? 1u : 0u;
                next.settled[i] = next.shown[i] != view.shown[i] ? uint8_t(0) : uint8_t(std::min<int>(view.settled[i] + 1, kSettledSteps));
            }

            for (size_t level = 0; level < m_levelCount; ++level)
            {
                keepNearest(m_levels[level], meshReach[level], distances, [&, level](uint32_t i)
                {
                    return m_tiles[i].meshes[level];
                }, [&, level](uint32_t i)
                {
                    const uint8_t own = uint8_t(level + 1);
                    return next.shown[i] != own && next.settled[i] == kSettledSteps;
                }, meshes, [&meshes](uint32_t, Assets::MeshHandle slot)
                {
                    return meshes.load(slot);
                });
            }
            for (size_t quality = 0; quality < m_images.size(); ++quality)
            {
                keepNearest(m_images[quality].limits, imageReach[quality], distances, [&, quality](uint32_t i)
                {
                    return m_tiles[i].images[quality];
                }, [&, quality](uint32_t i)
                {
                    // nejhorsi snimek nema cim se nahradit
                    return quality > 0 || (next.shown[i] == 0 && next.settled[i] == kSettledSteps);
                }, textures, [&, quality](uint32_t i, Assets::TextureHandle slot)
                {
                    return textures.load(slot, m_imageFolder + "/" + m_images[quality].folder + "/" + m_tiles[i].name + ".jpg");
                });
            }
            view = next;
        }

        void draw(Render::DrawList& out, const View& view, float bend) const
        {
            if (view.shownCount == 0)
            {
                return;
            }
            out.setVertexParams<VertexEarthCurvature>({ .bend = bend });
            for (size_t i = 0; i < m_tiles.size(); ++i)
            {
                if (view.shown[i] == 0)
                {
                    continue;
                }
                const Tile& tile = m_tiles[i];
                out.drawMesh(Mtx4::Identity(), Assets::MeshInstance{
                    .mesh = tile.meshes[view.shown[i] - 1u],
                    .localTransform = Mtx4::Translation(tile.left + m_width * 0.5f, 0.0f, tile.top + m_depth * 0.5f),
                    .color = Core::Color(255, 255, 255),
                    .material = tile.material,
                });
            }
        }

    private:

        struct Limits
        {
            float load = 0.0f;      // m
            float release = 0.0f;   // m
            uint32_t most = 0;
        };

        // kde se zrovna nacita a pousti
        struct Reach
        {
            float load = 0.0f;
            float release = 0.0f;
        };

        struct Image
        {
            std::string folder;
            Limits limits;
        };

        struct Tile
        {
            std::string name;
            float left = 0.0f;
            float top = 0.0f;
            float low = 0.0f;
            float high = 0.0f;
            bool replaceable = false;
            std::array<Assets::MeshHandle, kLevels> meshes{ Assets::MESH_HANDLE_INVALID, Assets::MESH_HANDLE_INVALID, Assets::MESH_HANDLE_INVALID };
            std::vector<Assets::TextureHandle> images;
            Assets::MaterialHandle material;
        };

        static Limits readLimits(const Core::JsonValue& item)
        {
            const Limits limits{
                .load = item.required("load").real(),
                .release = item.required("release").real(),
                .most = item.required("most").wholeIn(1, 1024),
            };
            if (limits.release < limits.load)
            {
                throw item.error("release nesmi byt bliz nez load, dlazdice by se porad nacitala a poustela");
            }
            return limits;
        }

        std::pair<int, int> cornerKey(float x, float z) const
        {
            return { int(std::lround(x / m_width * 4.0f)), int(std::lround(z / m_depth * 4.0f)) };
        }

        void addTile(const Core::JsonValue& item, Assets::ResourceManager& resources, Assets::TextureHandle missing)
        {
            std::vector<Core::JsonValue> parts;
            for (const Core::JsonValue& part : item.items())
            {
                parts.push_back(part);
            }
            if (parts.size() != 4 || m_tiles.size() == kMaxTiles)
            {
                throw item.error("dlazdice je [jmeno, x, z, [site]] a smi jich byt nejvys " + std::to_string(kMaxTiles));
            }
            Tile tile;
            tile.name = parts[0].text();
            tile.left = parts[1].real();
            tile.top = parts[2].real();
            const TileMesh::Area area{
                .left = tile.left - m_originX,
                .bottom = m_originZ - tile.top - m_depth,
                .width = m_width,
                .height = m_depth,
            };
            const Geometry::MeshBounds bounds{
                .min = Vec4(-m_width * 0.5f - 2.0f, kLowestGround, -m_depth * 0.5f - 2.0f, 1.0f),
                .max = Vec4(m_width * 0.5f + 2.0f, kHighestGround, m_depth * 0.5f + 2.0f, 1.0f),
                .bounded = true,
            };
            size_t level = 0;
            for (const Core::JsonValue& file : parts[3].items())
            {
                if (level == m_levelCount)
                {
                    throw file.error("dlazdice ma vic siti nez levels");
                }
                if (!file.text().empty())
                {
                    const std::string path = m_meshFolder + "/" + file.text();
                    tile.meshes[level] = resources.meshRegisterStreamed(bounds, [path, area]()
                    {
                        return TileMesh::read(path, area);
                    });
                }
                ++level;
            }
            Assets::TextureHandle best = missing;
            for (size_t i = 0; i < m_images.size(); ++i)
            {
                best = resources.textureRegisterStreamed(best);
                resources.textureSetDebugTint(best, tintOf(i));
                tile.images.push_back(best);
            }
            tile.material = resources.materialRegister({
                .shader = Assets::FragmentShaderId::TexturedLit,
                .texture = best,
                .vertexShader = &Assets::kVertexProgram<VertexEarthCurvature>,
            });
            m_byCorner[cornerKey(tile.left, tile.top)] = uint32_t(m_tiles.size());
            m_tiles.push_back(std::move(tile));
        }

        // cim lepsi snimek, tim zelenejsi (pohled na kvalitu textur)
        uint32_t tintOf(size_t quality) const
        {
            const uint32_t rest = uint32_t(224.0f - 184.0f * float(quality + 1) / float(m_images.size()));
            return 0xFF00FF00u | (rest << 16) | rest;
        }

        uint8_t bestOf(uint32_t index, float distance, const std::array<Reach, kLevels>& meshReach, const Reach& imageReach,
                       const Render::MeshStreaming& meshes, const Render::TextureStreaming& textures) const
        {
            const Tile& tile = m_tiles[index];
            if (!textures.isReady(tile.images[0]) || distance >= imageReach.release)
            {
                return 0;
            }
            for (size_t level = 0; level < m_levelCount; ++level)
            {
                const Assets::MeshHandle mesh = tile.meshes[level];
                if (mesh != Assets::MESH_HANDLE_INVALID && distance < meshReach[level].release && meshes.isReady(mesh))
                {
                    return uint8_t(level + 1);
                }
            }
            return 0;
        }

        // Odkud az ven misto pustit: v dosahu, a jen kdyz neni tolik blizsich, ze by se
        // nevesly (limits.most). S rezervou, aby se krajni dlazdice nestridaly.
        template <typename SlotOf>
        static Reach reachOf(const Limits& limits, const std::vector<float>& distances, const SlotOf& slotOf, std::vector<float>& inReach)
        {
            constexpr float kSpareDistance = 1.1f;
            inReach.clear();
            for (uint32_t i = 0; i < distances.size(); ++i)
            {
                if (distances[i] < limits.release && slotOf(i) != decltype(slotOf(i)){})
                {
                    inReach.push_back(distances[i]);
                }
            }
            if (inReach.size() <= limits.most)
            {
                return { limits.load, limits.release };
            }
            const auto last = inReach.begin() + limits.most;
            std::nth_element(inReach.begin(), last, inReach.end());
            return { std::min(limits.load, *last), std::min(limits.release, *last * kSpareDistance) };
        }

        // mayRelease(i) = obsah uz nikdo nekresli
        template <typename Streaming, typename SlotOf, typename MayRelease, typename Load>
        static void keepNearest(const Limits& limits, const Reach& reach, const std::vector<float>& distances, const SlotOf& slotOf,
                                const MayRelease& mayRelease, Streaming& streaming, const Load& load)
        {
            constexpr size_t kAtOnce = 32;   // vic jich za krok nacitat nezacne
            struct Candidate
            {
                float distance;
                uint32_t tile;
            };
            std::array<Candidate, kAtOnce> waiting;
            size_t waitingCount = 0;
            uint32_t active = 0;
            const auto nearer = [](const Candidate& a, const Candidate& b)
            {
                return a.distance < b.distance;
            };
            for (uint32_t i = 0; i < distances.size(); ++i)
            {
                const auto slot = slotOf(i);
                if (streaming.isLoadRequested(slot))
                {
                    const bool released = distances[i] >= reach.release && mayRelease(i) && streaming.release(slot);
                    active += released ? 0u : 1u;
                    continue;
                }
                if (distances[i] >= reach.load || slot == decltype(slot){})
                {
                    continue;
                }
                // halda s nejvzdalenejsim navrchu drzi jen ty nejblizsi
                const Candidate candidate{ distances[i], i };
                if (waitingCount == kAtOnce)
                {
                    if (candidate.distance >= waiting[0].distance)
                    {
                        continue;
                    }
                    std::pop_heap(waiting.begin(), waiting.end(), nearer);
                    --waitingCount;
                }
                waiting[waitingCount++] = candidate;
                std::push_heap(waiting.begin(), waiting.begin() + waitingCount, nearer);
            }
            std::sort(waiting.begin(), waiting.begin() + waitingCount, nearer);
            const uint32_t most = limits.most + spareOf(limits);
            for (size_t next = 0; next < waitingCount && active < most; ++next)
            {
                if (load(waiting[next].tile, slotOf(waiting[next].tile)))
                {
                    ++active;
                }
            }
        }

        // o kolik mist vic, nez se pusti krajni dlazdice
        static uint32_t spareOf(const Limits& limits)
        {
            return limits.most / 4 + 1;
        }

        static constexpr float kLowestGround = -100.0f;    // m n. m.
        static constexpr float kHighestGround = 2800.0f;

        float m_width = 1.0f;
        float m_depth = 1.0f;
        float m_originX = 0.0f;
        float m_originZ = 0.0f;
        std::string m_meshFolder;
        std::string m_imageFolder;
        std::array<Limits, kLevels> m_levels;
        size_t m_levelCount = 0;
        std::vector<Image> m_images;   // od nejhorsi
        std::vector<Tile> m_tiles;
        std::map<std::pair<int, int>, uint32_t> m_byCorner;
    };

}
