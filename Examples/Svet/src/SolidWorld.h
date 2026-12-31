#pragma once

// Co je ve svete pevne, kdyz se po nem chodi (backlog Funkce-62).
//
// Vlastni kolizni model svet zatim nema, bere se proto kresleny: jen nejblizsi
// uroven detailu a jen nepruhledne povrchy. Listim, travou, vodou a ohnem se
// projde.

#include <cstddef>
#include <vector>

#include "CollisionWorld.h"
#include "Material.h"
#include "MeshInstance.h"
#include "ResourceManager.h"

namespace SolidWorld
{

    namespace Assets = GLibpp::Assets;
    namespace Physics = GLibpp::Physics;

    inline bool isSolid(const Assets::Material& material)
    {
        const bool flows = material.motion.scrollU != 0.0f || material.motion.scrollV != 0.0f;
        const bool flickers = material.motion.frameRate != 0.0f;
        return !material.alphaTest && !material.blend && !flows && !flickers;
    }

    inline std::vector<Physics::CollisionTriangle> trianglesOf(const Assets::ResourceManager& resources,
        const std::vector<Assets::MeshInstance>& pieces)
    {
        std::vector<Physics::CollisionTriangle> triangles;
        for (const Assets::MeshInstance& piece : pieces)
        {
            const bool nearest = piece.visibleFrom <= 0.0f;
            if (nearest && isSolid(resources.materialGet(piece.material)))
            {
                Physics::appendTriangles(triangles, resources.meshGet(piece.mesh), piece.localTransform);
            }
        }
        return triangles;
    }

}
