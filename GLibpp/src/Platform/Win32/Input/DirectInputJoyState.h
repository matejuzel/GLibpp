#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#ifndef DIRECTINPUT_VERSION
#define DIRECTINPUT_VERSION 0x0800
#endif
#include <dinput.h>

#include "AxisMapping.h"
#include "ControllerSession.h"

#include <array>
#include <cstdint>

// Prevod stavu DirectInputu na obecne cteni ovladace. Vklada ho jen
// ControllerDirectInput.cpp a testy - <dinput.h> se tak nedostane do
// hlavicek, ktere vklada hostitel.

namespace GLibpp::Platform
{

    // Rozsah jedne osy, jak ho zarizeni hlasi (DIPROP_RANGE); present = osu ma.
    struct DirectInputAxisRange
    {
        bool present = false;
        int32_t min = 0;
        int32_t max = 0;
    };

    // Ktera polozka DIJOYSTATE2 je ktera osa Input::ControllerAxis (v jejim poradi).
    // (const, ne constexpr: DIJOFS_* jsou makra s pretypovanim ukazatele)
    inline const std::array<DWORD, Input::kControllerAxisCount> kJoyStateAxisOffsets = {
        DIJOFS_X, DIJOFS_Y, DIJOFS_Z, DIJOFS_RX, DIJOFS_RY, DIJOFS_RZ, DIJOFS_SLIDER(0), DIJOFS_SLIDER(1)
    };

    // DIJOYSTATE2 -> osy -1..1 a drzena tlacitka. Osa, kterou zarizeni nema,
    // je 0; tlacitko je drzene, kdyz ma nastaveny horni bit (0x80).
    inline Input::ControllerReading readingFromJoyState(const DIJOYSTATE2& js,
        const std::array<DirectInputAxisRange, Input::kControllerAxisCount>& ranges) noexcept
    {
        const std::array<LONG, Input::kControllerAxisCount> raw = {
            js.lX, js.lY, js.lZ, js.lRx, js.lRy, js.lRz, js.rglSlider[0], js.rglSlider[1]
        };

        Input::ControllerReading out;
        for (size_t a = 0; a < Input::kControllerAxisCount; ++a)
        {
            out.axes[a] = ranges[a].present
                ? Input::normalizeAxis(static_cast<int32_t>(raw[a]), ranges[a].min, ranges[a].max)
                : 0.0f;
        }
        for (size_t b = 0; b < Input::kControllerButtonCount; ++b)
        {
            if (js.rgbButtons[b] & 0x80)
            {
                out.down[b / 64] |= uint64_t(1) << (b % 64);
            }
        }
        return out;
    }

}
