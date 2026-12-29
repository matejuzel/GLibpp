#pragma once

#include "HostDevice.h"

#include <cmath>

namespace GLibpp::Render {

    // Normala vrcholu: v souradnicich meshe, po transformaci ve view space a
    // jednotkova. Nulova = vrchol normalu nema.
    struct VertexNormal {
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
        if (!(length2 > 0.0f)) return { 0.0f, 0.0f, 0.0f };
        const float inv = 1.0f / sqrtf(length2);
        return { x * inv, y * inv, z * inv };
    }

}
