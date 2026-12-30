#pragma once

#include "DrawCommand.h"
#include "TargetCopy.h"
#include "TargetHandle.h"

#include "Mtx4.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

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

        // vzdalenost pro hloubku 0..1 (TargetCopy::depth); jen platny rozsah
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

    // Projekce, se kterou draw list kresli prvni objekt do hloubky depthbuffer
    // (dalsi projekce byvaji zrcatka a panely). Bez takoveho kresleni neplatny.
    inline DepthRange depthRangeOf(const DrawCommand* begin, const DrawCommand* end, TargetHandle depthbuffer) noexcept
    {
        using Kind = DrawCommand::Kind;
        DepthRange range;
        bool bound = false;
        for (const DrawCommand* c = begin; c != end; ++c)
        {
            switch (c->kind)
            {
            case Kind::SetProjection:
                range = depthRangeOf(c->matrix.matrix);
                break;
            case Kind::SetDepthbuffer:
                bound = c->target.target == depthbuffer;
                break;
            case Kind::DrawMesh:
            case Kind::DrawStatic:
                if (bound)
                {
                    return range;
                }
                break;
            default:
                break;
            }
        }
        return {};
    }

    // Snimek k ulozeni: obraz okna, jeho hloubka a mapa stinu, vsechno z
    // tehoz snimku. Co backend neumi nebo se nekreslilo, je prazdne.
    struct Screenshot
    {
        TargetCopy color;
        TargetCopy depth;
        TargetCopy shadowMap;
        DepthRange range;   // k depth
    };

    // Obrazek v 16 bitech sede, radky shora dolu; 65535 = bila.
    struct GrayImage
    {
        uint32_t width = 0;
        uint32_t height = 0;
        std::vector<uint16_t> pixels;
    };

    // Hloubka jako sed: near bila, far a prazdno cerna. Stupnice je logaritmicka,
    // aby bylo videt blizko i daleko: vzdalenost = near * (far / near) ^ (1 - sed / 65535).
    // Bez platneho rozsahu (jina projekce) je sed primo 1 - hloubka.
    inline GrayImage depthToImage(const TargetCopy& depth, const DepthRange& range)
    {
        GrayImage out{ depth.width, depth.height, {} };
        out.pixels.reserve(depth.depth.size());
        const float scale = range.valid() ? 1.0f / std::log(range.farZ / range.nearZ) : 0.0f;
        for (const float value : depth.depth)
        {
            const float d = std::clamp(value, 0.0f, 1.0f);
            const float far01 = range.valid() ? std::log(range.distance(d) / range.nearZ) * scale : d;
            out.pixels.push_back(static_cast<uint16_t>(std::clamp(1.0f - far01, 0.0f, 1.0f) * 65535.0f + 0.5f));
        }
        return out;
    }

    // Mapa stinu jako sed: nejblizsi ke svetlu bila, nejvzdalenejsi tmava
    // seda, kde svetlo nic nepotkalo, cerna. Hloubka je linearni a zabira jen kousek
    // rozsahu, proto se roztahne mezi nejblizsi a nejvzdalenejsi objekt.
    inline GrayImage shadowMapToImage(const TargetCopy& map)
    {
        constexpr float kDarkest = 6000.0f;
        float nearest = 1.0f, farthest = 0.0f;
        for (const float d : map.depth)
        {
            if (d < 1.0f)
            {
                nearest = std::min(nearest, d);
                farthest = std::max(farthest, d);
            }
        }
        const float scale = farthest > nearest ? (65535.0f - kDarkest) / (farthest - nearest) : 0.0f;
        GrayImage out{ map.width, map.height, {} };
        out.pixels.reserve(map.depth.size());
        for (const float d : map.depth)
        {
            out.pixels.push_back(d < 1.0f ? static_cast<uint16_t>(65535.0f - (d - nearest) * scale) : uint16_t(0));
        }
        return out;
    }

}
