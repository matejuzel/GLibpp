#pragma once

#include "Fog.h"
#include "FragmentShader.h"

namespace GLibpp::Render
{

    // Obal fragment shaderu: vysledek shaderu Shader zahali mlhou
    // (ShaderUniforms::fog, vypocet ve Fog.h). Backend ma kazdy shader v
    // tabulce dvakrat, bez obalu a s nim, a vybira podle toho, jestli je mlha
    // zapnuta - kresleni bez mlhy za ni nic neplati.
    // Cena s mlhou: deleni, odmocnina a exponenciela na pixel, podle vysky
    // jeste druha exponenciela a deleni.
    template <FragmentShader Shader>
    struct Fogged
    {
        using TriCtx = typename Shader::TriCtx;

        static GLIB_HD TriCtx setup(const TriangleInput& tri, const ShaderUniforms& uni) noexcept
        {
            return Shader::setup(tri, uni);
        }

        static GLIB_HD uint32_t shade(const TriCtx& ctx, const PixelInput& px, const ShaderUniforms& uni) noexcept
        {
            const uint32_t surface = Shader::shade(ctx, px, uni);
            const uint32_t weight = uint32_t(fogAmount(uni.fog, px.x, px.y, px.invW) * 256.0f + 0.5f);
            const uint32_t mixed = lerpARGB(surface, uni.fog.color, weight);
            return (surface & 0xFF000000u) | (mixed & 0x00FFFFFFu);   // alfa povrchu zustava
        }
    };

}
