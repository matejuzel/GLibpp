#pragma once

#include "FragmentShader.h"
#include <concepts>
#include <cstdint>

namespace GLibpp::Render
{

    // Pruhledne michani (Assets::Material::blend, backlog Funkce-34): barva
    // shaderu se smicha s tim, co uz v obraze je, podle sve alfy
    // (src * a + dst * (1 - a)); hloubka se testuje "mensi nebo rovno" a
    // nezapisuje se. Rovno je zamer: vrstvy terenu lezi presne na zakladni
    // plose (bitove stejne vrcholy, tataz cesta vypoctu hloubky), takze test
    // "mensi nebo rovno" je pusti. Na poradi zalezi - pruhledne kresleni patri
    // po nepruhlednem a v poradi vrstev (zapecena sada to drzi sama).
    //
    // Obal shaderu jako Fogged a AlphaTested: barvu pocita Shader beze zmeny,
    // rasterizer podle hasBlend misto zapisu barvu smicha (if constexpr -
    // ostatni kresleni za to nic neplati).
    template <FragmentShader Shader>
    struct Blended
    {
        using TriCtx = typename Shader::TriCtx;
        static constexpr bool kBlend = true;

        static GLIB_HD TriCtx setup(const TriangleInput& tri, const ShaderUniforms& uni) noexcept
        {
            return Shader::setup(tri, uni);
        }

        static GLIB_HD uint32_t shade(const TriCtx& ctx, const PixelInput& px, const ShaderUniforms& uni) noexcept
        {
            return Shader::shade(ctx, px, uni);
        }
    };

    // Ma shader michani?
    template <typename S>
    constexpr bool hasBlend() noexcept
    {
        if constexpr (requires { { S::kBlend } -> std::convertible_to<bool>; })
        {
            return S::kBlend;
        }
        else
        {
            return false;
        }
    }

    // src pres dst podle alfy src; alfa vysledku zustava alfou dst (obraz je nepruhledny)
    GLIB_HD uint32_t blendOver(uint32_t dst, uint32_t src) noexcept
    {
        const uint32_t a = src >> 24;
        const uint32_t mixed = lerpARGB(dst, src, a + (a >> 7));   // 255 -> 256
        return (dst & 0xFF000000u) | (mixed & 0x00FFFFFFu);
    }

}
