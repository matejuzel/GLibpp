#include "CollisionWorld.h"

#include "Contract.h"
#include "Log.h"
#include "TriangleGeometry.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>

namespace GLibpp::Physics
{

    void appendTriangles(std::vector<CollisionTriangle>& out, const Geometry::MeshData& mesh, const Mtx4& transform)
    {
        if (!mesh.isValid())
        {
            Core::Log::error("kolize: neplatny mesh se do sveta neprida");
            GLIBPP_CONTRACT_ASSERT(false, "kolize: neplatny mesh");
            return;
        }
        std::vector<Vec4> placed;
        placed.reserve(mesh.positions.size());
        for (const Vec4& position : mesh.positions)
        {
            placed.push_back(transform * position);
        }
        // bez reserve: vola se pro tisice kusu a presna velikost by pole pokazde kopirovala
        for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
        {
            out.push_back({
                .a = placed[mesh.indices[i]],
                .b = placed[mesh.indices[i + 1]],
                .c = placed[mesh.indices[i + 2]],
            });
        }
    }

    float distanceToNearest(const CollisionWorld& world, const Vec4& point, float maxDistance) noexcept
    {
        const bool validDistance = std::isfinite(maxDistance) && maxDistance >= 0.0f;
        if (!validDistance || !detail::isFinite(point))
        {
            static std::atomic<bool> reported{ false };   // vola se kazdy snimek
            if (!reported.exchange(true))
            {
                Core::Log::error("kolize: neplatny bod nebo nejvetsi vzdalenost, plati vzdalenost 0");
            }
            GLIBPP_CONTRACT_ASSERT(false, "distanceToNearest: neplatny vstup");
            return 0.0f;
        }
        const Vec4 center(point.x, point.y, point.z, 1.0f);
        const Vec4 reach(maxDistance, maxDistance, maxDistance, 0.0f);
        float nearest = maxDistance;
        world.visitNear({ .min = center - reach, .max = center + reach }, [&](const CollisionTriangle& triangle)
        {
            const Vec4 away = center - detail::closestOnTriangle(center, triangle);
            nearest = std::min(nearest, detail::lengthOf(away));
        });
        return nearest;
    }

    CollisionWorld::CollisionWorld(const std::vector<CollisionTriangle>& triangles)
    {
        m_triangles.reserve(triangles.size());
        for (const CollisionTriangle& triangle : triangles)
        {
            const Vec4 normal = Vec4::cross(triangle.b - triangle.a, triangle.c - triangle.a);
            const float doubleArea = std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
            // nekonecny roh da nekonecnou nebo neplatnou plochu
            if (!std::isfinite(doubleArea) || !(doubleArea > 0.0f))
            {
                continue;
            }
            m_triangles.push_back({ {
                { triangle.a.x, triangle.a.y, triangle.a.z },
                { triangle.b.x, triangle.b.y, triangle.b.z },
                { triangle.c.x, triangle.c.y, triangle.c.z },
            } });
        }
        m_triangles.shrink_to_fit();
        if (!m_triangles.empty())
        {
            build(0, uint32_t(m_triangles.size()));
            m_nodes.shrink_to_fit();
        }
    }

    bool CollisionWorld::touches(const PackedTriangle& triangle, const CollisionBox& box) noexcept
    {
        const float boxMin[3] = { box.min.x, box.min.y, box.min.z };
        const float boxMax[3] = { box.max.x, box.max.y, box.max.z };
        for (int axis = 0; axis < 3; ++axis)
        {
            const float a = triangle.corners[0][axis];
            const float b = triangle.corners[1][axis];
            const float c = triangle.corners[2][axis];
            if (std::min({ a, b, c }) > boxMax[axis] || std::max({ a, b, c }) < boxMin[axis])
            {
                return false;
            }
        }
        return true;
    }

    CollisionTriangle CollisionWorld::unpacked(const PackedTriangle& triangle) noexcept
    {
        const auto corner = [&](int i)
        {
            return Vec4(triangle.corners[i][0], triangle.corners[i][1], triangle.corners[i][2], 1.0f);
        };
        return { corner(0), corner(1), corner(2) };
    }

    uint32_t CollisionWorld::build(uint32_t first, uint32_t count)
    {
        const uint32_t index = uint32_t(m_nodes.size());
        Node node{};
        for (int axis = 0; axis < 3; ++axis)
        {
            node.min[axis] = std::numeric_limits<float>::max();
            node.max[axis] = std::numeric_limits<float>::lowest();
            for (uint32_t i = first; i < first + count; ++i)
            {
                for (const float(&corner)[3] : m_triangles[i].corners)
                {
                    node.min[axis] = std::min(node.min[axis], corner[axis]);
                    node.max[axis] = std::max(node.max[axis], corner[axis]);
                }
            }
        }
        node.first = first;
        node.count = count;
        m_nodes.push_back(node);
        if (count <= kLeafSize)
        {
            return index;
        }

        // rozdelit na pul podle stredu v nejdelsi ose
        int longest = 0;
        for (int axis = 1; axis < 3; ++axis)
        {
            if (node.max[axis] - node.min[axis] > node.max[longest] - node.min[longest])
            {
                longest = axis;
            }
        }
        const auto center = [longest](const PackedTriangle& triangle)
        {
            return triangle.corners[0][longest] + triangle.corners[1][longest] + triangle.corners[2][longest];
        };
        const uint32_t half = count / 2;
        const auto begin = m_triangles.begin() + first;
        const auto isBefore = [&center](const PackedTriangle& left, const PackedTriangle& right)
        {
            return center(left) < center(right);
        };
        std::nth_element(begin, begin + half, begin + count, isBefore);
        build(first, half);   // potomek hned za timto uzlem
        const uint32_t right = build(first + half, count - half);
        m_nodes[index].first = right;
        m_nodes[index].count = 0;
        return index;
    }

}
