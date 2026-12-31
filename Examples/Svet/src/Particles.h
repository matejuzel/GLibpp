#pragma once

#include "AssetLoader.h"
#include "DrawCommand.h"
#include "Json.h"
#include "MeshData.h"
#include "ResourceManager.h"
#include "SceneDescription.h"
#include "SceneReader.h"
#include "VertexParticles.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <span>
#include <string>
#include <vector>

// Mistni mlha, prach, trist vodopadu, kour a poletujici listi (backlog Funkce-61).
//
// Je to cast sceny (obvykle v castice.json, ktery scena vklada; pro Risen ho
// vyrobi tools/risen/risencastice.py):
//   "particles": { "<druh>": {
//       "texture", "count": castic v jednom zdroji 1..200, "lifetime": s,
//       "box": { "min", "max" }: kde castice vznikaji kolem zdroje, m,
//       "velocity": [x, y, z] m/s, "spread": nahodna rychlost, "rise": zrychleni nahoru,
//       "width": [od, do] m, "height": [od, do] m, "growth": kolikrat za zivot narostou,
//       "spin": rad/s, "color": [r, g, b], "opacity": 0..1,
//       "glows": sviti sam, "windDrift": unasi ho vitr,
//       "places": [ [x, y, z], ... ]: zdroje } }
// Zdroj smi byt i u objektu sceny: "emitter": { "kind": "<druh>", "offset": [x, y, z] }.
// Barva sviticiho druhu na denni dobe nezavisi (zare krystalu, kour nad lavou).
namespace Particles
{

    namespace Assets = GLibpp::Assets;
    namespace Core = GLibpp::Core;
    namespace Render = GLibpp::Render;

    // cast sceny a slozka objektu, ktere sem patri
    inline constexpr const char* kParticlesSection = "particles";
    inline constexpr const char* kEmitterComponent = "emitter";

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

        // Scena bez castic = nekresli se nic. Chyba v ni je vyjimka.
        void setup(const Assets::SceneDescription& scene, Assets::AssetLoader& assets, Assets::ResourceManager& resources)
        {
            if (const Assets::SceneSection* const particles = scene.section(kParticlesSection))
            {
                for (const Core::JsonMember& kind : particles->value.members())
                {
                    m_kinds.push_back(readKind(kind, assets, resources));
                }
                if (m_kinds.size() > kMostKinds)
                {
                    throw particles->value.error("druhu castic smi byt nejvys " + std::to_string(kMostKinds));
                }
            }
            for (const Assets::SceneObject& object : scene.objects)
            {
                for (const Assets::SceneSection& component : object.components)
                {
                    if (component.name == kEmitterComponent)
                    {
                        addEmitter(component.value, object.transform);
                    }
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

        void addEmitter(const Core::JsonValue& value, const Mtx4& objectPlace)
        {
            Assets::warnUnknownMembers(value, "emitter", { "kind", "offset" });
            const Core::JsonValue name = value.required("kind");
            const auto isWanted = [wanted = name.text()](const Kind& kind) { return kind.name == wanted; };
            const auto kind = std::find_if(m_kinds.begin(), m_kinds.end(), isWanted);
            if (kind == m_kinds.end())
            {
                throw name.error("takovy druh castic neni");
            }
            float offset[3] = {};
            if (const Core::JsonValue given = value.find("offset"))
            {
                given.reals(offset);
            }
            kind->places.push_back(objectPlace * Vec4(offset[0], offset[1], offset[2], 1.0f));
        }

        static float optionalReal(const Core::JsonValue& object, const char* name)
        {
            const Core::JsonValue value = object.find(name);
            return value ? value.real() : 0.0f;
        }

        static bool optionalFlag(const Core::JsonValue& object, const char* name)
        {
            const Core::JsonValue value = object.find(name);
            return value && value.flag();
        }

        static Kind readKind(const Core::JsonMember& member, Assets::AssetLoader& assets, Assets::ResourceManager& resources)
        {
            const Core::JsonValue& value = member.value;
            Assets::warnUnknownMembers(value, "castic", { "texture", "count", "lifetime", "box", "velocity", "spread",
                "rise", "width", "height", "growth", "spin", "color", "opacity", "glows", "windDrift", "places" });
            Kind kind;
            kind.name = member.name;
            const std::string texture = value.required("texture").text();
            const size_t count = value.required("count").wholeIn(1, 200);

            VertexParticles::Params& motion = kind.motion;
            motion.lifetime = value.required("lifetime").realIn(0.01f, 3600.0f);
            float box[6] = {};   // nejmensi a nejvetsi roh
            const Core::JsonValue corners = value.required("box");
            corners.required("min").reals(std::span(box).first<3>());
            corners.required("max").reals(std::span(box).last<3>());
            float velocity[3] = {};
            value.required("velocity").reals(velocity);
            motion.velocityX = velocity[0];
            motion.velocityY = velocity[1];
            motion.velocityZ = velocity[2];
            motion.spread = optionalReal(value, "spread");
            motion.rise = optionalReal(value, "rise");
            motion.growth = value.required("growth").real();
            motion.spin = optionalReal(value, "spin");
            float width[2] = {};
            float height[2] = {};
            value.required("width").reals(width);
            value.required("height").reals(height);
            float tint[4] = {};   // barva a kryti
            value.required("color").reals(std::span(tint).first<3>());
            tint[3] = value.required("opacity").realIn(0.0f, 1.0f);
            kind.glows = optionalFlag(value, "glows");
            kind.drifts = optionalFlag(value, "windDrift");
            if (const Core::JsonValue places = value.find("places"))
            {
                for (const Core::JsonValue place : places.items())
                {
                    float at[3] = {};
                    place.reals(at);
                    kind.places.push_back(Vec4(at[0], at[1], at[2], 1.0f));
                }
            }
            motion.reach = kReach;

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
