#pragma once
#include <cstddef>

namespace GLibpp::Core {

// Interní engine klávesy. Nezávislé na platformě: kódy kláves Windows na ně
// překládá okno (Platform/Win32/KeymapWin32.h).
enum KeyMap : size_t
{
    KEY_UNKNOWN = 0,
    KEY_LEFT,
    KEY_RIGHT,
    KEY_UP,
    KEY_DOWN,
    KEY_ESC,
    KEY_SPACE,
    KEY_ENTER,
    KEY_SHIFT,
    KEY_CTRL,
    // případně další KEY_... (vždy před KEY_COUNT)

    KEY_COUNT   // počet kláves - není to klávesa; podle něj se dimenzuje Keyboard
};

}
