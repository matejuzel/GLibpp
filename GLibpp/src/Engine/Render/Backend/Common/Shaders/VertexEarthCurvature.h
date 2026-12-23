#pragma once

#include "VertexShader.h"
#include "VertexTransform.h"

namespace GLibpp::Render {

    // Zakriveni Zeme: vrchol klesne o bend * d^2 (Geometry::EarthCurvature).
    // Bez DrawList::setEarthCurvature je bend 0 a vysledek je presne
    // VertexTransform.
    //
    // Posouvaji se jen vrcholy, hrany mezi nimi zustanou rovne: trojuhelnik o
    // strane s je uprostred nad spravnou polohou nejvys o bend * s^2 / 4 (pro
    // stranu 1 km 2 cm). Normaly se nenataceji - na 50 km by to bylo pul stupne.
    struct VertexEarthCurvature {

        static GLIB_HD VertexPosition position(const VertexInput& in, const VertexUniforms& uni) noexcept
        {
            VertexPosition out = VertexTransform::position(in, uni);
            const Geometry::EarthCurvature& e = *uni.earth;
            const float drop = Geometry::earthDrop(e, out.viewX, out.viewY, out.viewZ);

            out.viewX -= e.upX * drop;
            out.viewY -= e.upY * drop;
            out.viewZ -= e.upZ * drop;

            out.clipX -= e.clipUpX * drop;
            out.clipY -= e.clipUpY * drop;
            out.clipZ -= e.clipUpZ * drop;
            out.clipW -= e.clipUpW * drop;
            return out;
        }

        static GLIB_HD VertexNormal normal(const VertexNormal& in, const VertexUniforms& uni) noexcept
        {
            return VertexTransform::normal(in, uni);
        }
    };

}
