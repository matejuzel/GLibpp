#pragma once

// Co je ve svete pevne, kdyz se po nem chodi (backlog Funkce-62).
//
// Scena smi mit vlastni kolizni model (Funkce-65), treba prevzaty ze hry:
//
//   "collision": [ { "mesh": "kolize_0.glmesh", "places": [ [ 12 cisel ], ... ] }, ... ]
//
// places = matice 3x4 po radcich, kazda jednou postavi sit do sveta. Nic z toho
// se nekresli. Scena bez "collision" koliduje s tim, co se kresli: jen nejblizsi
// uroven detailu a jen nepruhledne povrchy. Listim, travou, vodou a ohnem se
// projde.

#include <array>
#include <cstddef>
#include <vector>

#include "AssetLoader.h"
#include "CollisionWorld.h"
#include "Color.h"
#include "Json.h"
#include "Material.h"
#include "MeshInstance.h"
#include "Mtx4.h"
#include "ResourceManager.h"

namespace SolidWorld
{

    namespace Assets = GLibpp::Assets;
    namespace Core = GLibpp::Core;
    namespace Physics = GLibpp::Physics;

    inline constexpr const char* kCollisionSection = "collision";

    inline bool isSolid(const Assets::Material& material)
    {
        const bool flows = material.motion.scrollU != 0.0f || material.motion.scrollV != 0.0f;
        const bool flickers = material.motion.frameRate != 0.0f;
        return !material.alphaTest && !material.blend && !flows && !flickers;
    }

    // Odstin podle modelu, at jdou sousedni kusy rozeznat.
    inline Core::Color tintOf(Assets::MeshHandle mesh)
    {
        static constexpr std::array<Core::Color, 6> kTints{
            Core::Color(176, 168, 150),
            Core::Color(140, 168, 186),
            Core::Color(190, 146, 120),
            Core::Color(146, 180, 138),
            Core::Color(180, 150, 186),
            Core::Color(200, 184, 116),
        };
        return kTints[mesh.index % kTints.size()];
    }

    inline Mtx4 placeOf(const Core::JsonValue& value)
    {
        float m[12];
        value.reals(m);
        return Mtx4(
            m[0], m[1], m[2], m[3],
            m[4], m[5], m[6], m[7],
            m[8], m[9], m[10], m[11],
            0.0f, 0.0f, 0.0f, 1.0f);
    }

    // Kolizni model ze sceny, ve stejnem tvaru jako solidPiecesOf.
    inline std::vector<Assets::MeshInstance> collisionPiecesOf(const Core::JsonValue& section, Assets::AssetLoader& assets,
        Core::TaskSystem& tasks)
    {
        std::vector<std::string> meshes;
        for (const Core::JsonValue& item : section.items())
        {
            meshes.emplace_back(item.required("mesh").text());
        }
        assets.prepare(meshes, {}, tasks);

        std::vector<Assets::MeshInstance> solid;
        for (const Core::JsonValue& item : section.items())
        {
            const Assets::MeshHandle mesh = assets.mesh(item.required("mesh").text());
            for (const Core::JsonValue& place : item.required("places").items())
            {
                solid.push_back({
                    .mesh = mesh,
                    .localTransform = placeOf(place),
                    .color = tintOf(mesh),
                });
            }
        }
        return solid;
    }

    // Kusy, do kterych se narazi, pripravene i k nakresleni (prikaz "set
    // display collision"): bez textury a z kazde vzdalenosti, protoze kolize
    // urovne detailu nemaji. Z tehoz seznamu se berou trojuhelniky kolizi,
    // takze je videt presne to, do ceho se narazi.
    inline std::vector<Assets::MeshInstance> solidPiecesOf(const Assets::ResourceManager& resources,
        const std::vector<Assets::MeshInstance>& pieces)
    {
        std::vector<Assets::MeshInstance> solid;
        for (const Assets::MeshInstance& piece : pieces)
        {
            const bool nearest = piece.visibleFrom <= 0.0f;
            if (nearest && isSolid(resources.materialGet(piece.material)))
            {
                solid.push_back({
                    .mesh = piece.mesh,
                    .localTransform = piece.localTransform,
                    .color = tintOf(piece.mesh),
                });
            }
        }
        return solid;
    }

    inline std::vector<Physics::CollisionTriangle> trianglesOf(const Assets::ResourceManager& resources,
        const std::vector<Assets::MeshInstance>& solidPieces)
    {
        std::vector<Physics::CollisionTriangle> triangles;
        for (const Assets::MeshInstance& piece : solidPieces)
        {
            Physics::appendTriangles(triangles, resources.meshGet(piece.mesh), piece.localTransform);
        }
        return triangles;
    }

}
