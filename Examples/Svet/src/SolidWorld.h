#pragma once

// Co je ve svete pevne, kdyz se po nem chodi (backlog Funkce-62).
//
// Vlastni kolizni model svet zatim nema, bere se proto kresleny: jen nejblizsi
// uroven detailu a jen nepruhledne povrchy. Listim, travou, vodou a ohnem se
// projde.

#include <array>
#include <cstddef>
#include <vector>

#include "CollisionWorld.h"
#include "Color.h"
#include "Material.h"
#include "MeshInstance.h"
#include "ResourceManager.h"

namespace SolidWorld
{

    namespace Assets = GLibpp::Assets;
    namespace Core = GLibpp::Core;
    namespace Physics = GLibpp::Physics;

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
