#pragma once

#include "HostDevice.h"

namespace GLibpp::Geometry {

// Zakriveni Zeme s lomem svetla ve vzduchu, pripravene pro jeden pohled.
//
// Bod ve vodorovne vzdalenosti d od kamery lezi proti rovine, ve ktere je svet
// postaveny, niz o d^2 / (2R). Paprsek se ale ve vzduchu ohyba k zemi, takze
// ho je videt vys - jako by Zeme mela polomer R / (1 - k); k je koeficient
// refrakce, bezne 0,13. Dohromady
//     pokles = bend * d^2,   bend = (1 - k) / (2R)
// Pro 30 km je to 61 m, pro 50 km 171 m. Parabola misto kruznice: na 100 km se
// lisi o centimetry.
//
// Vychozi hodnota (bend = 0) = rovna zem. Sklada ji DeviceContext::earthCurvature.
struct EarthCurvature {
    float bend = 0.0f;

    // jednotkovy smer nahoru ve view space
    float upX = 0.0f, upY = 1.0f, upZ = 0.0f;

    // tentyz smer v clip space (projekce * (up, 0)): posun bodu o -h * up ve
    // view space je posun o -h * clipUp v clip space
    float clipUpX = 0.0f, clipUpY = 0.0f, clipUpZ = 0.0f, clipUpW = 0.0f;
};

// Pokles bodu zadaneho polohou ve view space (kamera je v pocatku).
GLIB_HD float earthDrop(const EarthCurvature& e, float x, float y, float z) noexcept
{
    const float height = x * e.upX + y * e.upY + z * e.upZ;
    return e.bend * (x * x + y * y + z * z - height * height);
}

}
