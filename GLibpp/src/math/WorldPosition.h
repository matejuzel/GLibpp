#pragma once

#include "Vec4.h"

#include <cmath>

// Poloha ve svete v double (Streaming-11). Float ma 35 km od pocatku krok 4 mm,
// 100 km 8 mm; kamera, ktera se po nem posouva, by se blizko veci chvela. Kreslit se
// da jen ve floatu: karta dostane polohu vuci pocatku (relativeTo), ktery hra drzi
// blizko kamery (Render::DrawList::setOrigin).
//
// Z bodu Vec4 vznikne sama, nic tim neztrati. Zpatky jen vyslovne: rounded() pro toho,
// komu float staci, na presne ceste se nejdriv odecita a prevadi az rozdil (relativeTo).
//
// Globalni typ jako Vec4. Obycejna hodnota, nic nehazi, nekontroluje ani nealokuje.
struct WorldPosition
{
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    WorldPosition() = default;
    WorldPosition(double x, double y, double z) : x(x), y(y), z(z) {}
    // bod; w se ignoruje
    WorldPosition(const Vec4& point) : x(point.x), y(point.y), z(point.z) {}

    // bod (w = 1) zaokrouhleny na float
    Vec4 rounded() const
    {
        return Vec4(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z), 1.0f);
    }

    // Tentyz bod (w = 1) mereny od origin.
    Vec4 relativeTo(const WorldPosition& origin) const
    {
        return Vec4(static_cast<float>(x - origin.x), static_cast<float>(y - origin.y), static_cast<float>(z - origin.z), 1.0f);
    }

    // Nejblizsi uzel krychlove mrizky s krokem step: pocatek kresleni, ktery se drzi u
    // kamery a pritom se nemeni kazdy snimek. Nekladny nebo neplatny krok = pocatek sveta.
    WorldPosition snapped(double step) const
    {
        if (!(step > 0.0) || !std::isfinite(step))
        {
            return {};
        }
        return { std::round(x / step) * step, std::round(y / step) * step, std::round(z / step) * step };
    }

    bool isFinite() const
    {
        return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
    }

    // posun o smer (w = 0); zpet se zapornym smerem
    friend WorldPosition operator+(const WorldPosition& from, const Vec4& offset)
    {
        return { from.x + offset.x, from.y + offset.y, from.z + offset.z };
    }

    // rozdil dvou bodu je smer (w = 0), zaokrouhleny az po odecteni
    friend Vec4 operator-(const WorldPosition& to, const WorldPosition& from)
    {
        return Vec4(static_cast<float>(to.x - from.x), static_cast<float>(to.y - from.y), static_cast<float>(to.z - from.z), 0.0f);
    }

    // Je Vec4 bod, nebo smer? Rekni to: to - WorldPosition(bod), nebo from + smer * -1.
    friend Vec4 operator-(const WorldPosition& to, const Vec4& from) = delete;

    friend bool operator==(const WorldPosition&, const WorldPosition&) = default;

    // skryty friend, viz konvence interpolace ve Vec4.h
    friend WorldPosition Lerp(const WorldPosition& a, const WorldPosition& b, float t)
    {
        return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t };
    }
};
