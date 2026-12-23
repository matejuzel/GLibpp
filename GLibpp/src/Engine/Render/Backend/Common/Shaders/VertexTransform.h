#pragma once

#include "VertexShader.h"

namespace GLibpp::Render {

    // Vychozi vertex shader: vrchol jen projde maticemi.
    struct VertexTransform {

        static GLIB_HD VertexPosition position(const VertexInput& in, const VertexUniforms& uni) noexcept
        {
            const float* p = uni.mvp;
            const float* m = uni.mv;
            VertexPosition out;
            out.clipX = p[0] * in.x + p[1] * in.y + p[2] * in.z + p[3] * in.w;
            out.clipY = p[4] * in.x + p[5] * in.y + p[6] * in.z + p[7] * in.w;
            out.clipZ = p[8] * in.x + p[9] * in.y + p[10] * in.z + p[11] * in.w;
            out.clipW = p[12] * in.x + p[13] * in.y + p[14] * in.z + p[15] * in.w;

            out.viewX = m[0] * in.x + m[1] * in.y + m[2] * in.z + m[3] * in.w;
            out.viewY = m[4] * in.x + m[5] * in.y + m[6] * in.z + m[7] * in.w;
            out.viewZ = m[8] * in.x + m[9] * in.y + m[10] * in.z + m[11] * in.w;
            const float w = m[12] * in.x + m[13] * in.y + m[14] * in.z + m[15] * in.w;
            if (w != 1.0f) { out.viewX /= w; out.viewY /= w; out.viewZ /= w; }   // jen neafinni model
            return out;
        }

        static GLIB_HD VertexNormal normal(const VertexNormal& in, const VertexUniforms& uni) noexcept
        {
            return transformNormal(uni.mv, in);
        }
    };

}
