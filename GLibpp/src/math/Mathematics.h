#pragma once
#include <cmath>
#include <cstdint>
#include <bit>

// Volne matematicke funkce a konstanty enginu (GLibpp::Math). Typy Mtx4,
// Vec4 a Quaternion jsou zamerne globalni (Mtx4.h, Vec4.h, Quaternion.h).
// Vse je ciste: bez stavu, bez alokace, nic nehazi ani nekontroluje;
// smi se volat z libovolneho vlakna.
namespace GLibpp::Math {

    // Ludolfovo cislo v double; pro float static_cast<float>(pi)
    constexpr double pi = 3.14159265358979323846;

    // prevod stupnu na radiany a zpet (float i double)
    constexpr float deg2rad(float deg)
    {
        return deg * static_cast<float>(pi / 180.0);
    }
    constexpr double deg2rad(double deg)
    {
        return deg * pi / 180.0;
    }


    constexpr float rad2deg(float rad) 
    {
        return rad * static_cast < float>(180.0 / pi);
    }
    constexpr double rad2deg(double rad)
    {
        return rad * 180.0 / pi;
    }

    // Priblizne 1 / x bez deleni: odhad z bitu floatu a dve Newtonovy
    // iterace. Jen pro kladna normalni x; nula, zaporna, denormalni a
    // nekonecna cisla daji nesmysl. Presnost se nemerila (ladici
    // varianta s vypisem chyby je v App.h). Engine ji dnes nevola.
    inline float reciprocal(float x)
    {
        // rychlý odhad pomocí bit hacku
		float y = std::bit_cast<float>(0x7EF311C2 - std::bit_cast<uint32_t>(x));

        // dvě iterace NR
        y = y * (2.0f - x * y);
        y = y * (2.0f - x * y);

        return y;
    }

    // std::abs pro float (engine ji dnes nevola)
    inline float abs(float x) {
        return std::abs(x);
    }

};
