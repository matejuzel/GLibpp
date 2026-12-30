#pragma once

#include "MeshData.h"
#include <unordered_map>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace GLibpp::Geometry
{

// Upravy hotoveho meshe na miste. Jen pri priprave assetu (alokuje).
class MeshModifier
{

public:
    // Rozdeli kazdy trojuhelnik na ctyri pres stredy jeho hran: pocet
    // trojuhelniku x4, kazda hrana dostane jeden novy vrchol (sdileny se
    // sousednim trojuhelnikem). Orientace se zachova. Nove vrcholy lezi na
    // hranach - na kouli je posune az volajici (CreateIcosphere).
    // UV NEDOPOCITAVA: mesh s UV ma po rozdeleni uvs kratsi, nez je
    // vrcholu (neni platny, MeshData::isValid) - pouzivat jen na meshe
    // bez UV. Totez plati pro normaly (SmoothNormals az po rozdeleni),
    // barvy a vlastni hodnoty.
    // Prazdny mesh necha beze zmeny.
    static void Subdivide(MeshData& msh)
    {

        if (msh.indices.empty() || msh.positions.empty())
        {
            return;
        }

        MidpointCache midpointCache;
        midpointCache.reserve(msh.indices.size());

        std::vector<uint32_t> newIndices;
        newIndices.reserve(msh.indices.size() * 4);

        for (size_t i = 0; i < msh.indices.size(); i += 3)
        {
            const uint32_t a = msh.indices[i];
            const uint32_t b = msh.indices[i + 1];
            const uint32_t c = msh.indices[i + 2];

            const uint32_t ab = midpoint(msh, midpointCache, a, b);
            const uint32_t bc = midpoint(msh, midpointCache, b, c);
            const uint32_t ca = midpoint(msh, midpointCache, c, a);

            newIndices.insert(newIndices.end(), {
                a, ab, ca,
                b, bc, ab,
                c, ca, bc,
                ab, bc, ca,
            });
        }

        msh.indices.swap(newIndices);
    }


    // Spocita normaly vrcholu pro hladke osvetleni (MeshData::normals; drive
    // spocitane nahradi). Normala rohu trojuhelniku je prumer normal ploch,
    // ktere se v tom bode potkavaji a sviraji s jeho plochou nejvys
    // creaseDegrees - vazeny uhlem rohu, takze nezalezi na tom, jak jsou plochy
    // rozdelene na trojuhelniky. Hrana ostrejsi nez creaseDegrees zustane ostra.
    //
    // Kde maji trojuhelniky v jednom vrcholu ruzne normaly (hrana podstavy
    // valce), vrchol se zdvoji: nove vrcholy pribudou na konec i s UV, barvou a vlastnimi hodnotami a indexy
    // se prepisi; puvodni vrcholy i poradi trojuhelniku zustanou. Body blizsi
    // nez 1e-5 rozmeru meshe se berou jako jeden (sev koule), ale neslucuji se.
    // Vrchol, ktery nepatri zadnemu trojuhelniku s plochou, ma normalu nulovou.
    // Mesh musi byt platny (MeshData::isValid) a mit konecne souradnice.
    static void SmoothNormals(MeshData& msh, float creaseDegrees = 40.0f)
    {
        const std::vector<uint32_t> group = groupByPosition(msh.positions);
        const Corners corners = measureCorners(msh, group);
        const float minCosine = std::cos(creaseDegrees * 3.14159265f / 180.0f) - 1e-4f;

        VertexNormals normals(msh);
        for (size_t corner = 0; corner < msh.indices.size(); ++corner)
        {
            const Direction own = corners.faceNormal[corner / 3];
            if (dot(own, own) == 0.0f)
            {
                continue;
            }

            Direction sum;
            for (const uint32_t other : corners.atPoint[group[msh.indices[corner]]])
            {
                const Direction& n = corners.faceNormal[other / 3];
                if (dot(own, n) < minCosine)
                {
                    continue;
                }
                sum.x += n.x * corners.angle[other];
                sum.y += n.y * corners.angle[other];
                sum.z += n.z * corners.angle[other];
            }
            msh.indices[corner] = normals.vertexWith(normalized(sum), msh.indices[corner]);
        }
    }

private:

    using MidpointCache = std::unordered_map<uint64_t, uint32_t>;   // hrana -> jeji novy vrchol

    // Vrchol uprostred hrany; poprve ho do meshe prida.
    static uint32_t midpoint(MeshData& msh, MidpointCache& cache, uint32_t from, uint32_t to)
    {
        const uint64_t lower = std::min(from, to);
        const uint64_t edgeKey = lower << 32 | std::max(from, to);
        const auto found = cache.find(edgeKey);
        if (found != cache.end())
        {
            return found->second;
        }

        const Vec4 a = msh.positions[from];
        const Vec4 b = msh.positions[to];
        const uint32_t added = static_cast<uint32_t>(msh.positions.size());
        msh.positions.emplace_back((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f, 1.0f);
        cache[edgeKey] = added;
        return added;
    }

    struct Direction
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
    };

    static float dot(const Direction& a, const Direction& b)
    {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }

    static Direction cross(const Direction& a, const Direction& b)
    {
        return Direction{
            .x = a.y * b.z - a.z * b.y,
            .y = a.z * b.x - a.x * b.z,
            .z = a.x * b.y - a.y * b.x,
        };
    }

    // nulovy smer zustane nulovy
    static Direction normalized(const Direction& a)
    {
        const float length = std::sqrt(dot(a, a));
        if (!(length > 0.0f))
        {
            return Direction{};
        }
        return Direction{
            .x = a.x / length,
            .y = a.y / length,
            .z = a.z / length,
        };
    }

    static Direction directionBetween(const Vec4& from, const Vec4& to)
    {
        return normalized(Direction{
            .x = to.x - from.x,
            .y = to.y - from.y,
            .z = to.z - from.z,
        });
    }

    // Rohy trojuhelniku; roh ma tentyz index jako jeho zaznam v msh.indices.
    struct Corners
    {
        std::vector<Direction> faceNormal;            // na trojuhelnik, nulova = nema plochu
        std::vector<float> angle;                     // na roh, rad
        std::vector<std::vector<uint32_t>> atPoint;   // rohy, ktere se potkavaji v bode (skupine vrcholu)
    };

    static Corners measureCorners(const MeshData& msh, const std::vector<uint32_t>& group)
    {
        const size_t cornerCount = msh.indices.size();
        Corners corners;
        corners.faceNormal.resize(cornerCount / 3);
        corners.angle.assign(cornerCount, 0.0f);
        corners.atPoint.resize(msh.positions.size());
        for (size_t corner = 0; corner < cornerCount; ++corner)
        {
            const size_t face = corner / 3;
            const size_t first = face * 3;
            const uint32_t vertex = msh.indices[corner];
            const uint32_t nextVertex = msh.indices[first + (corner + 1) % 3];
            const uint32_t previousVertex = msh.indices[first + (corner + 2) % 3];
            const Direction toNext = directionBetween(msh.positions[vertex], msh.positions[nextVertex]);
            const Direction toPrevious = directionBetween(msh.positions[vertex], msh.positions[previousVertex]);
            const Direction normal = normalized(cross(toNext, toPrevious));
            if (dot(normal, normal) == 0.0f)
            {
                continue;   // bez plochy - o smeru nerozhoduje
            }
            corners.faceNormal[face] = normal;
            corners.angle[corner] = std::acos(std::clamp(dot(toNext, toPrevious), -1.0f, 1.0f));
            corners.atPoint[group[vertex]].push_back(static_cast<uint32_t>(corner));
        }
        return corners;
    }

    // Zapisuje normaly do msh.normals a zdvojuje vrcholy, ktere potrebuji vic
    // ruznych.
    class VertexNormals
    {

    public:

        explicit VertexNormals(MeshData& msh)
            : m_msh(msh)
            , m_hasUVs(!msh.uvs.empty())
            , m_nextCopy(msh.positions.size(), kNone)
            , m_used(msh.positions.size(), false)
        {
            m_msh.normals.assign(msh.positions.size() * 3, 0.0f);
        }

        // vrchol s touto normalou: puvodni, jeho drivejsi kopie, nebo nova
        uint32_t vertexWith(const Direction& normal, uint32_t original)
        {
            uint32_t vertex = original;
            while (m_used[vertex] && !hasNormal(vertex, normal))
            {
                if (m_nextCopy[vertex] == kNone)
                {
                    const uint32_t copy = addCopy(vertex);   // m_nextCopy se pri tom muze zvetsit
                    m_nextCopy[vertex] = copy;
                }
                vertex = m_nextCopy[vertex];
            }
            if (!m_used[vertex])
            {
                m_used[vertex] = true;
                float* const target = m_msh.normals.data() + size_t(vertex) * 3;
                target[0] = normal.x;
                target[1] = normal.y;
                target[2] = normal.z;
            }
            return vertex;
        }

    private:

        static constexpr uint32_t kNone = 0xFFFFFFFFu;

        bool hasNormal(uint32_t vertex, const Direction& normal) const
        {
            const float* const have = m_msh.normals.data() + size_t(vertex) * 3;
            const float differenceX = std::fabs(have[0] - normal.x);
            const float differenceY = std::fabs(have[1] - normal.y);
            const float differenceZ = std::fabs(have[2] - normal.z);
            return differenceX + differenceY + differenceZ < 1e-3f;
        }

        uint32_t addCopy(uint32_t vertex)
        {
            const uint32_t copy = static_cast<uint32_t>(m_msh.positions.size());
            const Vec4 position = m_msh.positions[vertex];
            m_msh.positions.push_back(position);
            if (m_hasUVs)
            {
                const float u = m_msh.uvs[size_t(vertex) * 2];
                const float v = m_msh.uvs[size_t(vertex) * 2 + 1];
                m_msh.uvs.insert(m_msh.uvs.end(), { u, v });
            }
            if (!m_msh.colors.empty())
            {
                const uint32_t color = m_msh.colors[vertex];
                m_msh.colors.push_back(color);
            }
            for (uint32_t c = 0; c < m_msh.customCount; ++c)
            {
                const float value = m_msh.custom[size_t(vertex) * m_msh.customCount + c];
                m_msh.custom.push_back(value);
            }
            m_msh.normals.insert(m_msh.normals.end(), 3, 0.0f);
            m_nextCopy.push_back(kNone);
            m_used.push_back(false);
            return copy;
        }

        MeshData& m_msh;
        bool m_hasUVs;
        std::vector<uint32_t> m_nextCopy;   // retez kopii tehoz vrcholu
        std::vector<bool> m_used;           // vrchol uz ma normalu
    };

    // Pro kazdy vrchol index prvniho vrcholu, ktery lezi v tomtez bode (s
    // toleranci 1e-5 nejvetsiho rozmeru). Vrcholy jsou v mrizce s bunkou
    // 4x vetsi, nez je tolerance; bod u hranice bunky se hleda i v sousedni.
    static std::vector<uint32_t> groupByPosition(const std::vector<Vec4>& positions)
    {
        std::vector<uint32_t> group(positions.size());
        if (positions.empty())
        {
            return group;
        }

        Vec4 lowest = positions[0];
        Vec4 highest = positions[0];
        for (const Vec4& p : positions)
        {
            lowest.x = std::min(lowest.x, p.x);
            lowest.y = std::min(lowest.y, p.y);
            lowest.z = std::min(lowest.z, p.z);
            highest.x = std::max(highest.x, p.x);
            highest.y = std::max(highest.y, p.y);
            highest.z = std::max(highest.z, p.z);
        }
        const float sizeX = highest.x - lowest.x;
        const float sizeY = highest.y - lowest.y;
        const float sizeZ = highest.z - lowest.z;
        const float tolerance = std::max({ sizeX, sizeY, sizeZ, 1e-20f }) * 1e-5f;
        const float cellSize = 4.0f * tolerance;

        CellGrid cells;
        cells.reserve(positions.size());
        for (uint32_t i = 0; i < positions.size(); ++i)
        {
            const float relative[3] = {
                positions[i].x - lowest.x,
                positions[i].y - lowest.y,
                positions[i].z - lowest.z,
            };
            const uint32_t found = findAtSamePoint(positions, cells, i, relative, tolerance);
            group[i] = found;
            if (found == i)
            {
                const uint64_t x = static_cast<uint64_t>(relative[0] / cellSize);
                const uint64_t y = static_cast<uint64_t>(relative[1] / cellSize);
                const uint64_t z = static_cast<uint64_t>(relative[2] / cellSize);
                cells[cellKey(x, y, z)].push_back(i);
            }
        }
        return group;
    }

    using CellGrid = std::unordered_map<uint64_t, std::vector<uint32_t>>;

    static uint64_t cellKey(uint64_t x, uint64_t y, uint64_t z)
    {
        return x | (y << 21) | (z << 42);
    }

    // Vrchol z mrizky, ktery lezi v tomtez bode jako vrchol index; zadny = index.
    // relative = poloha vrcholu od rohu mrizky.
    static uint32_t findAtSamePoint(const std::vector<Vec4>& positions, const CellGrid& cells, uint32_t index,
        const float (&relative)[3], float tolerance)
    {
        const float cellSize = 4.0f * tolerance;
        uint64_t firstCell[3];   // bunky, do kterych dosahne tolerance (nejvys 2 na osu)
        uint64_t lastCell[3];
        for (int axis = 0; axis < 3; ++axis)
        {
            firstCell[axis] = static_cast<uint64_t>(std::max(relative[axis] - tolerance, 0.0f) / cellSize);
            lastCell[axis] = static_cast<uint64_t>((relative[axis] + tolerance) / cellSize);
        }

        for (uint64_t x = firstCell[0]; x <= lastCell[0]; ++x)
        {
            for (uint64_t y = firstCell[1]; y <= lastCell[1]; ++y)
            {
                for (uint64_t z = firstCell[2]; z <= lastCell[2]; ++z)
                {
                    const auto cell = cells.find(cellKey(x, y, z));
                    if (cell == cells.end())
                    {
                        continue;
                    }
                    for (const uint32_t other : cell->second)
                    {
                        if (isSamePoint(positions[index], positions[other], tolerance))
                        {
                            return other;
                        }
                    }
                }
            }
        }
        return index;
    }

    static bool isSamePoint(const Vec4& a, const Vec4& b, float tolerance)
    {
        return std::fabs(a.x - b.x) <= tolerance
            && std::fabs(a.y - b.y) <= tolerance
            && std::fabs(a.z - b.z) <= tolerance;
    }

};

}
