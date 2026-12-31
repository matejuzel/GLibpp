#pragma once

#include "Keyboard.h"
#include "Mouse.h"
#include "RacingWheel.h"
#include "TextInput.h"
#include "WindowSize.h"

namespace GLibpp::Input
{

    // Vstup, ktery hostitel predava hre: klavesnice, mys a herni volant.
    // Klavesnici, mys, psany text a rozmer okna zapisuje vlakno okna, volant vlakno ovladace; logika
    // vse na zacatku kazdeho kroku zmrazi a hra ho v kroku jen cte
    // (Host::LogicStep::input).
    struct InputState
    {
        Keyboard keyboard;
        Mouse mouse;
        RacingWheel wheel;
        TextInput text;
        WindowSize window;
    };

}
