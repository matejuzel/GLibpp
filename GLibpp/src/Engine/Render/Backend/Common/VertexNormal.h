#pragma once

#include "HostDevice.h"

#include <cmath>

namespace GLibpp::Render
{

    // Normala vrcholu: v souradnicich meshe, po transformaci ve view space a
    // jednotkova. Nulova = vrchol normalu nema.
    struct VertexNormal
    {
        float x, y, z;
    };

    // Normala matici modelu a pohledu. Nasobi se matici kofaktoru leve horni
    // casti 3x3 (inverzni transponovana krat determinant): zustane kolma i pri
    // meritku ruznem po osach a pri zrcadleni se otoci stejne jako plocha
    // normala, kterou backend pocita z transformovanych vrcholu.
    GLIB_HD VertexNormal transformNormal(const float* m, const VertexNormal& n) noexcept
    {
        const float x = (m[5] * m[10] - m[6] * m[9]) * n.x + (m[6] * m[8] - m[4] * m[10]) * n.y + (m[4] * m[9] - m[5] * m[8]) * n.z;
        const float y = (m[9] * m[2] - m[10] * m[1]) * n.x + (m[10] * m[0] - m[8] * m[2]) * n.y + (m[8] * m[1] - m[9] * m[0]) * n.z;
        const float z = (m[1] * m[6] - m[2] * m[5]) * n.x + (m[2] * m[4] - m[0] * m[6]) * n.y + (m[0] * m[5] - m[1] * m[4]) * n.z;
        const float length2 = x * x + y * y + z * z;
        if (!(length2 > 0.0f))
        {
            return { 0.0f, 0.0f, 0.0f };
        }
        const float inv = 1.0f / sqrtf(length2);
        return { x * inv, y * inv, z * inv };
    }

    // Plocha normala trojuhelniku (a, b, c - tri floaty, view space): jednotkova,
    // na strane, odkud jdou vrcholy proti smeru hodin. Poradi vrcholu je
    // puvodni, z meshe. Trojuhelnik s |AB x AC| do 1e-5 (zdegenerovany
    // nebo nepatrny) ji nema jednotkovou, ale skoro nulovou.
    GLIB_HD VertexNormal flatNormal(const float* a, const float* b, const float* c) noexcept
    {
        const float abX = b[0] - a[0], abY = b[1] - a[1], abZ = b[2] - a[2];
        const float acX = c[0] - a[0], acY = c[1] - a[1], acZ = c[2] - a[2];
        VertexNormal n{ abY * acZ - abZ * acY, abZ * acX - abX * acZ, abX * acY - abY * acX };
        const float length = sqrtf(n.x * n.x + n.y * n.y + n.z * n.z);
        if (length > 0.00001f)
        {
            n.x /= length;
            n.y /= length;
            n.z /= length;
        }
        return n;
    }

}
