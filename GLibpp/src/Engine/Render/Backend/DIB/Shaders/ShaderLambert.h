#pragma once

#include "FragmentShader.h"
#include <cstdint>

namespace GLibpp::Render {

    // Ploche Lambertovo stinovani: smerove svetlo ve view space,
    // intenzita = kAmbient + clamp(N.L, 0, 1) * (kDiffuse - kAmbient).
    //
    // N je normala trojuhelniku (B - A) x (C - A) ve view space - podle
    // konvence orientace (viz Mesh.h) miri z lice plochy ven. L je smer OD
    // POVRCHU KE SVETLU. Plocha natocena licem ke svetlu je tedy plne
    // osvetlena, plocha odvracena dostane jen ambient.
    //
    // Normala je zatim per trojuhelnik, takze cela prace probehne v setup()
    // a shade() vraci konstantu - per-pixel cena je stejna jako u ShaderSolid.
    // Az Mesh dostane per-vertex normaly, vznikne SmoothLambert, ktery presune
    // vyhodnoceni do shade() nad interpolovanou normalou.
    struct ShaderLambert {

        // Smer od povrchu ke svetlu, jednotkovy. Svetlo sviti od kamery: ta se
        // ve view space diva po -Z, takze ke svetlu (ke kamere) se jde po +Z.
        // Drive tu byl smer, kterym svetlo LETI (0,0,-1), bez otoceni znamenka
        // ve skalarnim soucinu - svitilo se tak na odvracene plochy a demo to
        // obchazelo obracenym vinutim meshu (backlog Chyba-8).
        static constexpr float kLightX = 0.0f;
        static constexpr float kLightY = 0.0f;
        static constexpr float kLightZ = 1.0f;

        // difuzni rozsah: ambientni podlaha az plna barva
        static constexpr float kAmbient = 0.2f;
        static constexpr float kDiffuse = 1.0f;

        struct TriCtx {
            uint32_t shaded;
        };

        static GLIB_HD TriCtx setup(const TriangleInput& tri, const ShaderUniforms&) noexcept
        {
            float dotNL = tri.nx * kLightX + tri.ny * kLightY + tri.nz * kLightZ;
            if (dotNL < 0.0f) dotNL = 0.0f;
            if (dotNL > 1.0f) dotNL = 1.0f;

            const float I = kAmbient + dotNL * (kDiffuse - kAmbient);

            return { Color(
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
