#pragma once

namespace GLibpp::Render
{

    // Ambientni podlaha osvetleni (ShaderLambert, ShaderTexturedLit): plocha
    // odvracena od svetla ma tuto cast plne barvy. Hra ji muze zmenit druhym
    // parametrem DrawList::setLight (napr. podle denni doby).
    inline constexpr float kDefaultAmbient = 0.2f;

    // Barva a sila svetla (Funkce-39): kolik slozek R, G, B povrchu osvetli,
    // 1 = plna barva.
    struct LightColor
    {
        float r, g, b;
    };

    constexpr LightColor lightGray(float level) noexcept
    {
        return { level, level, level };
    }

    // slozky oriznute do 0..1, NaN = 0
    constexpr LightColor clampedLight(const LightColor& c) noexcept
    {
        const auto unit = [](float x) { return x >= 0.0f ? (x <= 1.0f ? x : 1.0f) : 0.0f; };
        return { unit(c.r), unit(c.g), unit(c.b) };
    }

}
