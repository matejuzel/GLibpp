#pragma once

#include <cmath>
#include <cstdint>

// Hodnotovy sum pro proceduralni teren (Geometry::MeshFactory) a textury
// (Assets::TextureFactory). Deterministicky z (x, y, seed), bez tabulek a bez
// stavu: stejny svet pri kazdem startu. Nic nehazi ani nealokuje, smi se
// volat z libovolneho vlakna.
namespace GLibpp::Math
{

    // pseudonahodna hodnota [0, 1) v uzlu mrizky
    inline float latticeHash(uint32_t x, uint32_t y, uint32_t seed) noexcept
    {
        uint32_t h = seed + x * 0x9E3779B1u + y * 0x85EBCA77u;
        h ^= h >> 15;
        h *= 0x2545F491u;
        h ^= h >> 13;
        h *= 0x9E3779B1u;
        h ^= h >> 16;
        return float(h >> 8) * (1.0f / 16777216.0f);
    }

    // hermitovsky prechod 0 -> 1 pro t z [0, 1], v krajich s nulovou smernici
    inline float smoothstep01(float t) noexcept
    {
        return t * t * (3.0f - 2.0f * t);
    }

    // Hodnotovy sum v bode (x, y): bilinearne mezi ctyrmi uzly mrizky, vahy pres
    // smoothstep (linearni by delaly viditelne kosoctverce). period > 0 mrizku
    // po tolika uzlech opakuje - bezesva dlazdice; 0 = neopakuje se.
    inline float valueNoise(float x, float y, uint32_t seed, uint32_t period = 0) noexcept
    {
        const float fx = std::floor(x);
        const float fy = std::floor(y);
        uint32_t x0 = uint32_t(int32_t(fx)), y0 = uint32_t(int32_t(fy));
        uint32_t x1 = x0 + 1u, y1 = y0 + 1u;
        if (period > 0)
        {
            x0 %= period;
            y0 %= period;
            x1 %= period;
            y1 %= period;
        }

        const float tx = smoothstep01(x - fx);
        const float ty = smoothstep01(y - fy);

        const float n00 = latticeHash(x0, y0, seed);
        const float n10 = latticeHash(x1, y0, seed);
        const float n01 = latticeHash(x0, y1, seed);
        const float n11 = latticeHash(x1, y1, seed);

        const float a = n00 + (n10 - n00) * tx;
        const float b = n01 + (n11 - n01) * tx;
        return a + (b - a) * ty;
    }

}
