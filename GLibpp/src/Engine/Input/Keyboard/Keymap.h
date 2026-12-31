#pragma once
#include <cstddef>
#include <string_view>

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
    KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7, KEY_F8, KEY_F9, KEY_F10, KEY_F11, KEY_F12,
    // klávesa vlevo od jedničky, pod Esc: na české klávesnici ";", na americké "`".
    // Určuje ji místo na klávesnici, ne znak; vychozí klávesa konzole.
    KEY_GRAVE,
    // PageUp a PageDown (i na numerickém bloku bez NumLocku)
    KEY_PAGE_UP, KEY_PAGE_DOWN,
    KEY_HOME, KEY_END, KEY_DELETE,
    // případně další KEY_... (vždy před KEY_COUNT)

    KEY_COUNT   // počet kláves - není to klávesa; podle něj se dimenzuje Keyboard
};

// Klávesa podle jména, jak ho napíše uživatel: "F1" až "F12", "A" až "Z", "0" až
// "9", "NUM0" až "NUM9"; na velikosti písmen nezáleží. Neznámé = KEY_UNKNOWN.
constexpr KeyMap keyFromName(std::string_view name) noexcept
{
    char upper[8] = {};
    if (name.empty() || name.size() >= sizeof(upper))
    {
        return KEY_UNKNOWN;
    }
    for (size_t i = 0; i < name.size(); ++i)
    {
        const bool lowercase = name[i] >= 'a' && name[i] <= 'z';
        upper[i] = lowercase ? char(name[i] - 'a' + 'A') : name[i];
    }
    const std::string_view key(upper, name.size());
    const auto digit = [&key](size_t position)
    {
        const bool valid = position < key.size() && key[position] >= '0' && key[position] <= '9';
        return valid ? key[position] - '0' : -1;
    };
    if (key.size() == 1 && key[0] >= 'A' && key[0] <= 'Z')
    {
        return KeyMap(KEY_A + (key[0] - 'A'));
    }
    if (key.size() == 1 && digit(0) >= 0)
    {
        return KeyMap(KEY_0 + digit(0));
    }
    if (key.size() == 4 && key.starts_with("NUM") && digit(3) >= 0)
    {
        return KeyMap(KEY_NUM0 + digit(3));
    }
    if (key.size() == 2 && key[0] == 'F' && digit(1) >= 1)
    {
        return KeyMap(KEY_F1 + digit(1) - 1);
    }
    if (key.size() == 3 && key.starts_with("F1") && digit(2) >= 0 && digit(2) <= 2)
    {
        return KeyMap(KEY_F10 + digit(2));
    }
    return KEY_UNKNOWN;
}

}
