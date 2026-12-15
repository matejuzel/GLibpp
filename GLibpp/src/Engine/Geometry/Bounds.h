#pragma once

#include "Mtx4.h"
#include "Vec4.h"

#include <vector>

namespace GLibpp::Geometry {

// Obalka meshe v jeho lokalnich souradnicich: osove zarovnany kvadr pres
// vsechny vrcholy (backlog Funkce-16 - odrezani celych meshu mimo pohled).
// bounded == false = obalka neni znama (prazdny mesh, dynamicky mesh, ktery
// se za behu meni): takovy mesh se nikdy neodrezava.
struct MeshBounds {
    Vec4 min{ 0.0f, 0.0f, 0.0f, 1.0f };
    Vec4 max{ 0.0f, 0.0f, 0.0f, 1.0f };
    bool bounded = false;
};

inline MeshBounds computeBounds(const std::vector<Vec4>& vertices) noexcept
{
    MeshBounds b;
    if (vertices.empty()) return b;
    b.min = Vec4(vertices[0].x, vertices[0].y, vertices[0].z, 1.0f);
    b.max = b.min;
    for (const Vec4& v : vertices) {
        if (v.x < b.min.x) b.min.x = v.x;
        if (v.y < b.min.y) b.min.y = v.y;
        if (v.z < b.min.z) b.min.z = v.z;
        if (v.x > b.max.x) b.max.x = v.x;
        if (v.y > b.max.y) b.max.y = v.y;
        if (v.z > b.max.z) b.max.z = v.z;
    }
    b.bounded = true;
    return b;
}

// Lezi obalka CELA mimo pohledove teleso? clipFromLocal = projekce * pohled *
// svet * lokalni transformace instance. Rohy obalky se prevedou do clip
// prostoru (konvence OpenGL: viditelne je -w <= x, y, z <= w); obalka je
// mimo, kdyz jsou vsechny rohy za touz rovinou. Konzervativni: true jen kdyz
// z obalky urcite nic neni videt (obalka pres roh telesa muze vratit false,
// i kdyz je cela mimo - pak se mesh nakresli a orezou ho trojuhelniky).
// Neohranicena obalka (bounded == false) nikdy neni mimo.
inline bool boundsOutsideClip(const Mtx4& clipFromLocal, const MeshBounds& b) noexcept
{
    if (!b.bounded) return false;
    int outside[6] = { 0, 0, 0, 0, 0, 0 };
    for (int i = 0; i < 8; ++i) {
        const Vec4 c = clipFromLocal * Vec4((i & 1) ? b.max.x : b.min.x,
                                            (i & 2) ? b.max.y : b.min.y,
                                            (i & 4) ? b.max.z : b.min.z, 1.0f);
        if (c.x < -c.w) ++outside[0];
        if (c.x > c.w) ++outside[1];
        if (c.y < -c.w) ++outside[2];
        if (c.y > c.w) ++outside[3];
        if (c.z < -c.w) ++outside[4];
        if (c.z > c.w) ++outside[5];
    }
    for (int n : outside) if (n == 8) return true;
    return false;
}

}
