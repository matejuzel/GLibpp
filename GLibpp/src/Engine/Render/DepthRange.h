#pragma once

#include "Mtx4.h"

#include <algorithm>
#include <cmath>

namespace GLibpp::Render
{

    // Kde ma projekce blizkou a vzdalenou orezovou rovinu (vzdalenost od
    // kamery ve smeru pohledu). Neplatny = projekce neni Mtx4::Perspective.
    struct DepthRange
    {
        float nearZ = 0.0f;
        float farZ = 0.0f;

        bool valid() const noexcept
        {
            return nearZ > 0.0f && farZ > nearZ && std::isfinite(farZ);
        }

        // vzdalenost pro hloubku 0..1 (0 = near, 1 = far); jen platny rozsah
        float distance(float depth) const noexcept
        {
            return nearZ * farZ / (farZ - depth * (farZ - nearZ));
        }
    };

    inline DepthRange depthRangeOf(const Mtx4& projection) noexcept
    {
        const float a = projection.at(2, 2), b = projection.at(2, 3);
        if (projection.at(3, 2) != -1.0f || projection.at(3, 3) != 0.0f)
        {
            return {};
        }
        const DepthRange range{ b / (a - 1.0f), b / (a + 1.0f) };
        return range.valid() ? range : DepthRange{};
    }

    // Hloubka jako odstin 0..1: near 1 (bila), far a prazdno 0 (cerna).
    // Stupnice je logaritmicka, aby bylo videt blizko i daleko:
    // vzdalenost = near * (far / near) ^ (1 - odstin). Bez platneho rozsahu
    // (jina projekce) je odstin primo 1 - hloubka. Tyz vzorec maji shadery
    // DepthPanel (OpenGL, Direct3D 12).
    struct DistanceGray
    {
        DepthRange range;
        float scale;

        explicit DistanceGray(const DepthRange& range) noexcept
            : range(range)
            , scale(range.valid() ? 1.0f / std::log(range.farZ / range.nearZ) : 0.0f)
        {
        }

        float operator()(float depth) const noexcept
        {
            const float d = std::clamp(depth, 0.0f, 1.0f);
            const float far01 = range.valid() ? std::log(range.distance(d) / range.nearZ) * scale : d;
            return std::clamp(1.0f - far01, 0.0f, 1.0f);
        }
    };

}
