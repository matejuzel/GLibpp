#pragma once

#include <cmath>

namespace GLibpp::Assets
{

// Posun UV jednoho kresleni; vychozi zadny.
struct UvOffset
{
    float u = 0.0f;
    float v = 0.0f;
};

namespace detail
{

    // zlomkova cast, vzdy v <0, 1); neplatne cislo = 0
    inline float wrappedUv(double offset) noexcept
    {
        if (!std::isfinite(offset))
        {
            return 0.0f;
        }
        const float fraction = static_cast<float>(offset - std::floor(offset));
        return fraction < 1.0f ? fraction : 0.0f;   // zaokrouhleni na float smi dojit az k 1
    }

}

// Pohyb textury v case (Funkce-37): data materialu (Material::motion). Kresleni
// z nej a z casu (DrawList::setAnimationTime) dostane jediny posun UV, takze
// backendy o druzich pohybu nic nevedi a novy druh se pridava jen tady.
// Obycejna hodnota; posun a stridani obrazku se scitaji.
struct TextureMotion
{

    // Tekouci voda, lava: posun UV v opakovanich textury za sekundu. Kladny
    // posouva vzorkovane misto k vyssim U, V, obraz tedy jede opacne.
    float scrollU = 0.0f;
    float scrollV = 0.0f;

    // Stridani obrazku (ohen): textura je mrizka columns x rows stejne velkych
    // obrazku po radcich od UV (0, 0) a za sekundu se jich vystrida frameRate.
    // UV meshe maji lezet uvnitr prvniho obrazku. frameRate 0 nebo mrizka
    // mensi nez 1 = bez stridani. Filtrovana textura na kraji obrazku primicha
    // sousedni, obrazky proto maji mit prazdny okraj.
    int columns = 1;
    int rows = 1;
    float frameRate = 0.0f;

    // Hybe se vubec neco?
    bool moves() const noexcept
    {
        return scrollU != 0.0f || scrollV != 0.0f || frameRate != 0.0f;
    }

    // Posun UV v case seconds, obe slozky v <0, 1): textura se opakuje, cely
    // pocet opakovani nic nemeni a maly posun neztraci presnost ani po hodinach
    // behu. Bez pohybu a pro neplatny cas (NaN, nekonecno) presne 0; neplatna
    // rychlost vynuluje jen slozku, do ktere vstupuje, neplatny frameRate jen
    // stridani obrazku.
    UvOffset at(double seconds) const noexcept
    {
        if (!moves()) [[likely]]
        {
            return {};
        }

        double u = double(scrollU) * seconds;
        double v = double(scrollV) * seconds;
        const double frame = std::floor(double(frameRate) * seconds);
        if (frameRate != 0.0f && std::isfinite(frame) && columns >= 1 && rows >= 1)
        {
            const double perRow = columns;
            const double count = perRow * rows;
            const double index = frame - std::floor(frame / count) * count;   // i pro zaporny cas 0..count-1
            const double row = std::floor(index / perRow);
            u += (index - row * perRow) / perRow;
            v += row / rows;
        }
        return { detail::wrappedUv(u), detail::wrappedUv(v) };
    }
};

}
