#pragma once

#include "TextureData.h"
#include "ValueNoise.h"

#include <algorithm>
#include <cstdint>

namespace GLibpp::Assets
{

    // Procedurální generátor textur - protějšek Geometry::MeshFactory.
    // Slouzi jako zaskok, nez je k dispozici skutecny asset: App nacita
    // soubor, kdyz existuje, jinak si texturu vygeneruje timhle.
    //
    // Sum je DLAZDICOVATELNY (mrizka se wrapuje modulo perioda), protoze
    // teren mapuje UV pres 1 a samplery delaji repeat - neperiodicky sum by
    // delal viditelne svy na kazdem opakovani.

    namespace detail
    {

        // frakralni sum; perioda se s kazdou oktavou zdvojnasobi spolu
        // s frekvenci, takze dlazdicovatelnost zustava zachovana
        inline float texFractal(float u, float v, uint32_t basePeriod, uint32_t seed, int octaves) noexcept
        {
            float sum = 0.0f;
            float amplitudeSum = 0.0f;
            float amplitude = 1.0f;
            uint32_t period = basePeriod;
            for (int octave = 0; octave < octaves; ++octave)
            {
                const uint32_t octaveSeed = seed + uint32_t(octave) * 101u;
                sum += Math::valueNoise(u * float(period), v * float(period), octaveSeed, period) * amplitude;
                amplitudeSum += amplitude;
                amplitude *= 0.5f;
                period *= 2u;
            }
            return sum / amplitudeSum;
        }

        inline uint8_t toByte(float component) noexcept
        {
            return uint8_t(std::clamp(component, 0.0f, 1.0f) * 255.0f);
        }

    }

    // Textura terenu: frakralni sum -> barevna rampa (hlina -> trava -> skala)
    // + jemny detail, ktery drzi strukturu i zblizka. Staticka (dynamic = false),
    // takze backend nad ni postavi RIP-mapy pro anizotropni filtraci.
    inline TextureData GenerateTerrainTexture(uint32_t width, uint32_t height, uint32_t seed)
    {
        TextureData tex;
        if (width == 0 || height == 0)
        {
            return tex;
        }

        tex.width = width;
        tex.height = height;
        tex.dynamic = false;
        tex.pixels.resize(size_t(width) * height);

        for (uint32_t y = 0; y < height; ++y)
        {
            for (uint32_t x = 0; x < width; ++x)
            {

                const float u = float(x) / float(width);
                const float v = float(y) / float(height);

                // velke plochy (typ povrchu) a jemny detail zvlast, aby textura
                // fungovala zblizka i z dalky (RIP urovne detail prumeruji pryc)
                const float region = detail::texFractal(u, v, 4u, seed, 4);
                const float grain = detail::texFractal(u, v, 32u, seed + 7777u, 3);

                // barevna rampa: tmava hlina -> trava -> vysusena zem -> skala
                float r;
                float g;
                float b;
                if (region < 0.42f)
                {
                    const float t = region / 0.42f;
                    r = 0.24f + t * 0.10f;
                    g = 0.19f + t * 0.16f;
                    b = 0.13f + t * 0.05f;
                }
                else if (region < 0.62f)
                {
                    const float t = (region - 0.42f) / 0.20f;
                    r = 0.34f - t * 0.06f;
                    g = 0.35f + t * 0.09f;
                    b = 0.18f - t * 0.02f;
                }
                else
                {
                    const float t = (region - 0.62f) / 0.38f;
                    r = 0.28f + t * 0.30f;
                    g = 0.44f + t * 0.16f;
                    b = 0.16f + t * 0.34f;
                }

                // detail moduluje jas (+-18 %) - drzi strukturu pri pohledu zblizka
                const float shade = 0.82f + grain * 0.36f;

                const uint32_t red = detail::toByte(r * shade);
                const uint32_t green = detail::toByte(g * shade);
                const uint32_t blue = detail::toByte(b * shade);
                tex.pixels[size_t(y) * width + x] = (255u << 24) | (red << 16) | (green << 8) | blue;
            }
        }

        return tex;
    }

}
