#pragma once

#include "TextureData.h"

#include <cmath>
#include <cstdint>

namespace GLibpp::Assets {

    // Procedurální generátor textur - protějšek Geometry::MeshFactory.
    // Slouzi jako zaskok, nez je k dispozici skutecny asset: App nacita
    // soubor, kdyz existuje, jinak si texturu vygeneruje timhle.
    //
    // Sum je DLAZDICOVATELNY (mrizka se wrapuje modulo perioda), protoze
    // teren mapuje UV pres 1 a samplery delaji repeat - neperiodicky sum by
    // delal viditelne svy na kazdem opakovani.

    namespace detail {

        // deterministicky pseudonahodny float [0,1) z mrizkovych souradnic
        inline float texHash(uint32_t x, uint32_t y, uint32_t seed) noexcept
        {
            uint32_t h = seed + x * 0x9E3779B1u + y * 0x85EBCA77u;
            h ^= h >> 15; h *= 0x2545F491u;
            h ^= h >> 13; h *= 0x9E3779B1u;
            h ^= h >> 16;
            return float(h >> 8) * (1.0f / 16777216.0f);
        }

        inline float texSmoothstep(float t) noexcept { return t * t * (3.0f - 2.0f * t); }

        // hodnotovy sum s mrizkou wrapovanou na periodu -> bezesva dlazdice
        inline float texValueNoise(float x, float y, uint32_t period, uint32_t seed) noexcept
        {
            const float fx = std::floor(x);
            const float fy = std::floor(y);
            const uint32_t ix = uint32_t(int32_t(fx)) % period;
            const uint32_t iy = uint32_t(int32_t(fy)) % period;
            const uint32_t jx = (ix + 1u) % period;
            const uint32_t jy = (iy + 1u) % period;

            const float tx = texSmoothstep(x - fx);
            const float ty = texSmoothstep(y - fy);

            const float n00 = texHash(ix, iy, seed);
            const float n10 = texHash(jx, iy, seed);
            const float n01 = texHash(ix, jy, seed);
            const float n11 = texHash(jx, jy, seed);

            const float a = n00 + (n10 - n00) * tx;
            const float b = n01 + (n11 - n01) * tx;
            return a + (b - a) * ty;
        }

        // frakralni sum; perioda se s kazdou oktavou zdvojnasobi spolu
        // s frekvenci, takze dlazdicovatelnost zustava zachovana
        inline float texFractal(float u, float v, uint32_t basePeriod, uint32_t seed, int octaves) noexcept
        {
            float sum = 0.0f, amp = 1.0f, norm = 0.0f;
            uint32_t period = basePeriod;
            for (int o = 0; o < octaves; ++o) {
                sum += texValueNoise(u * float(period), v * float(period), period,
                                     seed + uint32_t(o) * 101u) * amp;
                norm += amp;
                amp *= 0.5f;
                period *= 2u;
            }
            return sum / norm;
        }

        inline uint8_t toByte(float v) noexcept
        {
            const float c = (v < 0.0f) ? 0.0f : (v > 1.0f ? 1.0f : v);
            return uint8_t(c * 255.0f);
        }

    }

    // Textura terenu: frakralni sum -> barevna rampa (hlina -> trava -> skala)
    // + jemny detail, ktery drzi strukturu i zblizka. Staticka (dynamic = false),
    // takze backend nad ni postavi RIP-mapy pro anizotropni filtraci.
    inline TextureData GenerateTerrainTexture(uint32_t width, uint32_t height, uint32_t seed)
    {
        TextureData tex;
        if (width == 0 || height == 0) return tex;

        tex.width = width;
        tex.height = height;
        tex.dynamic = false;
        tex.pixels.resize(size_t(width) * height);

        for (uint32_t y = 0; y < height; ++y) {
            for (uint32_t x = 0; x < width; ++x) {

                const float u = float(x) / float(width);
                const float v = float(y) / float(height);

                // velke plochy (typ povrchu) a jemny detail zvlast, aby textura
                // fungovala zblizka i z dalky (RIP urovne detail prumeruji pryc)
                const float region = detail::texFractal(u, v, 4u, seed, 4);
                const float grain = detail::texFractal(u, v, 32u, seed + 7777u, 3);

                // barevna rampa: tmava hlina -> trava -> vysusena zem -> skala
                float r, g, b;
                if (region < 0.42f) {
                    const float t = region / 0.42f;
                    r = 0.24f + t * 0.10f; g = 0.19f + t * 0.16f; b = 0.13f + t * 0.05f;
                }
                else if (region < 0.62f) {
                    const float t = (region - 0.42f) / 0.20f;
                    r = 0.34f - t * 0.06f; g = 0.35f + t * 0.09f; b = 0.18f - t * 0.02f;
                }
                else {
                    const float t = (region - 0.62f) / 0.38f;
                    r = 0.28f + t * 0.30f; g = 0.44f + t * 0.16f; b = 0.16f + t * 0.34f;
                }

                // detail moduluje jas (+-18 %) - drzi strukturu pri pohledu zblizka
                const float shade = 0.82f + grain * 0.36f;

                tex.pixels[size_t(y) * width + x] =
                    (uint32_t(255u) << 24)
                    | (uint32_t(detail::toByte(r * shade)) << 16)
                    | (uint32_t(detail::toByte(g * shade)) << 8)
                    | uint32_t(detail::toByte(b * shade));
            }
        }

        return tex;
    }

}
