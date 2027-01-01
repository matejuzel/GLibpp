#pragma once

#include "Material.h"

#include <algorithm>
#include <cmath>

namespace GLibpp::Render
{

    // Jak se kresli posunuty povrch (Assets::Material::displacement, Funkce-57);
    // plati pro dalsi kresleni ve snimku (DrawList::setDisplacement). Vzdalenosti
    // jsou ve svetovych jednotkach od kamery, i kdyz se kresli mapa stinu.
    struct Displacement
    {
        // Nasobek posunu z materialu, 0 az kLargestScale; 0 = puvodni povrch, nic nestoji.
        float scale = 1.0f;

        // Kam az se povrch posouva; od pulky vyzniva do ztracena. Dal se nedeli.
        float reach = 30.0f;

        // Nejkratsi hrana, na kterou se trojuhelniky deli. Plati v prvni osmine
        // dosahu, dal se prodluzuje se vzdalenosti. Polovicni = ctyrikrat vic trojuhelniku.
        float finest = 0.08f;

        static constexpr float kLargestScale = Assets::Material::kLargestDisplacementScale;
        static constexpr float kShortestEdge = 0.001f;

        // Hodnoty v mezich; s necim nekonecnym nebo s dosahem, ktery neni kladny, se povrch neposouva.
        Displacement checked() const noexcept
        {
            const bool valid = std::isfinite(scale) && std::isfinite(reach) && std::isfinite(finest) && reach > 0.0f;
            if (!valid)
            {
                return { .scale = 0.0f };
            }
            return { .scale = std::clamp(scale, 0.0f, kLargestScale), .reach = reach, .finest = std::max(finest, kShortestEdge) };
        }
    };

}
