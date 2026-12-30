#pragma once

#include <cstdint>

namespace GLibpp::Render
{

    // Ladici osa jako usecka na obrazovce. Bez zavislosti na zbytku enginu:
    // vkladaji ji i kernely CUDA. Pocita ji ProjectAxes.h.
    struct AxisLine
    {
        int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;   // pixely; konec na pravem nebo dolnim okraji viewportu lezi tesne za nim (x + width)
        uint32_t color = 0;                       // 0xAARRGGBB
    };

    inline constexpr uint32_t kMaxAxisLines = 3;

}
