#pragma once

#include <cstdint>
#include <vector>

namespace GLibpp::Render
{

    // Obsah targetu prekopirovany do pameti procesoru (GuardedBackend::targetRead).
    // Radky shora dolu, bez mezer. Naplnene je jen jedno z poli.
    struct TargetCopy
    {
        uint32_t width = 0;
        uint32_t height = 0;
        std::vector<uint32_t> color;   // 0xAARRGGBB
        std::vector<float> depth;      // 0 = near, 1 = far (nic nenakresleno), ve vsech backendech stejne

        bool empty() const noexcept
        {
            return color.empty() && depth.empty();
        }
    };

}
