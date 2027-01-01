#pragma once

#include "HostDevice.h"
#include "Mtx4.h"
#include "Vec4.h"
#include "VertexEarthCurvature.glsl.h"
#include "VertexEarthCurvature.hlsl.h"
#include "VertexShader.h"
#include "VertexTransform.h"

#include <cmath>

// Zakriveni Zeme s lomem svetla ve vzduchu: vlastni vertex shader terenu
// (backlog Funkce-22, od Funkce-26 mimo engine).
//
// Bod ve vodorovne vzdalenosti d od kamery lezi proti rovine, ve ktere je svet
// postaveny, niz o d^2 / (2R). Paprsek se ale ve vzduchu ohyba k zemi, takze
// ho je videt vys - jako by Zeme mela polomer R / (1 - k); k je koeficient
// refrakce, bezne 0,13. Dohromady
//     pokles = bend * d^2,   bend = (1 - k) / (2R)
// Pro 30 km je to 61 m, pro 50 km 171 m. Parabola misto kruznice: na 100 km se
// lisi o centimetry. Svet ma vysku v ose +Y.

inline constexpr float kEarthRadiusMeters = 6371000.0f;
inline constexpr float kStandardRefraction = 0.13f;

// Pokles na ctverec vzdalenosti. radius v jednotkach sveta; nula, zaporny nebo
// neplatny = rovna zem (0). refraction se orizne na 0..1 (0 = bez vzduchu, 1 =
// lom zakriveni presne vyrovna).
inline float earthBend(float radius = kEarthRadiusMeters, float refraction = kStandardRefraction) noexcept
{
    const float k = refraction > 0.0f ? (refraction < 1.0f ? refraction : 1.0f) : 0.0f;   // NaN -> 0
    const float bend = radius > 0.0f ? (1.0f - k) / (2.0f * radius) : 0.0f;
    return std::isfinite(bend) ? bend : 0.0f;
}

// Posouvaji se jen vrcholy, hrany mezi nimi zustanou rovne: trojuhelnik o
// strane s je uprostred nad spravnou polohou nejvys o bend * s^2 / 4 (pro
// stranu 1 km 2 cm). Normaly se nenataceji - na 50 km by to bylo pul stupne.
struct VertexEarthCurvature
{

    struct Params
    {
        float bend = 0.0f;   // earthBend(); 0, zaporny nebo NaN = rovna zem
    };

    struct Block
    {
        float bend;
        float upX, upY, upZ;                        // jednotkovy smer nahoru ve view space
        float clipUpX, clipUpY, clipUpZ, clipUpW;   // tentyz smer v clip space
        float centerX, centerY, centerZ;            // odkud se meri vzdalenost, ve view space
    };

    // Smer nahoru se bere jen z rotace pohledu - pohled bez meritka, jaky dela Camera.
    static Block prepare(const Params& params, const Mtx4& view, const Mtx4& projection) noexcept
    {
        const Vec4 up = view * Vec4(0.0f, 1.0f, 0.0f, 0.0f);
        const Vec4 clip = projection * Vec4(up.x, up.y, up.z, 0.0f);
        return { params.bend > 0.0f ? params.bend : 0.0f, up.x, up.y, up.z, clip.x, clip.y, clip.z, clip.w,
            0.0f, 0.0f, 0.0f };   // od kamery
    }

    // Pokles bodu zadaneho polohou ve view space.
    static GLIB_HD float drop(const Block& b, float viewX, float viewY, float viewZ) noexcept
    {
        const float x = viewX - b.centerX;
        const float y = viewY - b.centerY;
        const float z = viewZ - b.centerZ;
        const float height = x * b.upX + y * b.upY + z * b.upZ;
        return b.bend * (x * x + y * y + z * z - height * height);
    }

    static GLIB_HD GLibpp::Assets::VertexPosition position(const GLibpp::Assets::VertexInput& in,
                                                           const GLibpp::Assets::VertexUniforms& uni, const Block& b) noexcept
    {
        GLibpp::Assets::VertexPosition out = GLibpp::Assets::VertexTransform::position(in, uni, {});
        const float d = drop(b, out.viewX, out.viewY, out.viewZ);

        out.viewX -= b.upX * d;
        out.viewY -= b.upY * d;
        out.viewZ -= b.upZ * d;

        out.clipX -= b.clipUpX * d;
        out.clipY -= b.clipUpY * d;
        out.clipZ -= b.clipUpZ * d;
        out.clipW -= b.clipUpW * d;
        return out;
    }

    // Vzdalenost je konvexni, takze nejvic klesne nektery roh obalky.
    static Vec4 sweep(const Vec4* viewCorners, const Block& b) noexcept
    {
        float most = 0.0f;
        for (int i = 0; i < 8; ++i)
        {
            const float d = drop(b, viewCorners[i].x, viewCorners[i].y, viewCorners[i].z);
            if (d > most)
            {
                most = d;
            }
        }
        return Vec4(-b.clipUpX * most, -b.clipUpY * most, -b.clipUpZ * most, -b.clipUpW * most);
    }

    static constexpr bool kDisplaceable = true;   // skaly se k tomu posouvaji (Material::displacement)
    static constexpr const char* kName = "zakriveni Zeme";
    static constexpr const GLibpp::Assets::GlslFile* kGlsl = &GLibpp::Assets::Glsl::VertexEarthCurvature_glsl;
    static constexpr const GLibpp::Assets::DxilVertexProgram* kHlsl = &GLibpp::Assets::Hlsl::VertexEarthCurvature_hlsl;
};

// Tataz zem, kdyz vrha stin: kresli se s pohledem slunce, proto potrebuje vedet,
// kde je kamera. Rovna by lezela nad kreslenou (na 7 km o 3 m) a ta by se od ni
// v blizsim, presnejsim pasmu stinu zatemnila v pravouhlem poli, ktere cestuje
// s kamerou.
struct VertexEarthCurvatureCaster : VertexEarthCurvature
{

    struct Params
    {
        float bend = 0.0f;   // earthBend()
        float viewerX = 0.0f;   // kamera ve svete
        float viewerY = 0.0f;
        float viewerZ = 0.0f;
    };

    static Block prepare(const Params& params, const Mtx4& view, const Mtx4& projection) noexcept
    {
        Block block = VertexEarthCurvature::prepare({ .bend = params.bend }, view, projection);
        const Vec4 center = view * Vec4(params.viewerX, params.viewerY, params.viewerZ, 1.0f);
        block.centerX = center.x;
        block.centerY = center.y;
        block.centerZ = center.z;
        return block;
    }

    static constexpr bool kCastsShadow = true;
    static constexpr bool kSteady = true;   // pri letu 150 m/s se bod 10 km daleko za 8 snimku pohne o 3 cm
    static constexpr const char* kName = "zakriveni Zeme ve stinu";
};
