#pragma once

#include "Keyboard.h"
#include "Mouse.h"
#include "RacingWheel.h"

namespace GLibpp::Core {

    // Vstup, ktery hostitel predava hre: klavesnice, mys a herni volant.
    // Klavesnici a mys zapisuje vlakno okna, volant vlakno ovladace; logika
    // vse na zacatku kazdeho kroku zmrazi a hra ho v kroku jen cte
    // (Host::LogicStep::input).
    struct Input {
        Keyboard keyboard;
        Mouse mouse;
        RacingWheel wheel;
    };

}
