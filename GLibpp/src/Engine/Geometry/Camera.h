#pragma once

#include "Vec4.h"
#include "Mtx4.h"
#include <cmath>
#include <algorithm>

namespace GLibpp::Geometry {

// Kamera pohledu: kde stoji, kam se diva a s jakou projekci. Obycejna hodnota
// bez vlastnictvi a bez vazby na vlakno - kdo ji drzi, ten ji meni (demo ji
// nosi ve stavu hry a mezi kroky ji interpoluje pres Lerp, priklady ji
// sestavi kazdy snimek konstruktorem).
//
// Pohled se zadava bud cilem (konstruktor, lookAtFrom), nebo uhly (rotate):
// yaw je otoceni kolem svisle osy Y, meri se od +X k +Z (atan2(z, x); opacne
// znamenko nez Mtx4::RotationY), pitch je naklon nahoru (kladny) a dolu,
// oboji v radianech. Kamera drzi obe podoby a po kazde zmene pres
// konstruktor, rotate, move, lookAtFrom nebo Lerp dopocita tu druhou. Prime
// prirazeni do position cil neposune - posouva se pres move nebo
// lookAtFrom. Vektor "nahoru" se po rotate, move, lookAtFrom a Lerp
// dopocita ze svisle osy sveta, takze kamera nema naklon do strany; svisly
// pohled (pitch +-pi/2) "nahoru" definovane nema - hlida to jen rotate
// (omezi pitch na +-1,55).
//
// Projekci kamera jen nese (fovRad = svisly zorny uhel v radianech, nearZ a
// farZ > 0 ve svetovych jednotkach); matici si sklada volajici, napr.
// Mtx4::Perspective(camera.fovRad, aspect, camera.nearZ, camera.farZ).
// Neplatne hodnoty (cil v miste kamery, nearZ <= 0) se nekontroluji.
struct Camera {
    // --- Data ---

public:
    Vec4 position;  // poloha ve svete (w = 1)
    float nearZ;
    float farZ;
    float fovRad;
private:
    Vec4 target; // bod, na ktery se kamera diva
    Vec4 up;     // smer "nahoru" pro LookAt




    // Vnitřní stav pro snadné ovládání
    float yaw;   // Otáčení vlevo/vpravo (radiány)
    float pitch; // Otáčení nahoru/dolů (radiány)
public:

    // --- Konstruktory ---

    // Poloha, cil i "nahoru" v pocatku, uhly a projekce nulove -
    // nepouzitelna, dokud se nenastavi.
    Camera() : yaw(0.0f), pitch(0.0f), fovRad(0.0f), nearZ(0.0f), farZ(0.0f) {}

    // Kamera v pos divajici se na tar s vektorem nahoru u (pohled je presne
    // LookAt(pos, tar, u), u se nedopocitava); fov je svisly zorny uhel v
    // radianech. Uhly yaw/pitch se dopocitaji pro pozdejsi rotate a move.
    // tar se nesmi rovnat pos (smer by nebyl definovany).
    Camera(const Vec4& pos, const Vec4& tar, const Vec4& u, float fov, float nZ, float fZ)
        : position(pos), target(tar), up(u), fovRad(fov), nearZ(nZ), farZ(fZ)
    {
        // Při inicializaci přes LookAt parametry musíme dopočítat úhly yaw/pitch
        updateAnglesFromTarget();
    }

    // Matice pohledu (svet -> prostor kamery) pro DrawList::setView.
    Mtx4 calculateViewMatrix() const {
        return Mtx4::LookAt(position, target, up);
    }

    // --- Ovládání (pro Input systém) ---

    // Pootoci pohled o deltaYaw a deltaPitch radianu (napr. z posunu mysi).
    // Pitch se omezi na +-1,55 rad, aby se kamera nepreklopila pres svislici.
    // Cil i "nahoru" se dopocitaji z uhlu.
    void rotate(float deltaYaw, float deltaPitch) {
        yaw += deltaYaw;
        pitch += deltaPitch;

        // Omezení pohledu nahoru/dolů (ochrana před gimbal lockem v LookAt)
        pitch = std::clamp(pitch, -1.55f, 1.55f);

        updateTargetFromAngles();
    }

    // Posune kameru o direction ve SVETOVYCH souradnicich - ne relativne k
    // pohledu: (1, 0, 0) je vzdy +X sveta, at se kamera diva kamkoli. Smer
    // pohledu se nemeni, cil se posune s kamerou a "nahoru" se dopocita ze
    // svisle osy sveta (vlastni u z konstruktoru se tim zahodi).
    void move(const Vec4& direction) {
        position = position + direction;
        updateTargetFromAngles(); // Target se musí posunout s námi
    }

    // Postavi kameru do pos a natoci ji na tar (kamera za autem v demu).
    // Dopocita yaw/pitch a "nahoru" ze svisle osy sveta. tar se nesmi rovnat
    // pos.
    void lookAtFrom(const Vec4& pos, const Vec4& tar) {
        position = pos;
        target = tar;
        updateAnglesFromTarget();
        updateTargetFromAngles();
    }

    // --- Prepocet mezi uhly a cilem ---
    // Verejne jen proto, ze je tak kod napsany; volaji je ostatni cleny.
    // Hra je volat nepotrebuje - po konstruktoru, rotate, move i lookAtFrom
    // uz jsou obe podoby v souladu.

    // cil a "nahoru" z polohy a uhlu yaw/pitch
    void updateTargetFromAngles() {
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
    void updateAnglesFromTarget() {
        Vec4 dir = (target - position).normalized();
        pitch = std::asin(dir.y);
        yaw = std::atan2(dir.z, dir.x);
    }

    Camera& operator=(const Camera& other) = default;

    // skryty friend nalezeny pres ADL - viz konvence interpolace ve Vec4.h.
    // Kamera ma jen Lerp: interpoluje se pozice a uhly yaw/pitch, zadna
    // orientacni baze se neslerpuje - drivejsi Slerp byl jen prejmenovany
    // Lerp (dve jmena pro jedno chovani), takze zmizel.
    friend Camera Lerp(const Camera& a, const Camera& b, float t) {
        Camera res;
        res.position = Lerp(a.position, b.position, t);

        // yaw se točí dokola (atan2 skáče na hranici +-pi) -> interpolace po nejkratší
        // cestě; jinak by kamera při přechodu hranice na jeden frame prosvištěla 2*pi
        constexpr float kTwoPi = 6.283185307179586f;
        float dYaw = std::remainder(b.yaw - a.yaw, kTwoPi);
        res.yaw = a.yaw + dYaw * t;

        res.pitch = a.pitch + (b.pitch - a.pitch) * t;
        res.fovRad = a.fovRad + (b.fovRad - a.fovRad) * t;
        res.nearZ = a.nearZ + (b.nearZ - a.nearZ) * t;
        res.farZ = a.farZ + (b.farZ - a.farZ) * t;
        res.updateTargetFromAngles();
        return res;
    }
};

}
