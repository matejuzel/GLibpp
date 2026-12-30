#pragma once

#include "FragmentShader.h"
#include <concepts>
#include <cstdint>

namespace GLibpp::Render
{

    // Alfa test (Assets::Material::alphaTest): pixel, kde ma textura alfu pod
    // kAlphaTestThreshold, se zahodi - nezapise barvu ani hloubku. Listi,
    // trava, ploty: obdelnik s pruhlednymi misty, ktere maji byt videt skrz.
    // Bez razeni (na rozdil od michani): co projde, je nepruhledne.
    inline constexpr uint32_t kAlphaTestThreshold = 128;

    // Pokryva pixel povrch? Vzorek nejblizsiho texelu nejpodrobnejsi urovne
    // (bez filtrace - testu staci a je levny; v dalce proto okraje listi
    // zrni). Bez textury je pokryto vsechno. Stejny vypocet UV jako
    // ShaderTextured (perspektivni korekce, opakovani textury).
    // Na CUDA se vola v hloubkovem predpruchodu i ve stinovani a oba musi
    // rozhodnout stejne: proto explicitni zaokrouhleni (__fmul_rn, __fsub_rn,
    // __fdiv_rn) - jinak by nvcc mohl kazdy kernel slouceni do FMA prelozit
    // jinak (stejny duvod jako evalPlane u hloubky).
    GLIB_HD float alphaMul(float a, float b) noexcept
    {
#if defined(__CUDA_ARCH__)
        return __fmul_rn(a, b);
#else
        return a * b;
#endif
    }

    GLIB_HD float alphaWrap(float t) noexcept
    {
#if defined(__CUDA_ARCH__)
        t = __fsub_rn(t, float(int(t)));
        if (t < 0.0f)
        {
            t = __fadd_rn(t, 1.0f);
        }
#else
        t -= float(int(t));
        if (t < 0.0f)
        {
            t += 1.0f;
        }
#endif
        return t;
    }

    GLIB_HD bool alphaCovers(const PixelInput& px, const ShaderUniforms& uni) noexcept
    {
        if (uni.texture == nullptr || px.invW <= 0.0f || uni.textureWidth == 0 || uni.textureHeight == 0)
        {
            return true;
        }

#if defined(__CUDA_ARCH__)
        const float w = __fdiv_rn(1.0f, px.invW);
#else
        const float w = 1.0f / px.invW;
#endif
        const float u = alphaWrap(alphaMul(px.uOverW, w));
        const float v = alphaWrap(alphaMul(px.vOverW, w));

        uint32_t x = uint32_t(alphaMul(u, float(uni.textureWidth)));
        uint32_t y = uint32_t(alphaMul(v, float(uni.textureHeight)));
        if (x >= uni.textureWidth)
        {
            x = uni.textureWidth - 1;
        }
        if (y >= uni.textureHeight)
        {
            y = uni.textureHeight - 1;
        }

        const uint32_t* level0 = uni.levelOffsets ? uni.texture + uni.levelOffsets[0] : uni.texture;
        return (level0[size_t(y) * uni.textureWidth + x] >> 24) >= kAlphaTestThreshold;
    }

    // Obal fragment shaderu s alfa testem. Barvu pocita Shader beze zmeny;
    // rasterizer se navic pred ZAPISEM hloubky zepta covers() (jen u shaderu,
    // ktere ho maji - hasAlphaTest, if constexpr, takze ostatni za nej nic
    // neplati). Barvu pocita shader filtrovane i z pruhlednych texelu, takze
    // okraj vyrezu muze mit lem barvy, kterou ma textura v pruhledne casti.
    // Backend ma kazdy shader v tabulce i s timto obalem (a s mlhou i bez).
    template <FragmentShader Shader>
    struct AlphaTested
    {
        using TriCtx = typename Shader::TriCtx;
        static constexpr bool kAlphaTest = true;

        static GLIB_HD TriCtx setup(const TriangleInput& tri, const ShaderUniforms& uni) noexcept
        {
            return Shader::setup(tri, uni);
        }

        static GLIB_HD uint32_t shade(const TriCtx& ctx, const PixelInput& px, const ShaderUniforms& uni) noexcept
        {
            return Shader::shade(ctx, px, uni);
        }

        static GLIB_HD bool covers(const PixelInput& px, const ShaderUniforms& uni) noexcept
        {
            return alphaCovers(px, uni);
        }
    };

    // Ma shader alfa test (covers)?
    template <typename S>
    constexpr bool hasAlphaTest() noexcept
    {
        if constexpr (requires { { S::kAlphaTest } -> std::convertible_to<bool>; })
        {
            return S::kAlphaTest;
        }
        else
        {
            return false;
        }
    }

}
