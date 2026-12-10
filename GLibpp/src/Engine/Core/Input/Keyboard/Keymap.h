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
    // číslice v horní řadě (ne numerický blok)
    KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9,
    // písmena
    KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I, KEY_J, KEY_K, KEY_L, KEY_M,
    KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R, KEY_S, KEY_T, KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z,
    // případně další KEY_... (vždy před KEY_COUNT)

    KEY_COUNT   // počet kláves - není to klávesa; podle něj se dimenzuje Keyboard
};

}
