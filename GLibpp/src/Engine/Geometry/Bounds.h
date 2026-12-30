#pragma once

#include "Mtx4.h"
#include "Vec4.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace GLibpp::Geometry
{

// Obalka meshe v jeho lokalnich souradnicich: osove zarovnany kvadr pres
// vsechny vrcholy (backlog Funkce-16 - odrezani celych meshu mimo pohled).
// bounded == false = obalka neni znama (prazdny mesh, dynamicky mesh, ktery
// se za behu meni): takovy mesh se nikdy neodrezava.
struct MeshBounds
{
    Vec4 min{ 0.0f, 0.0f, 0.0f, 1.0f };
    Vec4 max{ 0.0f, 0.0f, 0.0f, 1.0f };
    bool bounded = false;
};

inline MeshBounds computeBounds(const std::vector<Vec4>& vertices) noexcept
{
    MeshBounds bounds;
    if (vertices.empty())
    {
        return bounds;
    }
    Vec4 lowest(vertices[0].x, vertices[0].y, vertices[0].z, 1.0f);
    Vec4 highest = lowest;
    for (const Vec4& v : vertices)
    {
        lowest.x = std::min(lowest.x, v.x);
        lowest.y = std::min(lowest.y, v.y);
        lowest.z = std::min(lowest.z, v.z);
        highest.x = std::max(highest.x, v.x);
        highest.y = std::max(highest.y, v.y);
        highest.z = std::max(highest.z, v.z);
    }
    bounds.min = lowest;
    bounds.max = highest;
    bounds.bounded = true;
    return bounds;
}

inline constexpr int kBoundsCorners = 8;

// Roh obalky (index 0..7): bity 0, 1 a 2 vybiraji v ose x, y a z horni mez.
inline Vec4 boundsCorner(const MeshBounds& bounds, int index) noexcept
{
    const float x = (index & 1) ? bounds.max.x : bounds.min.x;
    const float y = (index & 2) ? bounds.max.y : bounds.min.y;
    const float z = (index & 4) ? bounds.max.z : bounds.min.z;
    return Vec4(x, y, z, 1.0f);
}

namespace detail
{

// Kolik zkousenych bodu lezi za kterou rovinou pohledoveho telesa.
struct OutsideCounts
{
    int planes[6] = {};

    // point je v clip prostoru (konvence OpenGL: viditelne je -w <= x, y, z <= w)
    void add(const Vec4& point) noexcept
    {
        if (point.x < -point.w)
        {
            ++planes[0];
        }
        if (point.x > point.w)
        {
            ++planes[1];
        }
        if (point.y < -point.w)
        {
            ++planes[2];
        }
        if (point.y > point.w)
        {
            ++planes[3];
        }
        if (point.z < -point.w)
        {
            ++planes[4];
        }
        if (point.z > point.w)
        {
            ++planes[5];
        }
    }

    // vsech pointCount zkousenych bodu lezi za touz rovinou
    bool allBehindOnePlane(int pointCount) const noexcept
    {
        for (const int behind : planes)
        {
            if (behind == pointCount)
            {
                return true;
            }
        }
        return false;
    }
};

}

// Lezi obalka CELA mimo pohledove teleso? clipFromLocal = projekce * pohled *
// svet * lokalni transformace instance. Rohy obalky se prevedou do clip
// prostoru (konvence OpenGL: viditelne je -w <= x, y, z <= w); obalka je
// mimo, kdyz jsou vsechny rohy za touz rovinou. Konzervativni: true jen kdyz
// z obalky urcite nic neni videt (obalka pres roh telesa muze vratit false,
// i kdyz je cela mimo - pak se mesh nakresli a orezou ho trojuhelniky).
// Neohranicena obalka (bounded == false) nikdy neni mimo.
inline bool boundsOutsideClip(const Mtx4& clipFromLocal, const MeshBounds& bounds) noexcept
{
    if (!bounds.bounded)
    {
        return false;
    }
    detail::OutsideCounts outside;
    for (int i = 0; i < kBoundsCorners; ++i)
    {
        outside.add(clipFromLocal * boundsCorner(bounds, i));
    }
    return outside.allBehindOnePlane(kBoundsCorners);
}

// Lezi obalka CELA uvnitr pohledoveho telesa? Pak to plati i o vsem v ni a
// neni treba to zkouset zvlast. Neohranicena nikdy.
inline bool boundsInsideClip(const Mtx4& clipFromLocal, const MeshBounds& bounds) noexcept
{
    if (!bounds.bounded)
    {
        return false;
    }
    for (int i = 0; i < kBoundsCorners; ++i)
    {
        const Vec4 corner = clipFromLocal * boundsCorner(bounds, i);
        const bool insideX = std::fabs(corner.x) <= corner.w;
        const bool insideY = std::fabs(corner.y) <= corner.w;
        const bool insideZ = std::fabs(corner.z) <= corner.w;
        if (!insideX || !insideY || !insideZ)
        {
            return false;
        }
    }
    return true;
}

// Totez pro mesh, jehoz vrcholy vertex shader jeste posune. viewFromLocal =
// pohled * svet * lokalni transformace. sweep(corners) dostane osm rohu obalky
// ve view space a vrati posun s v clip space: kazdy bod obalky se posune o
// t * s, 0 <= t <= 1. Vse, co z obalky muze vzniknout, tak lezi mezi ni a
// obalkou posunutou o s; mimo je, kdyz jsou obe cele za touz rovinou.
template <typename Sweep>
inline bool boundsOutsideClip(const Mtx4& clipFromLocal, const Mtx4& viewFromLocal, const MeshBounds& bounds,
    Sweep&& sweep) noexcept
{
    if (!bounds.bounded)
    {
        return false;
    }
    Vec4 clip[kBoundsCorners];
    Vec4 view[kBoundsCorners];
    for (int i = 0; i < kBoundsCorners; ++i)
    {
        const Vec4 local = boundsCorner(bounds, i);
        clip[i] = clipFromLocal * local;
        view[i] = viewFromLocal * local;
    }
    const Vec4 shift = sweep(static_cast<const Vec4*>(view));

    detail::OutsideCounts outside;
    for (const Vec4& corner : clip)
    {
        const float x = corner.x + shift.x;
        const float y = corner.y + shift.y;
        const float z = corner.z + shift.z;
        const float w = corner.w + shift.w;
        outside.add(corner);
        outside.add(Vec4(x, y, z, w));
    }
    return outside.allBehindOnePlane(2 * kBoundsCorners);
}

}
