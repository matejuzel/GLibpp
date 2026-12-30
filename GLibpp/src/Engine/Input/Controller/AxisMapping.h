#pragma once

#include <cstdint>

namespace GLibpp::Input
{

    // Prevody hodnot os herniho ovladace - ciste funkce bez stavu a bez
    // znalosti zarizeni.

    // Surova hodnota osy v rozsahu [min, max], jak ho hlasi zarizeni, na
    // -1..1: min -> -1, max -> +1, linearne mezi. Hodnota mimo rozsah se
    // orizne. Neplatny rozsah (max <= min) dava 0.
    inline float normalizeAxis(int32_t raw, int32_t min, int32_t max) noexcept
    {
        if (max <= min)
        {
            return 0.0f;
        }
        if (raw <= min)
        {
            return -1.0f;
        }
        if (raw >= max)
        {
            return 1.0f;
        }
        const double t = (double(raw) - double(min)) / (double(max) - double(min));
        return static_cast<float>(t * 2.0 - 1.0);
    }

    // Pasma zdvihu pedalu, ktera se orezou: chveni potenciometru v klidu
    // nesmi plynout a plne seslapnuti ma dat presne 1.
    inline constexpr float kPedalRestBand = 0.03f;  // prvni 3 % zdvihu od klidu -> 0
    inline constexpr float kPedalFullBand = 0.02f;  // posledni 2 % zdvihu -> 1

    // Poloha osy pedalu (-1..1) na zdvih 0..1: 0 = pusteny, 1 = seslapnuty.
    // restAtMax rika, kterym koncem osy hlasi zarizeni pusteny pedal (true:
    // +1, false: -1). Prvnich kPedalRestBand zdvihu je presne 0, poslednich
    // kPedalFullBand presne 1, mezi tim linearne. Hodnota mimo -1..1 se
    // orizne, NaN je 0.
    inline float pedalTravel(float axis, bool restAtMax) noexcept
    {
        if (!(axis == axis))
        {
            return 0.0f;  // NaN
        }
        if (axis < -1.0f)
        {
            axis = -1.0f;
        }
        if (axis > 1.0f)
        {
            axis = 1.0f;
        }

        const float travel = restAtMax ? (1.0f - axis) * 0.5f : (axis + 1.0f) * 0.5f;

        if (travel <= kPedalRestBand)
        {
            return 0.0f;
        }
        if (travel >= 1.0f - kPedalFullBand)
        {
            return 1.0f;
        }
        return (travel - kPedalRestBand) / (1.0f - kPedalRestBand - kPedalFullBand);
    }

}
