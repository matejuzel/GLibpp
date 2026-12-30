#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")

#include <cstdint>

namespace GLibpp::Platform
{

    // Kompozitor Windows (DWM), ktery sklada okna na obrazovku; takt z nej berou
    // prezentery. Obnovovaci frekvence obrazovky, 0 = neznama. Libovolne vlakno.
    inline double compositorRefreshHz() noexcept
    {
        DWM_TIMING_INFO info{};
        info.cbSize = sizeof(info);
        if (FAILED(DwmGetCompositionTimingInfo(nullptr, &info)) || info.rateRefresh.uiDenominator == 0)
        {
            return 0.0;
        }
        return static_cast<double>(info.rateRefresh.uiNumerator) / info.rateRefresh.uiDenominator;
    }

    // Blokuje volajici vlakno po count kompozic (DwmFlush ceka do dalsi, vblank);
    // false = cekat nejde (nebo ne celou dobu).
    inline bool waitForCompositor(uint32_t count) noexcept
    {
        for (uint32_t i = 0; i < count; ++i)
        {
            if (FAILED(DwmFlush()))
            {
                return false;
            }
        }
        return true;
    }

}
