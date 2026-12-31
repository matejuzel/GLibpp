#pragma once

#include "DepthRange.h"
#include "DrawCommand.h"
#include "TargetCopy.h"
#include "TargetHandle.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace GLibpp::Render
{

    // Projekce, se kterou draw list kresli prvni objekt do hloubky depthbuffer
    // (dalsi projekce byvaji zrcatka a panely). Bez takoveho kresleni neplatny.
    // boundAtStart = depthbuffer je navazany uz pred prvnim commandem.
    inline DepthRange depthRangeOf(const DrawCommand* begin, const DrawCommand* end, TargetHandle depthbuffer,
                                   bool boundAtStart = false) noexcept
    {
        using Kind = DrawCommand::Kind;
        DepthRange range;
        bool bound = boundAtStart;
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

    // Hloubka jako sed v 16 bitech; stupnice viz DistanceGray.
    inline GrayImage depthToImage(const TargetCopy& depth, const DepthRange& range)
    {
        GrayImage out{ depth.width, depth.height, {} };
        out.pixels.reserve(depth.depth.size());
        const DistanceGray gray(range);
        for (const float d : depth.depth)
        {
            out.pixels.push_back(static_cast<uint16_t>(gray(d) * 65535.0f + 0.5f));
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
