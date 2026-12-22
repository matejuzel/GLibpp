#pragma once

#include "FragmentShader.h"
#include <cstdint>

namespace GLibpp::Render {

    // Ploche Lambertovo stinovani: smerove svetlo,
    // intenzita = A + clamp(N.L, 0, 1) * (kDiffuse - A), A = ambientni podlaha
    // z uniformu (ShaderUniforms::ambient, vychozi kAmbient).
    //
    // N je normala trojuhelniku (B - A) x (C - A) ve view space - podle
    // konvence orientace (viz MeshData.h) miri z lice plochy ven. L je smer OD
    // POVRCHU KE SVETLU ve view space z uniformu (ShaderUniforms::lightX/Y/Z):
    // vychozi (0, 0, 1) sviti od kamery, command SetLight ho zada ve svete a
    // osvetleni pak na kamere nezavisi (backlog Funkce-17). Plocha natocena
    // licem ke svetlu je plne osvetlena, plocha odvracena dostane jen ambient.
    //
    // Normala je zatim per trojuhelnik, takze cela prace probehne v setup()
    // a shade() vraci konstantu - per-pixel cena je stejna jako u ShaderSolid.
    // Az MeshData dostane per-vertex normaly, vznikne SmoothLambert, ktery presune
    // vyhodnoceni do shade() nad interpolovanou normalou.
    struct ShaderLambert {

        // Pozn.: L je smer KE svetlu, ne smer, kterym svetlo leti. Drive tu
        // byl (0,0,-1) bez otoceni znamenka - svitilo se na odvracene plochy a
        // demo to obchazelo obracenym vinutim meshu (backlog Chyba-8).

        // difuzni rozsah: ambientni podlaha az plna barva
        static constexpr float kAmbient = kDefaultAmbient;
        static constexpr float kDiffuse = 1.0f;

        struct TriCtx {
            uint32_t shaded;
        };

        static GLIB_HD TriCtx setup(const TriangleInput& tri, const ShaderUniforms& uni) noexcept
        {
            float dotNL = tri.nx * uni.lightX + tri.ny * uni.lightY + tri.nz * uni.lightZ;
            if (dotNL < 0.0f) dotNL = 0.0f;
            if (dotNL > 1.0f) dotNL = 1.0f;

            const float I = uni.ambient + dotNL * (kDiffuse - uni.ambient);

            return { Core::Color(
                uint8_t(tri.color.r * I),
                uint8_t(tri.color.g * I),
                uint8_t(tri.color.b * I),
                tri.color.a
            ).toRGBA() };
        }

        static GLIB_HD uint32_t shade(const TriCtx& ctx, const PixelInput&, const ShaderUniforms&) noexcept
        {
            return ctx.shaded;
        }
    };

}
