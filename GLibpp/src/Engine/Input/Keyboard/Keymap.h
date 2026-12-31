#pragma once
#include <cstddef>

namespace GLibpp::Input
{

// Interní engine klávesy. Nezávislé na platformě: kódy kláves Windows na ně
// překládá okno (Platform/Win32/Input/KeymapWin32.h).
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
    // plus a minus: numerický blok i hlavní část klávesnice (VK_OEM_PLUS /
    // VK_OEM_MINUS - na české klávesnici je "+" v horní řadě číslice 1 a
    // hlásí se jako KEY_1, VK_OEM_PLUS je tam klávesa "=" vpravo od "é" a
    // "-" je vpravo od tečky; spolehlivé je numerické plus a minus)
    KEY_PLUS, KEY_MINUS,
    // číslice numerického bloku - jen se zapnutým NumLockem; bez něj Windows
    // posílá kódy šipek a dalších kláves (numerická 4 = KEY_LEFT, 6 = KEY_RIGHT)
    KEY_NUM0, KEY_NUM1, KEY_NUM2, KEY_NUM3, KEY_NUM4, KEY_NUM5, KEY_NUM6, KEY_NUM7, KEY_NUM8, KEY_NUM9,
    // F8 a F9 si bere hostitel: rozdělený pohled (Host::Settings::splitView) a
    // uložení snímku (screenshotFolder)
    KEY_F8, KEY_F9,
    // klávesa vlevo od jedničky, pod Esc: na české klávesnici ";", na americké "`".
    // Určuje ji místo na klávesnici, ne znak; vychozí klávesa konzole.
    KEY_GRAVE,
    // PageUp a PageDown (i na numerickém bloku bez NumLocku)
    KEY_PAGE_UP, KEY_PAGE_DOWN,
    // případně další KEY_... (vždy před KEY_COUNT)

    KEY_COUNT   // počet kláves - není to klávesa; podle něj se dimenzuje Keyboard
};

}
