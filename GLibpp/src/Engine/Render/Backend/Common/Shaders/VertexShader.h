#pragma once

#include "EarthCurvature.h"
#include "HostDevice.h"

#include <cmath>
#include <concepts>

namespace GLibpp::Render {

    // ---- vertex shadery (spolecne pro DIB i CUDA) ----
    //
    // Vertex shader urcuje, kam se vrchol meshe dostane. Stejne jako fragment
    // shader je to BEZSTAVOVA struct se statickymi funkcemi:
    //
    //     struct MujVertexShader {
    //         static VertexPosition position(const VertexInput& in, const VertexUniforms& uni) noexcept;
    //         static VertexNormal   normal(const VertexNormal& in, const VertexUniforms& uni) noexcept;
    //     };
    //
    // position se vola jednou na vrchol; vysledek musi zaviset JEN na
    // argumentech - orezavani si ho u DIB spocita znovu a sousedni
    // trojuhelniky se na nem musi shodnout na bit, jinak vznikne prasklina.
    // clip a view v nem musi popisovat tentyz bod. normal se vola jen pro meshe
    // s normalami, ktere kresli shader hladkeho osvetleni.
    //
    // Vyber: Assets::Material::vertexShader, jeden neprimy skok na kresleni
    // (DIB) nebo na davku (CUDA) - ve smycce pres vrcholy je shader inlinovany.
    //
    // Pridani shaderu = novy header v teto slozce + radek ve VertexShaderId +
    // radek v tabulce kazdeho backendu (GeometryPipelineDIB::vertexStage a
    // kVertexDispatch v RasterizerCUDA.cu; delku hlida static_assert). Kdyz
    // vrcholy posouva, musi o tom vedet i odrezani objektu mimo pohled
    // (DrawListReplay::Culling): dokud pro nej nema pravidlo, nic se
    // neodrezava, takze obraz je spravne, jen pomalejsi.
    // Dalsi parametry (cas, vitr) = dalsi pole ve VertexUniforms.

    // vrchol v souradnicich meshe
    struct VertexInput {
        float x, y, z, w;
    };

    // Konstanty jednoho kresleni. Matice po radcich (Mtx4::getRawData).
    struct VertexUniforms {
        const float* mvp;   // projekce * view * model
        const float* mv;    // view * model
        const Geometry::EarthCurvature* earth;
    };

    struct VertexPosition {
        float clipX, clipY, clipZ, clipW;   // pred perspektivnim delenim
        float viewX, viewY, viewZ;          // view space (plocha normala)
    };

    // normala: na vstupu v souradnicich meshe, na vystupu ve view space a
    // jednotkova; nulova = vrchol normalu nema
    struct VertexNormal {
        float x, y, z;
    };

    template <typename S>
    concept VertexShader = requires(const VertexInput& in, const VertexNormal& n, const VertexUniforms& uni)
    {
        { S::position(in, uni) } noexcept -> std::same_as<VertexPosition>;
        { S::normal(n, uni) } noexcept -> std::same_as<VertexNormal>;
    };

    // Normala matici modelu a pohledu. Nasobi se matici kofaktoru leve horni
    // casti 3x3 (inverzni transponovana krat determinant): zustane kolma i pri
    // meritku ruznem po osach a pri zrcadleni se otoci stejne jako plocha
    // normala, kterou backend pocita z transformovanych vrcholu.
    GLIB_HD VertexNormal transformNormal(const float* m, const VertexNormal& n) noexcept
    {
        const float x = (m[5] * m[10] - m[6] * m[9]) * n.x + (m[6] * m[8] - m[4] * m[10]) * n.y + (m[4] * m[9] - m[5] * m[8]) * n.z;
        const float y = (m[9] * m[2] - m[10] * m[1]) * n.x + (m[10] * m[0] - m[8] * m[2]) * n.y + (m[8] * m[1] - m[9] * m[0]) * n.z;
        const float z = (m[1] * m[6] - m[2] * m[5]) * n.x + (m[2] * m[4] - m[0] * m[6]) * n.y + (m[0] * m[5] - m[1] * m[4]) * n.z;
        const float length2 = x * x + y * y + z * z;
        if (!(length2 > 0.0f)) return { 0.0f, 0.0f, 0.0f };
        const float inv = 1.0f / sqrtf(length2);
        return { x * inv, y * inv, z * inv };
    }

}
