#pragma once

#include "Mathematics.h"
#include "Vec4.h"

#include <algorithm>
#include <cmath>

// Rozhlizeni mysi kolem auta (Funkce-21): o kolik je kamera pootocena od
// sve polohy za autem. Dokud hrac mysi nepohne, je odchylka presne nulova a
// pohled je stejny, jako by rozhlizeni nebylo. Po kReturnDelay vterinach bez
// pohybu mysi se odchylka plynule vraci k nule.
//
// Obycejna hodnota ve stavu dema (Scene); meni ji jen krok logiky.
struct OrbitLook
{

    static constexpr float kRadiansPerCount = 0.0022f;   // citlivost, stejna jako v Tatrach a ve Svete
    static constexpr float kReturnDelay = 3.0f;          // s bez pohybu mysi, nez se pohled zacne vracet
    static constexpr float kReturnRamp = 2.0f;           // s, za kterou se navrat rozjede naplno
    static constexpr float kReturnRate = 1.2f;           // 1/s, rychlost navratu po rozjezdu
    static constexpr float kMinElevation = 0.03f;        // rad nad vodorovnou - kamera zustane nad cilem pohledu
    static constexpr float kMaxElevation = 1.4f;         // rad - kousek pod kolmym pohledem shora

    float yaw = 0.0f;     // rad, kladne = pohled doprava; vzdy v <-pi, pi>
    float pitch = 0.0f;   // rad, pricte se k vysce kamery nad obzorem (kladne = kamera vys)
    float idle = 0.0f;    // s od posledniho pohybu mysi

    bool isActive() const
    {
        return yaw != 0.0f || pitch != 0.0f;
    }

    // Jeden krok: motionX / motionY je pohyb mysi (counts, x doprava, y dolu).
    void update(int motionX, int motionY, float dt)
    {
        if (motionX != 0 || motionY != 0)
        {
            // zpet do jedne otacky - navrat pak jde vzdy kratsi cestou
            yaw = std::remainder(yaw + static_cast<float>(motionX) * kRadiansPerCount, 2.0f * static_cast<float>(GLibpp::Math::pi));
            pitch += static_cast<float>(motionY) * kRadiansPerCount;
            idle = 0.0f;
            return;
        }
        if (!isActive())
        {
            return;
        }

        idle += dt;
        if (idle <= kReturnDelay)
        {
            return;
        }

        const float speed = kReturnRate * (std::min)((idle - kReturnDelay) / kReturnRamp, 1.0f);
        const float keep = std::exp(-speed * dt);
        yaw *= keep;
        pitch *= keep;
        if (std::fabs(yaw) < 1e-3f && std::fabs(pitch) < 1e-3f)
        {
            yaw = pitch = 0.0f;
        }
    }

    // Kam patri kamera, ktera by bez rozhlizeni stala v position a divala se
    // na target: tatez vzdalenost od target, pootocena o yaw a pitch. Vysku
    // drzi v mezich kMinElevation az kMaxElevation a pitch podle nich zkrati,
    // aby se za mezi nenabiral dalsi pohyb. Stoji-li kamera za mezi uz bez
    // rozhlizeni (rychle couvani), mez se posune k ni.
    // Zname omezeni: snimek mezi dvema kroky kameru lerpuje po primce, ne po
    // kruznici; pri svihu o desitky stupnu za jeden krok se k autu priblizi.
    Vec4 place(const Vec4& position, const Vec4& target)
    {
        if (!isActive())
        {
            return position;
        }

        const Vec4 offset = position - target;
        const float flat = std::hypot(offset.x, offset.z);
        const float distance = std::hypot(flat, offset.y);
        if (flat == 0.0f)
        {
            return position;   // pohled presne shora nema smer
        }

        const float base = std::atan2(offset.y, flat);
        const float elevation = std::clamp(base + pitch, (std::min)(kMinElevation, base), (std::max)(kMaxElevation, base));
        pitch = elevation - base;

        // pohled doprava = kamera jede kolem auta pri pohledu shora po smeru
        // hodinovych rucicek, tedy otoceni o -yaw kolem svisle osy
        const float c = std::cos(yaw), s = std::sin(yaw);
        const float x = offset.x / flat, z = offset.z / flat;
        const float ring = distance * std::cos(elevation);
        return target + Vec4((c * x - s * z) * ring, distance * std::sin(elevation), (s * x + c * z) * ring, 0.0f);
    }
};
