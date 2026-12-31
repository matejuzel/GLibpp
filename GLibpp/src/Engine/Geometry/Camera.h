#pragma once

#include "Vec4.h"
#include "Mtx4.h"
#include "Mathematics.h"
#include <cmath>

namespace GLibpp::Geometry
{

// Nejvetsi nearZ, pri kterem cela blizka rovina i s rohy lezi do vzdalenosti
// clearance od kamery. Kdyz je clearance skutecna vzdalenost nejblizsi plochy v
// miste, odkud se kresli (Physics::distanceToNearest), neni skrz ni videt. fovRad = svisly zorny uhel v radianech, aspect =
// sirka / vyska obrazu; vsechno kladne, fovRad pod pi. Cim mensi nearZ, tim
// hrubsi hloubka v dalce, proto clearance neber mensi, nez je potreba.
inline float nearPlaneFor(float clearance, float fovRad, float aspect) noexcept
{
    const float halfHeight = std::tan(fovRad * 0.5f);   // pro rovinu ve vzdalenosti 1
    const float halfWidth = halfHeight * aspect;
    return clearance / std::sqrt(1.0f + halfHeight * halfHeight + halfWidth * halfWidth);
}

// Kamera pohledu: kde stoji, kam se diva a s jakou projekci. Obycejna hodnota
// bez vlastnictvi a bez vazby na vlakno - kdo ji drzi, ten ji meni (demo ji
// nosi ve stavu hry a mezi kroky ji interpoluje pres Lerp, priklady ji
// sestavi kazdy snimek konstruktorem).
//
// Pohled se zadava cilem (konstruktor, lookAtFrom). Prime prirazeni do
// position cil neposune - posouva se pres lookAtFrom. Vektor "nahoru" se po
// lookAtFrom a Lerp dopocita ze svisle osy sveta, takze kamera nema naklon do
// strany; svisly pohled "nahoru" definovane nema (nekontroluje se).
//
// Projekce: fovRad = svisly zorny uhel v radianech, nearZ a farZ > 0 ve
// svetovych jednotkach, matici da projection. Kresli se s ni pres
// DrawList::setCamera.
// Neplatne hodnoty (cil v miste kamery, nearZ <= 0) se nekontroluji.
struct Camera
{
    // --- Data ---

public:
    Vec4 position;  // poloha ve svete (w = 1)
    float nearZ;
    float farZ;
    float fovRad;

    // Rovnobezna projekce: kolik jednotek sveta se vejde na vysku obrazu
    // (Mtx4::Orthographic), fovRad se pak nepouzije. 0 = perspektiva.
    float orthographicHeight = 0.0f;
private:
    Vec4 target; // bod, na ktery se kamera diva
    Vec4 up;     // smer "nahoru" pro LookAt


    // Tyz pohled v uhlech (radiany), aby sel interpolovat: yaw kolem svisle osy Y
    // od +X k +Z (atan2(z, x); opacne znamenko nez Mtx4::RotationY), pitch
    // kladny nahoru. Kazda zmena pohledu dopocita druhou podobu.
    float yaw;
    float pitch;
public:

    // --- Konstruktory ---

    // Poloha, cil i "nahoru" v pocatku, uhly a projekce nulove -
    // nepouzitelna, dokud se nenastavi.
    Camera() : yaw(0.0f), pitch(0.0f), fovRad(0.0f), nearZ(0.0f), farZ(0.0f) {}

    // Kamera v pos divajici se na tar s vektorem nahoru u (pohled je presne
    // LookAt(pos, tar, u), u se nedopocitava); fov je svisly zorny uhel v
    // radianech. Uhly yaw/pitch se dopocitaji pro Lerp.
    // tar se nesmi rovnat pos (smer by nebyl definovany).
    Camera(const Vec4& pos, const Vec4& tar, const Vec4& u, float fov, float nZ, float fZ)
        : position(pos), target(tar), up(u), fovRad(fov), nearZ(nZ), farZ(fZ)
    {
        // Při inicializaci přes LookAt parametry musíme dopočítat úhly yaw/pitch
        updateAnglesFromTarget();
    }

