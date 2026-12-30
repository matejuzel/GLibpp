#pragma once

#include "FragmentShader.h"
#include "ShaderTexturedLit.h"
#include <cstdint>

namespace GLibpp::Render
{

    // TexturedLit nasobeny barvou vrcholu (backlog Funkce-33): RGB textury
    // krat RGB vrcholu (predpocitane stinovani, tonovani), alfa = alfa textury
    // krat alfa vrcholu - vaha vrstvy pri michani (Material::blend, vrstvy
    // terenu jako v Risenu). Barva se interpoluje perspektivne korektne
    // (barva / w, jako normaly u SmoothLambert). Mesh bez barev (tri.colors
    // == nullptr) se kresli jako TexturedLit s alfou textury.
    //
    // Zamerne bez poli a smycek: na CUDA zije TriCtx v registrech vlakna a
    // pole indexovana ve smycce by skoncila v pomale lokalni pameti (zmereno:
    // trojnasobne pomalejsi snimek).
    struct ShaderTexturedLitColored
    {

        // barva / w ve vrcholu 0 a zmena na pixel
        struct Plane
        {
            float at0, dx, dy;
        };

        struct TriCtx
        {
            ShaderTexturedLit::TriCtx lit;
            bool colored;
            float originX, originY;   // vrchol 0 na obrazovce
            Plane r, g, b, a;
        };

        static GLIB_HD Plane plane(float c0, float c1, float c2, const TriangleInput& tri,
                                   float ex1, float ey1, float ex2, float ey2, float inv) noexcept
        {
            const float a0 = c0 * tri.invW0, a1 = c1 * tri.invW1, a2 = c2 * tri.invW2;
            const ScreenGradient grad = screenGradient(a0, a1, a2, ex1, ey1, ex2, ey2, inv);
            return Plane{ a0, grad.dx, grad.dy };
        }

        static GLIB_HD TriCtx setup(const TriangleInput& tri, const ShaderUniforms& uni) noexcept
        {
            TriCtx ctx{};
            ctx.lit = ShaderTexturedLit::setup(tri, uni);
            ctx.colored = false;
            if (tri.colors == nullptr)
            {
                return ctx;
            }

            const float ex1 = tri.x1 - tri.x0, ey1 = tri.y1 - tri.y0;
            const float ex2 = tri.x2 - tri.x0, ey2 = tri.y2 - tri.y0;
            const float area2 = ex1 * ey2 - ex2 * ey1;
            if (area2 > -1e-6f && area2 < 1e-6f)
            {
                return ctx;   // rasterizer ho stejne zahodi
            }
            const float inv = 1.0f / area2;

            const float* c = tri.colors;   // RGBA vrcholu 0, 1, 2
            ctx.colored = true;
            ctx.originX = tri.x0;
            ctx.originY = tri.y0;
            ctx.r = plane(c[0], c[4], c[8], tri, ex1, ey1, ex2, ey2, inv);
            ctx.g = plane(c[1], c[5], c[9], tri, ex1, ey1, ex2, ey2, inv);
            ctx.b = plane(c[2], c[6], c[10], tri, ex1, ey1, ex2, ey2, inv);
            ctx.a = plane(c[3], c[7], c[11], tri, ex1, ey1, ex2, ey2, inv);
            return ctx;
        }

        // kanal (0..255) krat interpolovana slozka barvy, orezana do 0..1
        static GLIB_HD uint32_t scale(uint32_t channel, const Plane& p, float dx, float dy, float w) noexcept
        {
            float k = (p.at0 + p.dx * dx + p.dy * dy) * w;
            if (!(k > 0.0f))
            {
                k = 0.0f;
            }
            if (k > 1.0f)
            {
                k = 1.0f;
            }
            return uint32_t(float(channel) * k + 0.5f);
        }

        static GLIB_HD uint32_t shade(const TriCtx& ctx, const PixelInput& px, const ShaderUniforms& uni) noexcept
        {
            const uint32_t lit = ShaderTexturedLit::shadeKeepAlpha(ctx.lit, px, uni);
            if (!ctx.colored || px.invW <= 0.0f)
            {
                return lit;
            }

            const float dx = float(px.x) + 0.5f - ctx.originX;
            const float dy = float(px.y) + 0.5f - ctx.originY;
            const float w = 1.0f / px.invW;
            return (scale(lit >> 24, ctx.a, dx, dy, w) << 24)
                 | (scale((lit >> 16) & 0xFFu, ctx.r, dx, dy, w) << 16)
                 | (scale((lit >> 8) & 0xFFu, ctx.g, dx, dy, w) << 8)
                 |  scale(lit & 0xFFu, ctx.b, dx, dy, w);
        }
    };

}
