#pragma once

namespace GLibpp::Input
{

    // Tlačítka myši, která okno hlásí a Input::Mouse si pamatuje.
    // Count není tlačítko - je to počet položek.
    enum class MouseButton : unsigned char
    {
        Left = 0,
        Right = 1,
        Middle = 2,
        Count = 3
    };

}
