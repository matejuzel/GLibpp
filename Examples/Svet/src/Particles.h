#pragma once

#include "AssetLoader.h"
#include "DrawCommand.h"
#include "MeshData.h"
#include "ResourceManager.h"
#include "VertexParticles.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

// Mistni mlha, prach, trist vodopadu, kour a poletujici listi (backlog Funkce-61).
//
// Popis je v souboru castice.txt vedle scena.txt, pripravi ho
// tools/risen/risencastice.py:
//   druh <jmeno> <textura> <castic> <zivot s> <krabice: 6 cisel, m> <rychlost: 3, m/s>
//        <nahodna rychlost> <zrychleni nahoru> <sirka od do, m> <vyska od do, m>
//        <rust> <otaceni rad/s> <r g b kryti> <sviti 0|1>
//   misto <x> <y> <z>       zdroj posledniho druhu
// Barva sviticiho druhu na denni dobe nezavisi (zare krystalu, kour nad lavou).
namespace Particles
{

    namespace Assets = GLibpp::Assets;
    namespace Render = GLibpp::Render;

    struct Kind
    {
        std::string name;
        VertexParticles::Params motion;
        Assets::MeshInstance mesh;
        float radius = 0.0f;       // jak daleko od zdroje castice doletne, m
        bool glows = false;
        bool drifts = false;       // unasi ho vitr
        std::vector<Vec4> places;
    };

    class System
    {
    public:

        static constexpr size_t kMostPlaces = 96;    // tolik nejblizsich zdroju se kresli
        static constexpr float kReach = 110.0f;      // m
        static constexpr size_t kMostKinds = 40;

        // Kolik prikazu nejvys prida draw.
        static constexpr size_t kCommands = kMostPlaces + 2 * kMostKinds;

        // Soubor nemusi byt; pak se nekresli nic. Chyba v nem je vyjimka.
        void setup(const std::filesystem::path& path, Assets::AssetLoader& assets, Assets::ResourceManager& resources)
        {
            std::ifstream file(path);
            std::string line;
            for (int number = 1; std::getline(file, line); ++number)
            {
                std::istringstream in(line);
                std::string keyword;
                in >> keyword;
                if (keyword == "druh")
                {
                    m_kinds.push_back(readKind(in, assets, resources));
                }
                else if (keyword == "misto" && !m_kinds.empty())
                {
                    Vec4 place(0.0f, 0.0f, 0.0f, 1.0f);
                    in >> place.x >> place.y >> place.z;
                    m_kinds.back().places.push_back(place);
                }
                if (in.fail() || m_kinds.size() > kMostKinds)
                {
                    throw std::runtime_error("castice.txt: chyba na radku " + std::to_string(number));
                }
            }
        }

        // Po svete, pred destem. light = barva mlhy v teto denni dobe, wind 0..1;
        // meni svetlo seznamu. strength 0 = nic.
        void draw(Render::DrawList& out, const Vec4& eye, const Vec4& ahead, double seconds, float wind,
            const Render::LightColor& light, float strength) const
        {
            if (strength <= 0.0f)
            {
                return;
            }
            const float nearest = reachOfNearest(eye, ahead);
            for (const Kind& kind : m_kinds)
            {
                bool prepared = false;
                for (const Vec4& place : kind.places)
                {
                    const float distance = distanceAhead(kind, place, eye, ahead);
                    if (distance > nearest)
                    {
                        continue;
                    }
                    if (!prepared)
                    {
                        prepareKind(out, kind, seconds, wind, light);
                        prepared = true;
                    }
                    out.drawMesh(Mtx4::Translation(place.x, place.y, place.z), kind.mesh);
                }
            }
        }

    private:

        static Kind readKind(std::istringstream& in, Assets::AssetLoader& assets, Assets::ResourceManager& resources)
        {
            Kind kind;
            std::string texture;
            size_t count = 0;
            float box[6] = {};
            float width[2] = {};
            float height[2] = {};
            float tint[4] = {};
            VertexParticles::Params& motion = kind.motion;
            in >> kind.name >> texture >> count >> motion.lifetime;
            for (float& value : box)
            {
                in >> value;
            }
            in >> motion.velocityX >> motion.velocityY >> motion.velocityZ >> motion.spread >> motion.rise;
            in >> width[0] >> width[1] >> height[0] >> height[1] >> motion.growth >> motion.spin;
            for (float& value : tint)
            {
                in >> value;
            }
            in >> kind.glows;
            if (in.fail() || count == 0 || count > 200 || !(motion.lifetime > 0.0f))
            {
                throw std::runtime_error("castice.txt: neplatny druh " + kind.name);
            }
            motion.reach = kReach;
            kind.drifts = kind.name.find("Winddrift") != std::string::npos || kind.name.find("Pollon") != std::string::npos;

            const float speed = std::fabs(motion.velocityX) + std::fabs(motion.velocityY) + std::fabs(motion.velocityZ) + motion.spread;
            kind.radius = std::max(box[3], box[5]) + width[1] + speed * motion.lifetime;

            MeshData mesh = particles(count, box, width, height, tint);
            kind.mesh.mesh = resources.meshRegister(std::move(mesh));
            kind.mesh.material = resources.materialRegister({
                .shader = Assets::FragmentShaderId::TexturedLitColored,
                .texture = assets.texture(texture),
                .blend = true,
                .softDistance = std::clamp(height[1] * 0.4f, 0.05f, 2.5f),
                .vertexShader = &Assets::kVertexProgram<VertexParticles>,
            });
            return kind;
        }

