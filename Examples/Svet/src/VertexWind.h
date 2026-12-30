#pragma once

#include "HostDevice.h"
#include "Mtx4.h"
#include "Vec4.h"
#include "VertexShader.h"
#include "VertexTransform.h"
#include "VertexWind.glsl.h"
#include "VertexWind.hlsl.h"

#include <cmath>

// Vitr ve stromech (backlog Funkce-60).
//
// Model stoji korenem v pocatku a roste podel +Y, v metrech. Vrchol se posune
// jen vodorovne po vetru:
//   - kmen se naklani s druhou mocninou vysky a pomalu se vraci,
//   - co je dal od osy kmene (vetve), se houpe rychleji,
//   - a jeste rychleji se chveje; u osy nic, takze kmen se netrese.
// Faze se meni podel vetru, takze poryv lesem prochazi. Vlastni faze vetvi
// zavisi na miste v modelu.
//
// Posun zavisi jen na poloze ve svete, ne na kamere, proto smi strom vrhat
// stin i v pohybu. Vypocet je tri krat: tady, ve VertexWind.glsl a .hlsl.
struct VertexWind
{

    struct Params
    {
        float directionX = 1.0f;   // kam vitr fouka, vodorovne, jednotkove
        float directionZ = 0.0f;
        float strength = 0.0f;     // 0 = bezvetri, 1 = boure
        float gust = 0.0f;         // faze v radianech, 0..2 pi (phasesAt)
        float sway = 0.0f;
        float branch = 0.0f;
    };

    struct Block
    {
        float windX, windY, windZ;                    // smer vetru ve view space
        float along;                                  // poloha kamery podel vetru
        float clipX, clipY, clipZ, clipW;             // smer vetru v clip space
        float strength;
        float gust, sway, branch;
    };

    static constexpr bool kCastsShadow = true;
    static constexpr float kMostMeters = 1.6f;        // nejvetsi posun pri sile 1

    // Parametry pro cas v sekundach. Faze jsou zabalene do jedne otacky, at
    // pohyb neztrati presnost po dlouhem behu.
    static Params at(double seconds, float strength) noexcept
    {
        constexpr double kTurn = 6.283185307179586;
        return {
            .directionX = 0.8f,
            .directionZ = 0.6f,
            .strength = strength,
            .gust = static_cast<float>(std::fmod(seconds * 0.43, kTurn)),
            .sway = static_cast<float>(std::fmod(seconds * 1.35, kTurn)),
            .branch = static_cast<float>(std::fmod(seconds * 2.6, kTurn)),
        };
    }

    // pohled bez meritka, jaky dela Camera i mapa stinu
    static Block prepare(const Params& params, const Mtx4& view, const Mtx4& projection) noexcept
    {
        const Vec4 wind = view * Vec4(params.directionX, 0.0f, params.directionZ, 0.0f);
        const Vec4 clip = projection * Vec4(wind.x, wind.y, wind.z, 0.0f);
        const float along = -(view.at(0, 3) * wind.x + view.at(1, 3) * wind.y + view.at(2, 3) * wind.z);
        const float strength = params.strength > 0.0f ? std::fmin(params.strength, 1.0f) : 0.0f;   // NaN -> 0
        return { wind.x, wind.y, wind.z, along, clip.x, clip.y, clip.z, clip.w,
                 strength, params.gust, params.sway, params.branch };
    }

    // Posun po vetru v metrech, 0 az kMostMeters * strength.
    static GLIB_HD float push(const GLibpp::Assets::VertexInput& in, float along, const Block& b) noexcept
    {
        const float height = in.y > 0.0f ? in.y : 0.0f;
        const float outward = std::sqrt(in.x * in.x + in.z * in.z);
        const float place = in.x * 0.9f + in.y * 0.5f + in.z * 1.1f;
        const float gust = 0.65f + 0.35f * std::sin(b.gust - along * 0.05f);
        const float sway = 0.55f + 0.45f * std::sin(b.sway - along * 0.12f);
        const float branch = 0.5f + 0.5f * std::sin(b.branch + place);
        const float flutter = 0.5f + 0.5f * std::sin(b.branch * 3.0f + place * 4.0f);
        const float bend = height * height * 0.0035f * sway + outward * (0.05f * branch + 0.015f * flutter);
        const float most = bend < kMostMeters ? bend : kMostMeters;
        return b.strength * gust * most;
    }

    static GLIB_HD GLibpp::Assets::VertexPosition position(const GLibpp::Assets::VertexInput& in,
                                                           const GLibpp::Assets::VertexUniforms& uni, const Block& b) noexcept
    {
        GLibpp::Assets::VertexPosition out = GLibpp::Assets::VertexTransform::position(in, uni, {});
        const float along = b.along + out.viewX * b.windX + out.viewY * b.windY + out.viewZ * b.windZ;
        const float d = push(in, along, b);

        out.viewX += b.windX * d;
        out.viewY += b.windY * d;
        out.viewZ += b.windZ * d;

        out.clipX += b.clipX * d;
        out.clipY += b.clipY * d;
        out.clipZ += b.clipZ * d;
        out.clipW += b.clipW * d;
        return out;
    }

    static Vec4 sweep(const Vec4*, const Block& b) noexcept
    {
        const float most = kMostMeters * b.strength;
        return Vec4(b.clipX * most, b.clipY * most, b.clipZ * most, b.clipW * most);
    }

    static constexpr const char* kName = "vitr";
    static constexpr const GLibpp::Assets::GlslFile* kGlsl = &GLibpp::Assets::Glsl::VertexWind_glsl;
    static constexpr const GLibpp::Assets::DxilVertexProgram* kHlsl = &GLibpp::Assets::Hlsl::VertexWind_hlsl;
};
