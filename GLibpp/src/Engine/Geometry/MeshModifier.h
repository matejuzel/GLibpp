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
    // bez UV. Totez plati pro normaly: SmoothNormals az po rozdeleni.
    // Prazdny mesh necha beze zmeny.
    static void Subdivide(MeshData& msh)
    {

        if (msh.indices.empty() || msh.positions.empty())
        {
            return;
        }

        std::unordered_map<uint64_t, uint32_t> midpointCache;
        midpointCache.reserve(msh.indices.size());
        auto midpoint = [&](uint32_t a, uint32_t b) -> uint32_t
            {
                uint64_t key = (uint64_t)std::min(a, b) << 32 | std::max(a, b);

                auto it = midpointCache.find(key);
                if (it != midpointCache.end())
                {
                    return it->second;
                }

                Vec4 va = msh.positions[a];
                Vec4 vb = msh.positions[b];

                Vec4 m(
                    (va.x + vb.x) * 0.5f,
                    (va.y + vb.y) * 0.5f,
                    (va.z + vb.z) * 0.5f,
                    1.0f
                );

                msh.positions.push_back(m);
                uint32_t idx = static_cast<uint32_t>(msh.positions.size() - 1);
                midpointCache[key] = idx;
                return idx;
            };

        std::vector<uint32_t> newIdx;
        newIdx.reserve(msh.indices.size() * 4);

        for (size_t i = 0; i < msh.indices.size(); i += 3)
        {
            uint32_t a = msh.indices[i];
            uint32_t b = msh.indices[i + 1];
            uint32_t c = msh.indices[i + 2];

            uint32_t ab = midpoint(a, b);
            uint32_t bc = midpoint(b, c);
            uint32_t ca = midpoint(c, a);

            newIdx.insert(newIdx.end(), {
                a, ab, ca,
                b, bc, ab,
                c, ca, bc,
                ab, bc, ca
                });
        }

        msh.indices.swap(newIdx);
    }


    // Spocita normaly vrcholu pro hladke osvetleni (MeshData::normals; drive
    // spocitane nahradi). Normala rohu trojuhelniku je prumer normal ploch,
    // ktere se v tom bode potkavaji a sviraji s jeho plochou nejvys
    // creaseDegrees - vazeny uhlem rohu, takze nezalezi na tom, jak jsou plochy
    // rozdelene na trojuhelniky. Hrana ostrejsi nez creaseDegrees zustane ostra.
    //
    // Kde maji trojuhelniky v jednom vrcholu ruzne normaly (hrana podstavy
    // valce), vrchol se zdvoji: nove vrcholy pribudou na konec i s UV a indexy
    // se prepisi; puvodni vrcholy i poradi trojuhelniku zustanou. Body blizsi
    // nez 1e-5 rozmeru meshe se berou jako jeden (sev koule), ale neslucuji se.
    // Vrchol, ktery nepatri zadnemu trojuhelniku s plochou, ma normalu nulovou.
    // Mesh musi byt platny (MeshData::isValid) a mit konecne souradnice.
    static void SmoothNormals(MeshData& msh, float creaseDegrees = 40.0f)
    {
        struct V3
        {
            float x = 0.0f, y = 0.0f, z = 0.0f;
        };
        const auto dot = [](const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
        const auto normalized = [&dot](const V3& a)
        {
            const float length = std::sqrt(dot(a, a));
            return length > 0.0f ? V3{ a.x / length, a.y / length, a.z / length } : V3{};
        };
        const auto edge = [&msh](uint32_t from, uint32_t to)
        {
            const Vec4& a = msh.positions[from];
            const Vec4& b = msh.positions[to];
            return V3{ b.x - a.x, b.y - a.y, b.z - a.z };
        };

        const std::vector<uint32_t> group = groupByPosition(msh.positions);

        // normala plochy a uhel v kazdem rohu; rohy podle bodu, ve kterem lezi
        const size_t cornerCount = msh.indices.size();
        std::vector<V3> faceNormal(cornerCount / 3);
        std::vector<float> angle(cornerCount, 0.0f);
        std::vector<std::vector<uint32_t>> cornersAt(msh.positions.size());
        for (size_t c = 0; c < cornerCount; ++c)
        {
            const size_t first = c / 3 * 3;
            const uint32_t v = msh.indices[c];
            const V3 u = normalized(edge(v, msh.indices[first + (c + 1) % 3]));
            const V3 w = normalized(edge(v, msh.indices[first + (c + 2) % 3]));
            const V3 n = normalized({ u.y * w.z - u.z * w.y, u.z * w.x - u.x * w.z, u.x * w.y - u.y * w.x });
            if (dot(n, n) == 0.0f)
            {
                continue;   // bez plochy - o smeru nerozhoduje
            }
            faceNormal[c / 3] = n;
            angle[c] = std::acos(std::clamp(dot(u, w), -1.0f, 1.0f));
            cornersAt[group[v]].push_back(static_cast<uint32_t>(c));
        }

        const float minCosine = std::cos(creaseDegrees * 3.14159265f / 180.0f) - 1e-4f;
        const size_t originalCount = msh.positions.size();
        const bool hasUVs = !msh.uvs.empty();
        constexpr uint32_t kNone = 0xFFFFFFFFu;
        std::vector<uint32_t> nextCopy(originalCount, kNone);   // retez kopii tehoz vrcholu
        std::vector<bool> used(originalCount, false);
        msh.normals.assign(originalCount * 3, 0.0f);

        for (size_t c = 0; c < cornerCount; ++c)
        {
            const V3 own = faceNormal[c / 3];
            if (dot(own, own) == 0.0f)
            {
                continue;
            }

            V3 sum;
            for (const uint32_t other : cornersAt[group[msh.indices[c]]])
            {
                const V3& n = faceNormal[other / 3];
                if (dot(own, n) < minCosine)
                {
                    continue;
                }
                sum.x += n.x * angle[other];
                sum.y += n.y * angle[other];
                sum.z += n.z * angle[other];
            }
            const V3 n = normalized(sum);

            // vrchol s touto normalou: puvodni, jeho drivejsi kopie, nebo nova
            uint32_t v = msh.indices[c];
            while (used[v])
            {
                const float* have = msh.normals.data() + size_t(v) * 3;
                if (std::fabs(have[0] - n.x) + std::fabs(have[1] - n.y) + std::fabs(have[2] - n.z) < 1e-3f)
                {
                    break;
                }
                if (nextCopy[v] == kNone)
                {
                    const uint32_t copy = static_cast<uint32_t>(msh.positions.size());
                    const Vec4 position = msh.positions[v];
                    msh.positions.push_back(position);
                    if (hasUVs)
                    {
                        const float uv[2] = { msh.uvs[size_t(v) * 2], msh.uvs[size_t(v) * 2 + 1] };
                        msh.uvs.insert(msh.uvs.end(), { uv[0], uv[1] });
                    }
                    msh.normals.insert(msh.normals.end(), 3, 0.0f);
                    nextCopy.push_back(kNone);
                    used.push_back(false);
                    nextCopy[v] = copy;
                }
                v = nextCopy[v];
            }
            if (!used[v])
            {
                used[v] = true;
                float* out = msh.normals.data() + size_t(v) * 3;
                out[0] = n.x;
                out[1] = n.y;
                out[2] = n.z;
            }
            msh.indices[c] = v;
        }
    }

private:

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

        Vec4 lo = positions[0], hi = positions[0];
        for (const Vec4& p : positions)
        {
            lo.x = std::min(lo.x, p.x);
            lo.y = std::min(lo.y, p.y);
            lo.z = std::min(lo.z, p.z);
            hi.x = std::max(hi.x, p.x);
            hi.y = std::max(hi.y, p.y);
            hi.z = std::max(hi.z, p.z);
        }
        const float tolerance = std::max({ hi.x - lo.x, hi.y - lo.y, hi.z - lo.z, 1e-20f }) * 1e-5f;
        const float cell = 4.0f * tolerance;

        std::unordered_map<uint64_t, std::vector<uint32_t>> cells;
        cells.reserve(positions.size());
        for (uint32_t i = 0; i < positions.size(); ++i)
        {
            const Vec4& p = positions[i];
            const float relative[3] = { p.x - lo.x, p.y - lo.y, p.z - lo.z };
            uint64_t from[3], to[3];   // bunky, do kterych dosahne tolerance (nejvys 2 na osu)
            for (int a = 0; a < 3; ++a)
            {
                from[a] = static_cast<uint64_t>(std::max(relative[a] - tolerance, 0.0f) / cell);
                to[a] = static_cast<uint64_t>((relative[a] + tolerance) / cell);
            }
            const auto key = [](uint64_t x, uint64_t y, uint64_t z) { return x | (y << 21) | (z << 42); };

            uint32_t found = i;
            for (uint64_t x = from[0]; x <= to[0] && found == i; ++x)
            {
                for (uint64_t y = from[1]; y <= to[1] && found == i; ++y)
                {
                    for (uint64_t z = from[2]; z <= to[2] && found == i; ++z)
                    {
                        const auto it = cells.find(key(x, y, z));
                        if (it == cells.end())
                        {
                            continue;
                        }
                        for (const uint32_t other : it->second)
                        {
                            const Vec4& q = positions[other];
                            if (std::fabs(p.x - q.x) <= tolerance && std::fabs(p.y - q.y) <= tolerance
                                && std::fabs(p.z - q.z) <= tolerance)
                            {
                                found = other;
                                break;
                            }
                        }
                    }
                }
            }
            group[i] = found;
            if (found == i)
            {
                cells[key(static_cast<uint64_t>(relative[0] / cell), static_cast<uint64_t>(relative[1] / cell),
                          static_cast<uint64_t>(relative[2] / cell))].push_back(i);
            }
        }
        return group;
    }

};

}