    // Matice pohledu (svet -> prostor kamery) pro DrawList::setView.
    Mtx4 calculateViewMatrix() const
    {
        return Mtx4::LookAt(position, target, up);
    }

    // Matice projekce pro DrawList::setProjection; aspect = sirka / vyska obrazu
    // (Render::Viewport::computeAspectRatio).
    Mtx4 projection(float aspect) const
    {
        if (orthographicHeight > 0.0f)
        {
            return Mtx4::Orthographic(orthographicHeight, aspect, nearZ, farZ);
        }
        return Mtx4::Perspective(fovRad, aspect, nearZ, farZ);
    }

    // Postavi kameru do pos a natoci ji na tar (kamera za autem v demu).
    // Dopocita yaw/pitch a "nahoru" ze svisle osy sveta. tar se nesmi rovnat
    // pos.
    void lookAtFrom(const Vec4& pos, const Vec4& tar)
    {
        position = pos;
        target = tar;
        updateAnglesFromTarget();
        updateTargetFromAngles();
    }

    Camera& operator=(const Camera& other) = default;

    // skryty friend nalezeny pres ADL - viz konvence interpolace ve Vec4.h.
    // Kamera ma jen Lerp: interpoluje se pozice a uhly yaw/pitch, zadna
    // orientacni baze se neslerpuje - drivejsi Slerp byl jen prejmenovany
    // Lerp (dve jmena pro jedno chovani), takze zmizel.
    friend Camera Lerp(const Camera& a, const Camera& b, float t)
    {
        Camera result;
        result.position = Lerp(a.position, b.position, t);

        // yaw se točí dokola (atan2 skáče na hranici +-pi) -> interpolace po nejkratší
        // cestě; jinak by kamera při přechodu hranice na jeden frame prosvištěla 2*pi
        constexpr float kTwoPi = static_cast<float>(2.0 * GLibpp::Math::pi);
        const float yawChange = std::remainder(b.yaw - a.yaw, kTwoPi);
        result.yaw = a.yaw + yawChange * t;

        result.pitch = a.pitch + (b.pitch - a.pitch) * t;
        result.fovRad = a.fovRad + (b.fovRad - a.fovRad) * t;
        result.nearZ = a.nearZ + (b.nearZ - a.nearZ) * t;
        result.farZ = a.farZ + (b.farZ - a.farZ) * t;
        // mezi perspektivou a rovnobeznou projekci se neprechazi, plati novejsi
        const bool bothOrthographic = a.orthographicHeight > 0.0f && b.orthographicHeight > 0.0f;
        result.orthographicHeight = bothOrthographic
            ? a.orthographicHeight + (b.orthographicHeight - a.orthographicHeight) * t
            : b.orthographicHeight;
        result.updateTargetFromAngles();
        return result;
    }

private:

    // --- Prepocet mezi uhly a cilem ---

    // cil a "nahoru" z polohy a uhlu yaw/pitch
    void updateTargetFromAngles()
    {
        // Sférické souřadnice -> Kartézské souřadnice (Forward vektor)
        Vec4 forward;
        forward.x = std::cos(yaw) * std::cos(pitch);
        forward.y = std::sin(pitch);
        forward.z = std::sin(yaw) * std::cos(pitch);
        forward.w = 0.0f;
        forward.normalize();

        // Target je prostě bod kousek před kamerou
        target = position + forward;

        // Up vektor (zde fixní world up, pro stabilní FPS kameru)
        // Pro náklony (Roll) by se muselo slerpovat i Up
        Vec4 worldUp(0.0f, 1.0f, 0.0f, 0.0f);
        Vec4 right = worldUp.cross(forward).normalized();
        up = forward.cross(right).normalized();
    }

    // uhly yaw/pitch ze smeru od polohy k cili (cil a "nahoru" nemeni)
    void updateAnglesFromTarget()
    {
        Vec4 dir = (target - position).normalized();
        pitch = std::asin(dir.y);
        yaw = std::atan2(dir.z, dir.x);
    }
};

}
