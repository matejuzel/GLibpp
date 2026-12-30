#pragma once

#include "HostDevice.h"
#include "Mtx4.h"
#include "Vec4.h"
#include "VertexShader.h"
#include "VertexTransform.h"
#include "VertexParticles.glsl.h"
#include "VertexParticles.hlsl.h"

#include <cmath>

// Castice mlhy, prachu, tristi a listi (backlog Funkce-61).
//
// Zdroj castic je hotovy mesh: kazda castice je obdelnik, jehoz ctyri vrcholy
// lezi v bode, kde castice vznika. Cely jeji zivot se spocita tady z casu, na
// procesoru se nic nesimuluje. Kdyz zivot skonci, zacne castice znovu.
// Vlastni hodnoty vrcholu (Geometry::MeshData::custom):
//   0, 1  roh obdelniku od stredu castice v metrech; natoci se ke kamere
//   2     faze zivota 0..1, at nevzniknou vsechny naraz
//   3     nahodne cislo castice 0..1 (smer, otoceni)
//
// Castice plynule vznika a mizi, i tesne u kamery a na konci dohledu. V OpenGL a
// Direct3D 12 pruhlednosti (opacity); DIB a CUDA ji neumi, tady se proto castice
// misto toho zmensuje. Jinak je vypocet stejny ve VertexParticles.glsl a .hlsl.
struct VertexParticles
{

    struct Params
    {
        float turn = 0.0f;                                        // cas v zivotech castice, 0..1
        float lifetime = 1.0f;                                    // s
        float velocityX = 0.0f, velocityY = 0.0f, velocityZ = 0.0f;   // m/s
        float spread = 0.0f;                                      // nahodna cast rychlosti, m/s
        float rise = 0.0f;                                        // zrychleni nahoru, m/s2
        float growth = 1.0f;                                      // kolikrat vetsi castice konci
        float spin = 0.0f;                                        // nejvetsi otaceni, rad/s; 0 = stoji svisle
        float reach = 100.0f;                                     // dal od kamery se nekresli, m
    };

    struct Block
    {
        float turn, lifetime, scaleX, scaleY;
        float velocityX, velocityY, velocityZ, spread;
        float rise, growth, spin, reach;
    };

    static Block prepare(const Params& params, const Mtx4&, const Mtx4& projection) noexcept
    {
        return { params.turn, params.lifetime, projection.at(0, 0), projection.at(1, 1),
                 params.velocityX, params.velocityY, params.velocityZ, params.spread,
                 params.rise, params.growth, params.spin, params.reach };
    }

    static GLIB_HD float clamped(float value) noexcept
    {
        const float positive = value > 0.0f ? value : 0.0f;
        return positive < 1.0f ? positive : 1.0f;
    }

    // -1 az 1
    static GLIB_HD float chance(float seed, float factor) noexcept
    {
        const float scaled = seed * factor;
        return 2.0f * (scaled - std::floor(scaled)) - 1.0f;
    }

    static GLIB_HD GLibpp::Assets::VertexPosition position(const GLibpp::Assets::VertexInput& in,
                                                           const GLibpp::Assets::VertexUniforms& uni, const Block& b) noexcept
    {
        const float turns = b.turn + in.custom[2];
        const float age = turns - std::floor(turns);
        const float seconds = age * b.lifetime;
        const float chanceX = chance(in.custom[3], 113.1f);
        const float chanceY = chance(in.custom[3], 271.7f);
        const float chanceZ = chance(in.custom[3], 419.3f);

        GLibpp::Assets::VertexInput moved = in;
        moved.x += (b.velocityX + chanceX * b.spread) * seconds;
        moved.y += (b.velocityY + chanceY * b.spread * 0.4f) * seconds + 0.5f * b.rise * seconds * seconds;
        moved.z += (b.velocityZ + chanceZ * b.spread) * seconds;
        GLibpp::Assets::VertexPosition out = GLibpp::Assets::VertexTransform::position(moved, uni, {});

        const float away = -out.viewZ;
        const float size = std::sqrt(in.custom[0] * in.custom[0] + in.custom[1] * in.custom[1]);
        const float visible = clamped(age * 4.0f) * clamped((1.0f - age) * 2.0f)
            * clamped((away - 0.4f) / (1.0f + size)) * clamped((b.reach - away) / (0.3f * b.reach));

        const float angle = b.spin > 0.0f ? chanceY * 3.14159f + chanceX * b.spin * seconds : 0.0f;
        const float s = std::sin(angle);
        const float c = std::cos(angle);
        const float scale = (1.0f + (b.growth - 1.0f) * age) * visible;
        const float cornerX = (in.custom[0] * c - in.custom[1] * s) * scale;
        const float cornerY = (in.custom[0] * s + in.custom[1] * c) * scale;
        out.viewX += cornerX;
        out.viewY += cornerY;
        out.clipX += b.scaleX * cornerX;
        out.clipY += b.scaleY * cornerY;
        return out;
    }

    static constexpr const char* kName = "castice";
    static constexpr const GLibpp::Assets::GlslFile* kGlsl = &GLibpp::Assets::Glsl::VertexParticles_glsl;
    static constexpr const GLibpp::Assets::DxilVertexProgram* kHlsl = &GLibpp::Assets::Hlsl::VertexParticles_hlsl;
};
