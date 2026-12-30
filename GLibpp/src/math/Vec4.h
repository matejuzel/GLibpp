#pragma once
#include <cmath>

// Ctyrslozkovy vektor v homogennich souradnicich: bod ma w = 1 (Mtx4 ho
// posune), smer w = 0 (posun ho nemeni). Vychozi w = 1, tedy bod.
//
// POZOR: length, normalize, dot, soucet, rozdil a nasobeni pocitaji se
// VSEMI ctyrmi slozkami, vcetne w. Smerove vypocty (delka, normalizace,
// skalarni soucin) proto patri jen na vektory s w = 0 - bod Vec4(3, 4, 0)
// ma length() sqrt(26), ne 5. Rozdil dvou bodu ma w = 0 a je v poradku.
// cross naopak w ignoruje a vraci w = 0.
//
// Globalni typ (ne v GLibpp::Math) zamerne. Obycejna hodnota, nic nehazi
// ani nekontroluje (NaN projde dal), nealokuje; smi se pouzivat
// z libovolneho vlakna.
class Vec4
{
public:
    float x, y, z, w;

    // bod v pocatku (0, 0, 0, 1)
    Vec4() : x(0), y(0), z(0), w(1) {}
    // bez w = bod; smer se zapise s w = 0, napr. Vec4(0, 1, 0, 0)
    Vec4(float x, float y, float z = 0.0f, float w = 1.0f)
        : x(x), y(y), z(z), w(w)
    {
    }

    Vec4(int x, int y, int z = 0, int w = 1)
        : x(static_cast<float>(x)), y(static_cast<float>(y)), z(static_cast<float>(z)), w(static_cast<float>(w)) {}


    // delka pres vsechny ctyri slozky (viz POZOR vyse)
    float length() const;
    // Jednotkovy vektor stejneho smeru (vsechny ctyri slozky). Nulovy
    // vektor: normalized() a staticke normalize(v) vrati (0, 0, 0, 0),
    // normalize() na miste ho necha beze zmeny.
    Vec4 normalized() const;
    Vec4& normalize();
    // skalarni soucin vsech ctyr slozek
    static float dot(const Vec4& a, const Vec4& b);
    // vektorovy soucin xyz (pravotocivy), w se ignoruje, vysledek ma w = 0
    static Vec4 cross(const Vec4& a, const Vec4& b);
    static Vec4 normalize(const Vec4& v);

    // ciste, nemutuje *this - drivejsi mutujici verze (Vec4&) tise prepisovala
    // prijemce a rozbijela Gram-Schmidt retezce typu `up = fwd.cross(right)`
    Vec4 cross(const Vec4& v) const;

    // po slozkach vcetne w: bod + smer = bod, bod - bod = smer
    Vec4 operator+(const Vec4& o) const;
    Vec4 operator-(const Vec4& o) const;
    Vec4 operator*(float s) const;

    // Perspektivni deleni: x, y, z vydeli w a w nastavi na 1 (clip space ->
    // NDC). w = 0 da nekonecna nebo NaN - nekontroluje se.
    Vec4& divideW()
    {
        x /= w;
        y /= w;
        z /= w;
        w = 1.0f;
        return *this;
    }


    friend inline Vec4 cross(const Vec4& a, const Vec4& b)
    {
        return Vec4::cross(a, b);
    }

    // ---- interpolace ----
    // Konvence celeho projektu: Lerp/Slerp jsou skryte friend funkce nalezene
    // pres ADL, ne staticke metody. Volani je pak pro kazdy typ stejne
    // - Lerp(a, b, t) / Slerp(a, b, t) - takze retezec Scene -> Car -> Vec4
    // cte jednotne a genericky kod nemusi znat jmeno typu (viz CLAUDE.md).
    // "Skryty" = definovany uvnitr tridy, tedy nedohledatelny bezným lookupem
    // -> zadne znecisteni globalniho namespace, zadne kolize.

    // Linearni interpolace vsech ctyr slozek: a * (1 - t) + b * t; t mimo
    // 0..1 extrapoluje. Pro polohy (body) i obecne hodnoty.
    friend Vec4 Lerp(const Vec4& a, const Vec4& b, float t)
    {
        return a * (1.0f - t) + b * t;
    }


};