        using MeshData = GLibpp::Geometry::MeshData;
        // obdelniky vsech castic; vzdy tataz, at beh vypada pokazde stejne
        static MeshData particles(size_t count, const float (&box)[6], const float (&width)[2],
            const float (&height)[2], const float (&tint)[4])
        {
            std::mt19937 random(17u);
            const auto between = [&](float low, float high)
            {
                return low + (high - low) * float(random() >> 8) / 16777216.0f;
            };
            const auto level = [](float value)
            {
                return uint32_t(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
            };
            const uint32_t color = level(tint[3]) << 24 | level(tint[0]) << 16 | level(tint[1]) << 8 | level(tint[2]);

            MeshData mesh;
            mesh.customCount = 4;
            for (size_t i = 0; i < count; ++i)
            {
                const Vec4 start(between(box[0], box[3]), between(box[1], box[4]), between(box[2], box[5]), 1.0f);
                const float size = between(0.0f, 1.0f);
                const float halfWidth = 0.5f * (width[0] + (width[1] - width[0]) * size);
                const float halfHeight = 0.5f * (height[0] + (height[1] - height[0]) * size);
                const float phase = (float(i) + between(0.0f, 1.0f)) / float(count);
                const float seed = between(0.0f, 1.0f);
                const uint32_t first = uint32_t(mesh.positions.size());
                constexpr float kCorners[4][2] = { { -1.0f, -1.0f }, { 1.0f, -1.0f }, { 1.0f, 1.0f }, { -1.0f, 1.0f } };
                for (const auto& corner : kCorners)
                {
                    mesh.positions.push_back(start);
                    mesh.uvs.push_back(0.5f + 0.5f * corner[0]);
                    mesh.uvs.push_back(0.5f - 0.5f * corner[1]);
                    mesh.colors.push_back(color);
                    mesh.custom.insert(mesh.custom.end(), { corner[0] * halfWidth, corner[1] * halfHeight, phase, seed });
                }
                for (const uint32_t offset : { 0u, 1u, 2u, 2u, 3u, 0u })
                {
                    mesh.indices.push_back(first + offset);
                }
            }
            return mesh;
        }

        // Vzdalenost zdroje od kamery; cely za zady nebo za dohledem = nekonecno.
        static float distanceAhead(const Kind& kind, const Vec4& place, const Vec4& eye, const Vec4& ahead)
        {
            const float x = place.x - eye.x;
            const float y = place.y - eye.y;
            const float z = place.z - eye.z;
            const float distance = std::sqrt(x * x + y * y + z * z);
            const float along = x * ahead.x + y * ahead.y + z * ahead.z;
            if (along < -kind.radius || distance > kReach + kind.radius)
            {
                return HUGE_VALF;
            }
            return distance;
        }

        // Do jake vzdalenosti se vejde kMostPlaces zdroju.
        float reachOfNearest(const Vec4& eye, const Vec4& ahead) const
        {
            float distances[kMostPlaces];
            size_t used = 0;
            for (const Kind& kind : m_kinds)
            {
                for (const Vec4& place : kind.places)
                {
                    const float distance = distanceAhead(kind, place, eye, ahead);
                    if (distance == HUGE_VALF)
                    {
                        continue;
                    }
                    if (used < kMostPlaces)
                    {
                        distances[used++] = distance;
                        std::push_heap(distances, distances + used);
                    }
                    else if (distance < distances[0])
                    {
                        std::pop_heap(distances, distances + used);
                        distances[used - 1] = distance;
                        std::push_heap(distances, distances + used);
                    }
                }
            }
            // nejvzdalenejsi se pri plnem poctu vynecha: stejne vzdalene by seznam pretekly
            return used < kMostPlaces ? kReach * 4.0f : std::nextafter(distances[0], 0.0f);
        }

        static void prepareKind(Render::DrawList& out, const Kind& kind, double seconds, float wind, const Render::LightColor& light)
        {
            VertexParticles::Params motion = kind.motion;
            motion.turn = static_cast<float>(std::fmod(seconds / double(motion.lifetime), 1.0));
            if (kind.drifts)
            {
                // smer jako VertexWind
                motion.velocityX += 0.8f * 2.5f * wind;
                motion.velocityZ += 0.6f * 2.5f * wind;
            }
            out.setVertexParams<VertexParticles>(motion);
            const Render::LightColor own{ 1.0f, 1.0f, 1.0f };
            out.setLight(Vec4(0.0f, 1.0f, 0.0f, 0.0f), Render::LightColor{}, kind.glows ? own : light);
        }

        std::vector<Kind> m_kinds;
    };

}
