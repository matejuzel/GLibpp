#pragma once

#include "Mtx4.h"
#include "Vec4.h"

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
    MeshBounds b;
    if (vertices.empty())
    {
        return b;
    }
    b.min = Vec4(vertices[0].x, vertices[0].y, vertices[0].z, 1.0f);
    b.max = b.min;
    for (const Vec4& v : vertices)
    {
        if (v.x < b.min.x)
        {
            b.min.x = v.x;
        }
        if (v.y < b.min.y)
        {
            b.min.y = v.y;
        }
        if (v.z < b.min.z)
        {
            b.min.z = v.z;
        }
        if (v.x > b.max.x)
        {
            b.max.x = v.x;
        }
        if (v.y > b.max.y)
        {
            b.max.y = v.y;
        }
        if (v.z > b.max.z)
        {
            b.max.z = v.z;
        }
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
    if (!b.bounded)
    {
        return false;
    }
    int outside[6] = { 0, 0, 0, 0, 0, 0 };
    for (int i = 0; i < 8; ++i)
    {
        const Vec4 c = clipFromLocal * Vec4((i & 1) ? b.max.x : b.min.x,
                                            (i & 2) ? b.max.y : b.min.y,
                                            (i & 4) ? b.max.z : b.min.z, 1.0f);
        if (c.x < -c.w)
        {
            ++outside[0];
        }
        if (c.x > c.w)
        {
            ++outside[1];
        }
        if (c.y < -c.w)
        {
            ++outside[2];
        }
        if (c.y > c.w)
        {
            ++outside[3];
        }
        if (c.z < -c.w)
        {
            ++outside[4];
        }
        if (c.z > c.w)
        {
            ++outside[5];
        }
    }
    for (int n : outside)
    {
        if (n == 8)
        {
            return true;
        }
    }
    return false;
}

// Lezi obalka CELA uvnitr pohledoveho telesa? Pak to plati i o vsem v ni a
// neni treba to zkouset zvlast. Neohranicena nikdy.
inline bool boundsInsideClip(const Mtx4& clipFromLocal, const MeshBounds& b) noexcept
{
    if (!b.bounded)
    {
        return false;
    }
    for (int i = 0; i < 8; ++i)
    {
        const Vec4 c = clipFromLocal * Vec4((i & 1) ? b.max.x : b.min.x, (i & 2) ? b.max.y : b.min.y, (i & 4) ? b.max.z : b.min.z, 1.0f);
        if (!(std::fabs(c.x) <= c.w && std::fabs(c.y) <= c.w && std::fabs(c.z) <= c.w))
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
inline bool boundsOutsideClip(const Mtx4& clipFromLocal, const Mtx4& viewFromLocal, const MeshBounds& b, Sweep&& sweep) noexcept
{
    if (!b.bounded)
    {
        return false;
    }
    Vec4 clip[8], view[8];
    for (int i = 0; i < 8; ++i)
    {
        const Vec4 local((i & 1) ? b.max.x : b.min.x, (i & 2) ? b.max.y : b.min.y, (i & 4) ? b.max.z : b.min.z, 1.0f);
        clip[i] = clipFromLocal * local;
        view[i] = viewFromLocal * local;
    }
    const Vec4 shift = sweep(static_cast<const Vec4*>(view));
    int outside[6] = { 0, 0, 0, 0, 0, 0 };
    for (const float t : { 0.0f, 1.0f })
    {
        for (const Vec4& c : clip)
        {
            const float x = c.x + shift.x * t, y = c.y + shift.y * t;
            const float z = c.z + shift.z * t, w = c.w + shift.w * t;
            if (x < -w)
            {
                ++outside[0];
            }
            if (x > w)
            {
                ++outside[1];
            }
            if (y < -w)
            {
                ++outside[2];
            }
            if (y > w)
            {
                ++outside[3];
            }
            if (z < -w)
            {
                ++outside[4];
            }
            if (z > w)
            {
                ++outside[5];
            }
        }
    }
    for (int n : outside)
    {
        if (n == 16)
        {
            return true;
        }
    }
    return false;
}

}
