#pragma once

#include "FragmentShader.h"
#include "ShaderLambert.h"
#include <cmath>
#include <cstdint>

namespace GLibpp::Render
{

    // Hladke Lambertovo osvetleni: tentyz vzorec, svetlo i ambient jako
    // ShaderLambert, ale nad normalou interpolovanou mezi vrcholy - obla
    // telesa nemaji viditelne plosky. Normaly dodava mesh (MeshData::normals,
    // napr. z MeshModifier::SmoothNormals).
    //
    // Kde normala chybi (mesh bez normal, nulova normala vrcholu), pouzije se
    // plocha normala trojuhelniku, takze takovy mesh vypada jako s ShaderLambert.
    //
    // Interpoluje se normala / w: ta je v obrazovkovem prostoru afinni (jako
    // UV / w). Vynasobit ji zpatky w neni potreba, jde jen o smer a ten kladny
    // nasobek nemeni. Roviny si shader pripravi v setup() sam, takze ostatni
    // shadery za normaly nic neplati. Cena: odmocnina a deleni na pixel.
    struct ShaderSmoothLambert
    {

        struct TriCtx
        {
            float originX, originY;     // vrchol 0 na obrazovce
            float nx, ny, nz;           // normala / w ve vrcholu 0
            float dxX, dxY, dxZ;        // jeji zmena na pixel doprava
            float dyX, dyY, dyZ;        // a dolu
            uint32_t color;             // barva instance
        };

        static GLIB_HD TriCtx setup(const TriangleInput& tri, const ShaderUniforms&) noexcept
        {
            const float flat[3] = { tri.nx, tri.ny, tri.nz };
            const float invW[3] = { tri.invW0, tri.invW1, tri.invW2 };
            float n[3][3];
            for (int v = 0; v < 3; ++v)
            {
                const float* own = tri.normals ? tri.normals + 3 * v : flat;
                if (own[0] == 0.0f && own[1] == 0.0f && own[2] == 0.0f)
                {
                    own = flat;
                }
                for (int c = 0; c < 3; ++c)
                {
                    n[v][c] = own[c] * invW[v];
                }
            }

            TriCtx ctx{ tri.x0, tri.y0, n[0][0], n[0][1], n[0][2],
                        0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, tri.color.toRGBA() };

            const float ex1 = tri.x1 - tri.x0, ey1 = tri.y1 - tri.y0;
            const float ex2 = tri.x2 - tri.x0, ey2 = tri.y2 - tri.y0;
            const float area2 = ex1 * ey2 - ex2 * ey1;
            if (area2 > -1e-6f && area2 < 1e-6f)
            {
                return ctx;   // rasterizer ho stejne zahodi
            }
            const float inv = 1.0f / area2;

            const ScreenGradient x = screenGradient(n[0][0], n[1][0], n[2][0], ex1, ey1, ex2, ey2, inv);
            const ScreenGradient y = screenGradient(n[0][1], n[1][1], n[2][1], ex1, ey1, ex2, ey2, inv);
            const ScreenGradient z = screenGradient(n[0][2], n[1][2], n[2][2], ex1, ey1, ex2, ey2, inv);
            ctx.dxX = x.dx;
            ctx.dxY = y.dx;
            ctx.dxZ = z.dx;
            ctx.dyX = x.dy;
            ctx.dyY = y.dy;
            ctx.dyZ = z.dy;
            return ctx;
        }

        static GLIB_HD uint32_t shade(const TriCtx& ctx, const PixelInput& px, const ShaderUniforms& uni) noexcept
        {
            const float dx = float(px.x) + 0.5f - ctx.originX;
            const float dy = float(px.y) + 0.5f - ctx.originY;
            const float nx = ctx.nx + ctx.dxX * dx + ctx.dyX * dy;
            const float ny = ctx.ny + ctx.dxY * dx + ctx.dyY * dy;
            const float nz = ctx.nz + ctx.dxZ * dx + ctx.dyZ * dy;

            const float length2 = nx * nx + ny * ny + nz * nz;
            float dotNL = 0.0f;
            if (length2 > 0.0f)
            {
                dotNL = (nx * uni.lightX + ny * uni.lightY + nz * uni.lightZ) / sqrtf(length2);
            }

            const LightColor I = lightOn(uni, dotNL);

            // kanaly primo z ARGB: Core::Color by byla v Debugu dve volani na pixel
            const uint32_t r = uint32_t(float((ctx.color >> 16) & 0xFFu) * I.r);
            const uint32_t g = uint32_t(float((ctx.color >> 8) & 0xFFu) * I.g);
            const uint32_t b = uint32_t(float(ctx.color & 0xFFu) * I.b);
            return (ctx.color & 0xFF000000u) | (r << 16) | (g << 8) | b;
        }
    };

}
