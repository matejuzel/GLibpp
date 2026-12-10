#pragma once

#include "Keyboard.h"
#include "Mouse.h"

namespace GLibpp::Core {

    // Vstup, ktery hostitel predava hre: klavesnice a mys. Zapisuje do nej
    // vlakno okna, logika ho na zacatku kazdeho kroku zmrazi a hra ho v kroku
    // jen cte (Host::LogicStep::input).
    struct Input {
        Keyboard keyboard;
        Mouse mouse;
    };

}
