#pragma once

#include "Keymap.h"

namespace GLibpp::Platform {

// Preklad kodu klaves Windows (VK_xxx, 0..255) na klavesy enginu (Core::KeyMap).
// Patri oknu, ne enginu: Core o kodech Windows nevi nic.
inline constexpr Core::KeyMap KEYMAP[256] =
{
    /* 0x00 */ Core::KEY_UNKNOWN,
    /* 0x01 */ Core::KEY_UNKNOWN,
    /* 0x02 */ Core::KEY_UNKNOWN,
    /* 0x03 */ Core::KEY_UNKNOWN,
    /* 0x04 */ Core::KEY_UNKNOWN,
    /* 0x05 */ Core::KEY_UNKNOWN,
    /* 0x06 */ Core::KEY_UNKNOWN,
    /* 0x07 */ Core::KEY_UNKNOWN,
    /* 0x08 */ Core::KEY_UNKNOWN,
    /* 0x09 */ Core::KEY_UNKNOWN,
    /* 0x0A */ Core::KEY_UNKNOWN,
    /* 0x0B */ Core::KEY_UNKNOWN,
    /* 0x0C */ Core::KEY_UNKNOWN,
    /* 0x0D */ Core::KEY_ENTER,     // VK_RETURN
    /* 0x0E */ Core::KEY_UNKNOWN,
    /* 0x0F */ Core::KEY_UNKNOWN,
    /* 0x10 */ Core::KEY_SHIFT,     // VK_SHIFT
    /* 0x11 */ Core::KEY_CTRL,      // VK_CONTROL
    /* 0x12 */ Core::KEY_UNKNOWN,
    /* 0x13 */ Core::KEY_UNKNOWN,
    /* 0x14 */ Core::KEY_UNKNOWN,
    /* 0x15 */ Core::KEY_UNKNOWN,
    /* 0x16 */ Core::KEY_UNKNOWN,
    /* 0x17 */ Core::KEY_UNKNOWN,
    /* 0x18 */ Core::KEY_UNKNOWN,
    /* 0x19 */ Core::KEY_UNKNOWN,
    /* 0x1A */ Core::KEY_UNKNOWN,
    /* 0x1B */ Core::KEY_ESC,       // VK_ESCAPE
    /* 0x1C */ Core::KEY_UNKNOWN,
    /* 0x1D */ Core::KEY_UNKNOWN,
    /* 0x1E */ Core::KEY_UNKNOWN,
    /* 0x1F */ Core::KEY_UNKNOWN,
    /* 0x20 */ Core::KEY_SPACE,     // VK_SPACE
    /* 0x21 */ Core::KEY_UNKNOWN,
    /* 0x22 */ Core::KEY_UNKNOWN,
    /* 0x23 */ Core::KEY_UNKNOWN,
    /* 0x24 */ Core::KEY_UNKNOWN,
    /* 0x25 */ Core::KEY_LEFT,      // VK_LEFT
    /* 0x26 */ Core::KEY_UP,        // VK_UP
    /* 0x27 */ Core::KEY_RIGHT,     // VK_RIGHT
    /* 0x28 */ Core::KEY_DOWN,      // VK_DOWN
    /* 0x29 */ Core::KEY_UNKNOWN,
    /* 0x2A */ Core::KEY_UNKNOWN,
    /* 0x2B */ Core::KEY_UNKNOWN,
    /* 0x2C */ Core::KEY_UNKNOWN,
    /* 0x2D */ Core::KEY_UNKNOWN,
    /* 0x2E */ Core::KEY_UNKNOWN,
    /* 0x2F */ Core::KEY_UNKNOWN,
    /* 0x30 */ Core::KEY_0,     // '0'
    /* 0x31 */ Core::KEY_1,     // '1'
    /* 0x32 */ Core::KEY_2,     // '2'
    /* 0x33 */ Core::KEY_3,     // '3'
    /* 0x34 */ Core::KEY_4,     // '4'
    /* 0x35 */ Core::KEY_5,     // '5'
    /* 0x36 */ Core::KEY_6,     // '6'
    /* 0x37 */ Core::KEY_7,     // '7'
    /* 0x38 */ Core::KEY_8,     // '8'
    /* 0x39 */ Core::KEY_9,     // '9'
    /* 0x3A */ Core::KEY_UNKNOWN, // 0x3A–0x40 Windows nepřiřazuje
    /* 0x3B */ Core::KEY_UNKNOWN,
    /* 0x3C */ Core::KEY_UNKNOWN,
    /* 0x3D */ Core::KEY_UNKNOWN,
    /* 0x3E */ Core::KEY_UNKNOWN,
    /* 0x3F */ Core::KEY_UNKNOWN,
    /* 0x40 */ Core::KEY_UNKNOWN,
    /* 0x41 */ Core::KEY_A,     // 'A'
    /* 0x42 */ Core::KEY_B,     // 'B'
    /* 0x43 */ Core::KEY_C,     // 'C'
    /* 0x44 */ Core::KEY_D,     // 'D'
    /* 0x45 */ Core::KEY_E,     // 'E'
    /* 0x46 */ Core::KEY_F,     // 'F'
    /* 0x47 */ Core::KEY_G,     // 'G'
    /* 0x48 */ Core::KEY_H,     // 'H'
    /* 0x49 */ Core::KEY_I,     // 'I'
    /* 0x4A */ Core::KEY_J,     // 'J'
    /* 0x4B */ Core::KEY_K,     // 'K'
    /* 0x4C */ Core::KEY_L,     // 'L'
    /* 0x4D */ Core::KEY_M,     // 'M'
    /* 0x4E */ Core::KEY_N,     // 'N'
    /* 0x4F */ Core::KEY_O,     // 'O'
    /* 0x50 */ Core::KEY_P,     // 'P'
    /* 0x51 */ Core::KEY_Q,     // 'Q'
    /* 0x52 */ Core::KEY_R,     // 'R'
    /* 0x53 */ Core::KEY_S,     // 'S'
    /* 0x54 */ Core::KEY_T,     // 'T'
    /* 0x55 */ Core::KEY_U,     // 'U'
    /* 0x56 */ Core::KEY_V,     // 'V'
    /* 0x57 */ Core::KEY_W,     // 'W'
    /* 0x58 */ Core::KEY_X,     // 'X'
    /* 0x59 */ Core::KEY_Y,     // 'Y'
    /* 0x5A */ Core::KEY_Z,     // 'Z'

    // Zbytek 0x5B–0xFF nastavíme na KEY_UNKNOWN
};

static_assert(sizeof(KEYMAP) / sizeof(KEYMAP[0]) == 256, "KEYMAP must have 256 entries");

// Klavesa enginu pro kod klavesy Windows. Raw input nese kod jako USHORT a
// zarizeni umi poslat i hodnotu mimo tabulku (napr. 0xFFFF); takovy kod je
// KEY_UNKNOWN, nikdy cteni za koncem KEYMAP. Okno nepouziva KEYMAP primo.
inline constexpr Core::KeyMap keyFromVirtualKey(unsigned vk) noexcept
{
    return vk < sizeof(KEYMAP) / sizeof(KEYMAP[0]) ? KEYMAP[vk] : Core::KEY_UNKNOWN;
}

// Mez tabulky hlida prekladac: cteni za koncem pole v konstantnim vyrazu
// se neprelozi (napr. mez o jedna vedle), za behu by to bylo jen tiche UB.
static_assert(keyFromVirtualKey(256) == Core::KEY_UNKNOWN && keyFromVirtualKey(0xFFFF) == Core::KEY_UNKNOWN,
              "kod mimo tabulku musi byt KEY_UNKNOWN");

}
