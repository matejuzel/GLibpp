#pragma once

#include "MeshData.h"
#include <unordered_map>
#include <algorithm>
#include <cstdint>

namespace GLibpp::Geometry {

// Upravy hotoveho meshe na miste. Jen pri priprave assetu (alokuje).
class MeshModifier {

public:
	// Rozdeli kazdy trojuhelnik na ctyri pres stredy jeho hran: pocet
	// trojuhelniku x4, kazda hrana dostane jeden novy vrchol (sdileny se
	// sousednim trojuhelnikem). Orientace se zachova. Nove vrcholy lezi na
	// hranach - na kouli je posune az volajici (CreateIcosphere).
	// UV NEDOPOCITAVA: mesh s UV ma po rozdeleni uvs kratsi, nez je
	// vrcholu (neni platny, MeshData::isValid) - pouzivat jen na meshe
	// bez UV. Prazdny mesh necha beze zmeny.
	static void Subdivide(MeshData& msh)
	{

        if (msh.indices.empty() || msh.positions.empty())
            return;

        std::unordered_map<uint64_t, uint32_t> midpointCache;
        midpointCache.reserve(msh.indices.size());
        auto midpoint = [&](uint32_t a, uint32_t b) -> uint32_t
            {
                uint64_t key = (uint64_t)std::min(a, b) << 32 | std::max(a, b);

                auto it = midpointCache.find(key);
                if (it != midpointCache.end())
                    return it->second;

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



};

}