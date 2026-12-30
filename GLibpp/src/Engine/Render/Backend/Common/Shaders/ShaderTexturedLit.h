#pragma once

#include "FragmentShader.h"
#include "ShaderLambert.h"
#include "RipMap.h"
#include <cstdint>

namespace GLibpp::Render
{

    // Texturovany povrch NASOBENY Lambertovou intenzitou - kombinace, kterou
    // potrebuje zem: bez osvetleni vypada texturovany teren jako placaty koberec,
    // protoze vzorkovana barva o tvaru plochy nic nerika. Presne tahle uprava je
    // predjimana v komentari u ShaderTextured ("modulace osvetlenim").
    //
    // Vzorkuje se anizotropne pres RIP-map urovne (jako ShaderTexturedAniso):
    // teren se dívá pod ostrym uhlem az k horizontu, coz je presne pripad, na
    // ktery jsou RIP-mapy delane - izotropni mip by dal do dalky rozmazanou kasi.
    //
    // Intenzita se pocita jednou na trojuhelnik v setup() (plocha normala,
    // stejne konstanty jako ShaderLambert) a v shade() uz jen nasobi vzorek -
    // per-pixel cena je tedy jeden multiply navic proti ShaderTexturedAniso.
    struct ShaderTexturedLit
    {

        struct TriCtx
        {
            uint32_t fallback;   // barva instance uz zeslabena osvetlenim

            // gradienty afinnich atributu v obrazovkovem prostoru (viz ShaderTexturedAniso)
            float aGx, aGy; // u/w
            float bGx, bGy; // v/w
            float cGx, cGy; // 1/w

            // Osvetleni trojuhelniku po slozkach (lightOn) v 8bit pevne radove carce
            // (0..256): nasobeni a posun je levnejsi nez float multiply na kanal
            uint32_t lightR8, lightG8, lightB8;
        };

        static GLIB_HD TriCtx setup(const TriangleInput& tri, const ShaderUniforms& uni) noexcept
        {
            // osvetleni: tytez konstanty, svetlo a vzorec jako ShaderLambert
            const float dotNL = tri.nx * uni.lightX
                        + tri.ny * uni.lightY
                        + tri.nz * uni.lightZ;
            const LightColor I = lightOn(uni, dotNL);

            TriCtx ctx{
                Core::Color(uint8_t(tri.color.r * I.r), uint8_t(tri.color.g * I.g),
                      uint8_t(tri.color.b * I.b), tri.color.a).toRGBA(),
                0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                uint32_t(I.r * 256.0f), uint32_t(I.g * 256.0f), uint32_t(I.b * 256.0f)
            };

            const float ex1 = tri.x1 - tri.x0, ey1 = tri.y1 - tri.y0;
            const float ex2 = tri.x2 - tri.x0, ey2 = tri.y2 - tri.y0;

            const float area2 = ex1 * ey2 - ex2 * ey1;
            if (area2 > -1e-6f && area2 < 1e-6f)
            {
                return ctx;
            }

            const float inv = 1.0f / area2;

            const ScreenGradient a = screenGradient(tri.u0 * tri.invW0, tri.u1 * tri.invW1,
                                                    tri.u2 * tri.invW2, ex1, ey1, ex2, ey2, inv);
            const ScreenGradient b = screenGradient(tri.v0 * tri.invW0, tri.v1 * tri.invW1,
                                                    tri.v2 * tri.invW2, ex1, ey1, ex2, ey2, inv);
            const ScreenGradient c = screenGradient(tri.invW0, tri.invW1, tri.invW2,
                                                    ex1, ey1, ex2, ey2, inv);

            ctx.aGx = a.dx;
            ctx.aGy = a.dy;
            ctx.bGx = b.dx;
            ctx.bGy = b.dy;
            ctx.cGx = c.dx;
            ctx.cGy = c.dy;
            return ctx;
        }

        static GLIB_HD uint32_t shade(const TriCtx& ctx, const PixelInput& px, const ShaderUniforms& uni) noexcept
        {
            return shadeKeepAlpha(ctx, px, uni) | 0xFF000000u;   // teren je nepruhledny
        }

        // Totez, ale alfa zustava alfou textury (bez textury alfou barvy
        // instance) - pro TexturedLitColored, ktery ji pouzije k michani.
        static GLIB_HD uint32_t shadeKeepAlpha(const TriCtx& ctx, const PixelInput& px, const ShaderUniforms& uni) noexcept
        {
            if (uni.texture == nullptr || uni.levelOffsets == nullptr || px.invW <= 0.0f)
            {
                return ctx.fallback;
            }

            // perspektivni korekce
            const float w = 1.0f / px.invW;
            float u = px.uOverW * w;
            float v = px.vOverW * w;

            // derivace skutecnych UV podle obrazovky (viz ShaderTexturedAniso)
            const float dudx = w * (ctx.aGx - u * ctx.cGx);
            const float dudy = w * (ctx.aGy - u * ctx.cGy);
            const float dvdx = w * (ctx.bGx - v * ctx.cGx);
            const float dvdy = w * (ctx.bGy - v * ctx.cGy);

            const float footprintU = absMax(dudx, dudy) * float(uni.textureWidth);
            const float footprintV = absMax(dvdx, dvdy) * float(uni.textureHeight);

            const uint32_t i = log2FloorClamped(footprintU, uni.levelsU - 1);
            const uint32_t j = log2FloorClamped(footprintV, uni.levelsV - 1);

            // wrap (repeat) do [0, 1) bez std::floor - viz ShaderTextured
            u -= float(int(u));
            if (u < 0.0f)
            {
                u += 1.0f;
            }
            v -= float(int(v));
            if (v < 0.0f)
            {
                v += 1.0f;
            }

            const uint32_t* level = uni.texture + uni.levelOffsets[size_t(j) * uni.levelsU + i];

            const uint32_t texel = bilinearSampleARGB(level,
                                                      ripLevelSize(uni.textureWidth, i),
                                                      ripLevelSize(uni.textureHeight, j),
                                                      u, v);

            // modulace osvetlenim po kanalech, alfa textury se nemeni (shade ji
            // pak prepise na nepruhlednou)
            const uint32_t r = (((texel >> 16) & 0xFFu) * ctx.lightR8) >> 8;
            const uint32_t g = (((texel >> 8) & 0xFFu) * ctx.lightG8) >> 8;
            const uint32_t b = ((texel & 0xFFu) * ctx.lightB8) >> 8;

            const uint32_t lit = (texel & 0xFF000000u) | (r << 16) | (g << 8) | b;
            if (uni.tint == 0xFFFFFFFFu) [[likely]]
            {
                return lit;
            }
            return tintARGB(lit, uni.tint);
        }

        // ladici odstin: kanal * kanal odstinu / 256 (jen R, G, B; alfa se nemeni)
        static GLIB_HD uint32_t tintARGB(uint32_t c, uint32_t tint) noexcept
        {
            const uint32_t r = (((c >> 16) & 0xFFu) * (((tint >> 16) & 0xFFu) + 1u)) >> 8;
            const uint32_t g = (((c >> 8) & 0xFFu) * (((tint >> 8) & 0xFFu) + 1u)) >> 8;
            const uint32_t b = ((c & 0xFFu) * ((tint & 0xFFu) + 1u)) >> 8;
            return (c & 0xFF000000u) | (r << 16) | (g << 8) | b;
        }
    };

}
