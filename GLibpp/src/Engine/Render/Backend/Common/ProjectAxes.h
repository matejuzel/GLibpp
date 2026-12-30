#pragma once

#include "AxisLine.h"
#include "DrawingState.h"
#include "Mtx4.h"
#include "ProjectVertex.h"
#include "Vec4.h"

#include <cstdint>

namespace GLibpp::Render
{

    // ---- ladici osy jako usecky na obrazovce (sdilene DIB i CUDA, Registr-7) ----

    // Orizne usecku AB v clip space rovinou (uvnitr = dot(plane, P) >= 0).
    // false = je cela venku a kreslit se nesmi. Nulou se nedeli: prusecik se
    // pocita, jen kdyz konce lezi na opacnych stranach.
    inline bool clipSegment(Vec4& A, Vec4& B, const Vec4& plane) noexcept
    {
        const float ra = plane.x * A.x + plane.y * A.y + plane.z * A.z + plane.w * A.w;
        const float rb = plane.x * B.x + plane.y * B.y + plane.z * B.z + plane.w * B.w;

        if (ra < 0.0f && rb < 0.0f)
        {
            return false;
        }
        if (ra >= 0.0f && rb >= 0.0f)
        {
            return true;
        }

        const Vec4 P = A + (B - A) * (ra / (ra - rb));
        if (ra < 0.0f)
        {
            A = P;
        }
        else
        {
            B = P;
        }
        return true;
    }

    // Osy X, Y, Z (cervena, zelena, modra) delky 1 v prostoru transform,
    // oriznute zornym jehlanem. Vrati, kolik jich je videt; zapise je v poradi
    // X, Y, Z od zacatku out.
    inline uint32_t projectAxes(const DrawingState& drawingState, const Mtx4& transform, AxisLine (&out)[kMaxAxisLines]) noexcept
    {
        // Vsech sest rovin jehlanu: blizka zaruci w > 0 pred delenim a bocni
        // drzi konce uvnitr viewportu, takze kresleni usecky nejde mimo target.
        const Vec4 planes[6] = {
            {  1.0f,  0.0f,  0.0f, 1.0f },
            { -1.0f,  0.0f,  0.0f, 1.0f },
            {  0.0f,  1.0f,  0.0f, 1.0f },
            {  0.0f, -1.0f,  0.0f, 1.0f },
            {  0.0f,  0.0f,  1.0f, 1.0f },
            {  0.0f,  0.0f, -1.0f, 1.0f },
        };
        const Vec4 ends[kMaxAxisLines] = { { 1, 0, 0, 1 }, { 0, 1, 0, 1 }, { 0, 0, 1, 1 } };
        const uint32_t colors[kMaxAxisLines] = { 0xFFFF0000, 0xFF00FF00, 0xFF0000FF };

        const Mtx4 mvp = drawingState.getModelViewProjection(transform);
        const ScreenArea area = screenArea(drawingState.getViewport());
        const Vec4 origin = mvp * Vec4(0, 0, 0, 1);

        uint32_t count = 0;
        for (uint32_t axis = 0; axis < kMaxAxisLines; ++axis)
        {
            Vec4 A = origin, B = mvp * ends[axis];
            bool visible = true;
            for (const Vec4& plane : planes)
            {
                visible = visible && clipSegment(A, B, plane);
            }
            if (!visible)
            {
                continue;
            }

            const ScreenVertex a = projectToScreen(A.x, A.y, A.z, A.w, area);
            const ScreenVertex b = projectToScreen(B.x, B.y, B.z, B.w, area);
            out[count++] = { int32_t(a.x), int32_t(a.y), int32_t(b.x), int32_t(b.y), colors[axis] };
        }
        return count;
    }

}
