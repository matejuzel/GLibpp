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
    /* 0x5B */ Core::KEY_UNKNOWN,
    /* 0x5C */ Core::KEY_UNKNOWN,
    /* 0x5D */ Core::KEY_UNKNOWN,
    /* 0x5E */ Core::KEY_UNKNOWN,
    /* 0x5F */ Core::KEY_UNKNOWN,
    /* 0x60 */ Core::KEY_NUM0,  // VK_NUMPAD0
    /* 0x61 */ Core::KEY_NUM1,  // VK_NUMPAD1
    /* 0x62 */ Core::KEY_NUM2,  // VK_NUMPAD2
    /* 0x63 */ Core::KEY_NUM3,  // VK_NUMPAD3
    /* 0x64 */ Core::KEY_NUM4,  // VK_NUMPAD4
    /* 0x65 */ Core::KEY_NUM5,  // VK_NUMPAD5
    /* 0x66 */ Core::KEY_NUM6,  // VK_NUMPAD6
    /* 0x67 */ Core::KEY_NUM7,  // VK_NUMPAD7
    /* 0x68 */ Core::KEY_NUM8,  // VK_NUMPAD8
    /* 0x69 */ Core::KEY_NUM9,  // VK_NUMPAD9
    /* 0x6A */ Core::KEY_UNKNOWN,
    /* 0x6B */ Core::KEY_PLUS,  // VK_ADD (numericke +)
    /* 0x6C */ Core::KEY_UNKNOWN,
    /* 0x6D */ Core::KEY_MINUS, // VK_SUBTRACT (numericke -)
    /* 0x6E */ Core::KEY_UNKNOWN,
    /* 0x6F */ Core::KEY_UNKNOWN,
    /* 0x70 */ Core::KEY_UNKNOWN,
    /* 0x71 */ Core::KEY_UNKNOWN,
    /* 0x72 */ Core::KEY_UNKNOWN,
    /* 0x73 */ Core::KEY_UNKNOWN,
    /* 0x74 */ Core::KEY_UNKNOWN,
    /* 0x75 */ Core::KEY_UNKNOWN,
    /* 0x76 */ Core::KEY_UNKNOWN,
    /* 0x77 */ Core::KEY_UNKNOWN,
    /* 0x78 */ Core::KEY_UNKNOWN,
    /* 0x79 */ Core::KEY_UNKNOWN,
    /* 0x7A */ Core::KEY_UNKNOWN,
    /* 0x7B */ Core::KEY_UNKNOWN,
    /* 0x7C */ Core::KEY_UNKNOWN,
    /* 0x7D */ Core::KEY_UNKNOWN,
    /* 0x7E */ Core::KEY_UNKNOWN,
    /* 0x7F */ Core::KEY_UNKNOWN,
    /* 0x80 */ Core::KEY_UNKNOWN,
    /* 0x81 */ Core::KEY_UNKNOWN,
    /* 0x82 */ Core::KEY_UNKNOWN,
    /* 0x83 */ Core::KEY_UNKNOWN,
    /* 0x84 */ Core::KEY_UNKNOWN,
    /* 0x85 */ Core::KEY_UNKNOWN,
    /* 0x86 */ Core::KEY_UNKNOWN,
    /* 0x87 */ Core::KEY_UNKNOWN,
    /* 0x88 */ Core::KEY_UNKNOWN,
    /* 0x89 */ Core::KEY_UNKNOWN,
    /* 0x8A */ Core::KEY_UNKNOWN,
    /* 0x8B */ Core::KEY_UNKNOWN,
    /* 0x8C */ Core::KEY_UNKNOWN,
    /* 0x8D */ Core::KEY_UNKNOWN,
    /* 0x8E */ Core::KEY_UNKNOWN,
    /* 0x8F */ Core::KEY_UNKNOWN,
    /* 0x90 */ Core::KEY_UNKNOWN,
    /* 0x91 */ Core::KEY_UNKNOWN,
    /* 0x92 */ Core::KEY_UNKNOWN,
    /* 0x93 */ Core::KEY_UNKNOWN,
    /* 0x94 */ Core::KEY_UNKNOWN,
    /* 0x95 */ Core::KEY_UNKNOWN,
    /* 0x96 */ Core::KEY_UNKNOWN,
    /* 0x97 */ Core::KEY_UNKNOWN,
    /* 0x98 */ Core::KEY_UNKNOWN,
    /* 0x99 */ Core::KEY_UNKNOWN,
    /* 0x9A */ Core::KEY_UNKNOWN,
    /* 0x9B */ Core::KEY_UNKNOWN,
    /* 0x9C */ Core::KEY_UNKNOWN,
    /* 0x9D */ Core::KEY_UNKNOWN,
    /* 0x9E */ Core::KEY_UNKNOWN,
    /* 0x9F */ Core::KEY_UNKNOWN,
    /* 0xA0 */ Core::KEY_UNKNOWN,
    /* 0xA1 */ Core::KEY_UNKNOWN,
    /* 0xA2 */ Core::KEY_UNKNOWN,
    /* 0xA3 */ Core::KEY_UNKNOWN,
    /* 0xA4 */ Core::KEY_UNKNOWN,
    /* 0xA5 */ Core::KEY_UNKNOWN,
    /* 0xA6 */ Core::KEY_UNKNOWN,
    /* 0xA7 */ Core::KEY_UNKNOWN,
    /* 0xA8 */ Core::KEY_UNKNOWN,
    /* 0xA9 */ Core::KEY_UNKNOWN,
    /* 0xAA */ Core::KEY_UNKNOWN,
    /* 0xAB */ Core::KEY_UNKNOWN,
    /* 0xAC */ Core::KEY_UNKNOWN,
    /* 0xAD */ Core::KEY_UNKNOWN,
    /* 0xAE */ Core::KEY_UNKNOWN,
    /* 0xAF */ Core::KEY_UNKNOWN,
    /* 0xB0 */ Core::KEY_UNKNOWN,
    /* 0xB1 */ Core::KEY_UNKNOWN,
    /* 0xB2 */ Core::KEY_UNKNOWN,
    /* 0xB3 */ Core::KEY_UNKNOWN,
    /* 0xB4 */ Core::KEY_UNKNOWN,
    /* 0xB5 */ Core::KEY_UNKNOWN,
    /* 0xB6 */ Core::KEY_UNKNOWN,
    /* 0xB7 */ Core::KEY_UNKNOWN,
    /* 0xB8 */ Core::KEY_UNKNOWN,
    /* 0xB9 */ Core::KEY_UNKNOWN,
    /* 0xBA */ Core::KEY_UNKNOWN,
    /* 0xBB */ Core::KEY_PLUS,  // VK_OEM_PLUS
    /* 0xBC */ Core::KEY_UNKNOWN,
    /* 0xBD */ Core::KEY_MINUS, // VK_OEM_MINUS

    // Zbytek 0xBE–0xFF nastavíme na KEY_UNKNOWN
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
