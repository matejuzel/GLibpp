#pragma once

#include "FragmentShader.h"
#include <cstdint>

namespace GLibpp::Render
{

    // Ploche Lambertovo stinovani: smerove svetlo,
    // intenzita po slozkach = ambient + clamp(N.L, 0, 1) * diffuse, nejvys 1
    // (lightOn; barvy z uniformu, vychozi bile svetlo s podlahou kAmbient).
    //
    // N je normala trojuhelniku (B - A) x (C - A) ve view space - podle
    // konvence orientace (viz MeshData.h) miri z lice plochy ven. L je smer OD
    // POVRCHU KE SVETLU ve view space z uniformu (ShaderUniforms::lightX/Y/Z):
    // vychozi (0, 0, 1) sviti od kamery, command SetLight ho zada ve svete a
    // osvetleni pak na kamere nezavisi (backlog Funkce-17). Plocha natocena
    // licem ke svetlu je plne osvetlena, plocha odvracena dostane jen ambient.
    //
    // Normala je per trojuhelnik, takze cela prace probehne v setup() a
    // shade() vraci konstantu - per-pixel cena je stejna jako u ShaderSolid.
    // Pro obla telesa je ShaderSmoothLambert (normala interpolovana na pixel).
    struct ShaderLambert
    {

        // Pozn.: L je smer KE svetlu, ne smer, kterym svetlo leti. Drive tu
        // byl (0,0,-1) bez otoceni znamenka - svitilo se na odvracene plochy a
        // demo to obchazelo obracenym vinutim meshu (backlog Chyba-8).

        // difuzni rozsah: ambientni podlaha az plna barva
        static constexpr float kAmbient = kDefaultAmbient;
        static constexpr float kDiffuse = 1.0f;

        struct TriCtx
        {
            uint32_t shaded;
        };

        static GLIB_HD TriCtx setup(const TriangleInput& tri, const ShaderUniforms& uni) noexcept
        {
            const LightColor I = lightOn(uni, tri.nx * uni.lightX + tri.ny * uni.lightY + tri.nz * uni.lightZ);

            return { Core::Color(
                uint8_t(tri.color.r * I.r),
                uint8_t(tri.color.g * I.g),
                uint8_t(tri.color.b * I.b),
                tri.color.a
            ).toRGBA() };
        }

        static GLIB_HD uint32_t shade(const TriCtx& ctx, const PixelInput&, const ShaderUniforms&) noexcept
        {
            return ctx.shaded;
        }
    };

}
