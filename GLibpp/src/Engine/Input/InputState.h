#pragma once

#include "Keyboard.h"
#include "Mouse.h"
#include "RacingWheel.h"
#include "TextInput.h"

namespace GLibpp::Input
{

    // Vstup, ktery hostitel predava hre: klavesnice, mys a herni volant.
    // Klavesnici, mys a psany text zapisuje vlakno okna, volant vlakno ovladace; logika
    // vse na zacatku kazdeho kroku zmrazi a hra ho v kroku jen cte
    // (Host::LogicStep::input).
    struct InputState
    {
        Keyboard keyboard;
        Mouse mouse;
        RacingWheel wheel;
        TextInput text;
    };

}
