#pragma once

// Volne matematicke funkce a konstanty enginu (GLibpp::Math). Typy Mtx4,
// Vec4 a Quaternion jsou zamerne globalni (Mtx4.h, Vec4.h, Quaternion.h).
// Vse je ciste: bez stavu, bez alokace, nic nehazi ani nekontroluje;
// smi se volat z libovolneho vlakna.
namespace GLibpp::Math
{

    // Ludolfovo cislo v double; pro float static_cast<float>(pi)
    constexpr double pi = 3.14159265358979323846;

    // prevod stupnu na radiany (float i double) a zpet
    constexpr float deg2rad(float deg)
    {
        return deg * static_cast<float>(pi / 180.0);
    }

    constexpr double deg2rad(double deg)
    {
        return deg * pi / 180.0;
    }

    constexpr double rad2deg(double rad)
    {
        return rad * 180.0 / pi;
    }

}
