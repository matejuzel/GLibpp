#pragma once

#include "Keymap.h"

namespace GLibpp::Platform
{

// Preklad kodu klaves Windows (VK_xxx, 0..255) na klavesy enginu (Input::KeyMap).
// Patri oknu, ne enginu: engine o kodech Windows nevi nic.
inline constexpr Input::KeyMap KEYMAP[256] =
{
    /* 0x00 */ Input::KEY_UNKNOWN,
    /* 0x01 */ Input::KEY_UNKNOWN,
    /* 0x02 */ Input::KEY_UNKNOWN,
    /* 0x03 */ Input::KEY_UNKNOWN,
    /* 0x04 */ Input::KEY_UNKNOWN,
    /* 0x05 */ Input::KEY_UNKNOWN,
    /* 0x06 */ Input::KEY_UNKNOWN,
    /* 0x07 */ Input::KEY_UNKNOWN,
    /* 0x08 */ Input::KEY_UNKNOWN,
    /* 0x09 */ Input::KEY_UNKNOWN,
    /* 0x0A */ Input::KEY_UNKNOWN,
    /* 0x0B */ Input::KEY_UNKNOWN,
    /* 0x0C */ Input::KEY_UNKNOWN,
    /* 0x0D */ Input::KEY_ENTER,     // VK_RETURN
    /* 0x0E */ Input::KEY_UNKNOWN,
    /* 0x0F */ Input::KEY_UNKNOWN,
    /* 0x10 */ Input::KEY_SHIFT,     // VK_SHIFT
    /* 0x11 */ Input::KEY_CTRL,      // VK_CONTROL
    /* 0x12 */ Input::KEY_UNKNOWN,
    /* 0x13 */ Input::KEY_UNKNOWN,
    /* 0x14 */ Input::KEY_UNKNOWN,
    /* 0x15 */ Input::KEY_UNKNOWN,
    /* 0x16 */ Input::KEY_UNKNOWN,
    /* 0x17 */ Input::KEY_UNKNOWN,
    /* 0x18 */ Input::KEY_UNKNOWN,
    /* 0x19 */ Input::KEY_UNKNOWN,
    /* 0x1A */ Input::KEY_UNKNOWN,
    /* 0x1B */ Input::KEY_ESC,       // VK_ESCAPE
    /* 0x1C */ Input::KEY_UNKNOWN,
    /* 0x1D */ Input::KEY_UNKNOWN,
    /* 0x1E */ Input::KEY_UNKNOWN,
    /* 0x1F */ Input::KEY_UNKNOWN,
    /* 0x20 */ Input::KEY_SPACE,     // VK_SPACE
    /* 0x21 */ Input::KEY_PAGE_UP,   // VK_PRIOR
    /* 0x22 */ Input::KEY_PAGE_DOWN, // VK_NEXT
    /* 0x23 */ Input::KEY_END,     // VK_END
    /* 0x24 */ Input::KEY_HOME,    // VK_HOME
    /* 0x25 */ Input::KEY_LEFT,      // VK_LEFT
    /* 0x26 */ Input::KEY_UP,        // VK_UP
    /* 0x27 */ Input::KEY_RIGHT,     // VK_RIGHT
    /* 0x28 */ Input::KEY_DOWN,      // VK_DOWN
    /* 0x29 */ Input::KEY_UNKNOWN,
    /* 0x2A */ Input::KEY_UNKNOWN,
    /* 0x2B */ Input::KEY_UNKNOWN,
    /* 0x2C */ Input::KEY_UNKNOWN,
    /* 0x2D */ Input::KEY_UNKNOWN,
    /* 0x2E */ Input::KEY_DELETE,  // VK_DELETE
    /* 0x2F */ Input::KEY_UNKNOWN,
    /* 0x30 */ Input::KEY_0,     // '0'
    /* 0x31 */ Input::KEY_1,     // '1'
    /* 0x32 */ Input::KEY_2,     // '2'
    /* 0x33 */ Input::KEY_3,     // '3'
    /* 0x34 */ Input::KEY_4,     // '4'
    /* 0x35 */ Input::KEY_5,     // '5'
    /* 0x36 */ Input::KEY_6,     // '6'
    /* 0x37 */ Input::KEY_7,     // '7'
    /* 0x38 */ Input::KEY_8,     // '8'
    /* 0x39 */ Input::KEY_9,     // '9'
    /* 0x3A */ Input::KEY_UNKNOWN, // 0x3A–0x40 Windows nepřiřazuje
    /* 0x3B */ Input::KEY_UNKNOWN,
    /* 0x3C */ Input::KEY_UNKNOWN,
    /* 0x3D */ Input::KEY_UNKNOWN,
    /* 0x3E */ Input::KEY_UNKNOWN,
    /* 0x3F */ Input::KEY_UNKNOWN,
    /* 0x40 */ Input::KEY_UNKNOWN,
    /* 0x41 */ Input::KEY_A,     // 'A'
    /* 0x42 */ Input::KEY_B,     // 'B'
    /* 0x43 */ Input::KEY_C,     // 'C'
    /* 0x44 */ Input::KEY_D,     // 'D'
    /* 0x45 */ Input::KEY_E,     // 'E'
    /* 0x46 */ Input::KEY_F,     // 'F'
    /* 0x47 */ Input::KEY_G,     // 'G'
    /* 0x48 */ Input::KEY_H,     // 'H'
    /* 0x49 */ Input::KEY_I,     // 'I'
    /* 0x4A */ Input::KEY_J,     // 'J'
    /* 0x4B */ Input::KEY_K,     // 'K'
    /* 0x4C */ Input::KEY_L,     // 'L'
    /* 0x4D */ Input::KEY_M,     // 'M'
    /* 0x4E */ Input::KEY_N,     // 'N'
    /* 0x4F */ Input::KEY_O,     // 'O'
    /* 0x50 */ Input::KEY_P,     // 'P'
    /* 0x51 */ Input::KEY_Q,     // 'Q'
    /* 0x52 */ Input::KEY_R,     // 'R'
    /* 0x53 */ Input::KEY_S,     // 'S'
    /* 0x54 */ Input::KEY_T,     // 'T'
    /* 0x55 */ Input::KEY_U,     // 'U'
    /* 0x56 */ Input::KEY_V,     // 'V'
    /* 0x57 */ Input::KEY_W,     // 'W'
    /* 0x58 */ Input::KEY_X,     // 'X'
    /* 0x59 */ Input::KEY_Y,     // 'Y'
    /* 0x5A */ Input::KEY_Z,     // 'Z'
    /* 0x5B */ Input::KEY_UNKNOWN,
    /* 0x5C */ Input::KEY_UNKNOWN,
    /* 0x5D */ Input::KEY_UNKNOWN,
    /* 0x5E */ Input::KEY_UNKNOWN,
    /* 0x5F */ Input::KEY_UNKNOWN,
    /* 0x60 */ Input::KEY_NUM0,  // VK_NUMPAD0
    /* 0x61 */ Input::KEY_NUM1,  // VK_NUMPAD1
    /* 0x62 */ Input::KEY_NUM2,  // VK_NUMPAD2
    /* 0x63 */ Input::KEY_NUM3,  // VK_NUMPAD3
    /* 0x64 */ Input::KEY_NUM4,  // VK_NUMPAD4
    /* 0x65 */ Input::KEY_NUM5,  // VK_NUMPAD5
    /* 0x66 */ Input::KEY_NUM6,  // VK_NUMPAD6
    /* 0x67 */ Input::KEY_NUM7,  // VK_NUMPAD7
    /* 0x68 */ Input::KEY_NUM8,  // VK_NUMPAD8
    /* 0x69 */ Input::KEY_NUM9,  // VK_NUMPAD9
    /* 0x6A */ Input::KEY_UNKNOWN,
    /* 0x6B */ Input::KEY_PLUS,  // VK_ADD (numericke +)
    /* 0x6C */ Input::KEY_UNKNOWN,
    /* 0x6D */ Input::KEY_MINUS, // VK_SUBTRACT (numericke -)
    /* 0x6E */ Input::KEY_UNKNOWN,
    /* 0x6F */ Input::KEY_UNKNOWN,
    /* 0x70 */ Input::KEY_F1,      // VK_F1
    /* 0x71 */ Input::KEY_F2,      // VK_F2
    /* 0x72 */ Input::KEY_F3,      // VK_F3
    /* 0x73 */ Input::KEY_F4,      // VK_F4
    /* 0x74 */ Input::KEY_F5,      // VK_F5
    /* 0x75 */ Input::KEY_F6,      // VK_F6
    /* 0x76 */ Input::KEY_F7,      // VK_F7
    /* 0x77 */ Input::KEY_F8,        // VK_F8
    /* 0x78 */ Input::KEY_F9,        // VK_F9
    /* 0x79 */ Input::KEY_F10,     // VK_F10
    /* 0x7A */ Input::KEY_F11,     // VK_F11
    /* 0x7B */ Input::KEY_F12,     // VK_F12
    /* 0x7C */ Input::KEY_UNKNOWN,
    /* 0x7D */ Input::KEY_UNKNOWN,
    /* 0x7E */ Input::KEY_UNKNOWN,
    /* 0x7F */ Input::KEY_UNKNOWN,
    /* 0x80 */ Input::KEY_UNKNOWN,
    /* 0x81 */ Input::KEY_UNKNOWN,
    /* 0x82 */ Input::KEY_UNKNOWN,
    /* 0x83 */ Input::KEY_UNKNOWN,
    /* 0x84 */ Input::KEY_UNKNOWN,
    /* 0x85 */ Input::KEY_UNKNOWN,
    /* 0x86 */ Input::KEY_UNKNOWN,
    /* 0x87 */ Input::KEY_UNKNOWN,
    /* 0x88 */ Input::KEY_UNKNOWN,
    /* 0x89 */ Input::KEY_UNKNOWN,
    /* 0x8A */ Input::KEY_UNKNOWN,
    /* 0x8B */ Input::KEY_UNKNOWN,
    /* 0x8C */ Input::KEY_UNKNOWN,
    /* 0x8D */ Input::KEY_UNKNOWN,
    /* 0x8E */ Input::KEY_UNKNOWN,
    /* 0x8F */ Input::KEY_UNKNOWN,
    /* 0x90 */ Input::KEY_UNKNOWN,
    /* 0x91 */ Input::KEY_UNKNOWN,
    /* 0x92 */ Input::KEY_UNKNOWN,
    /* 0x93 */ Input::KEY_UNKNOWN,
    /* 0x94 */ Input::KEY_UNKNOWN,
    /* 0x95 */ Input::KEY_UNKNOWN,
    /* 0x96 */ Input::KEY_UNKNOWN,
    /* 0x97 */ Input::KEY_UNKNOWN,
    /* 0x98 */ Input::KEY_UNKNOWN,
    /* 0x99 */ Input::KEY_UNKNOWN,
    /* 0x9A */ Input::KEY_UNKNOWN,
    /* 0x9B */ Input::KEY_UNKNOWN,
    /* 0x9C */ Input::KEY_UNKNOWN,
    /* 0x9D */ Input::KEY_UNKNOWN,
    /* 0x9E */ Input::KEY_UNKNOWN,
    /* 0x9F */ Input::KEY_UNKNOWN,
    /* 0xA0 */ Input::KEY_UNKNOWN,
    /* 0xA1 */ Input::KEY_UNKNOWN,
    /* 0xA2 */ Input::KEY_UNKNOWN,
    /* 0xA3 */ Input::KEY_UNKNOWN,
    /* 0xA4 */ Input::KEY_UNKNOWN,
    /* 0xA5 */ Input::KEY_UNKNOWN,
    /* 0xA6 */ Input::KEY_UNKNOWN,
    /* 0xA7 */ Input::KEY_UNKNOWN,
    /* 0xA8 */ Input::KEY_UNKNOWN,
    /* 0xA9 */ Input::KEY_UNKNOWN,
    /* 0xAA */ Input::KEY_UNKNOWN,
    /* 0xAB */ Input::KEY_UNKNOWN,
    /* 0xAC */ Input::KEY_UNKNOWN,
    /* 0xAD */ Input::KEY_UNKNOWN,
    /* 0xAE */ Input::KEY_UNKNOWN,
    /* 0xAF */ Input::KEY_UNKNOWN,
    /* 0xB0 */ Input::KEY_UNKNOWN,
    /* 0xB1 */ Input::KEY_UNKNOWN,
    /* 0xB2 */ Input::KEY_UNKNOWN,
    /* 0xB3 */ Input::KEY_UNKNOWN,
    /* 0xB4 */ Input::KEY_UNKNOWN,
    /* 0xB5 */ Input::KEY_UNKNOWN,
    /* 0xB6 */ Input::KEY_UNKNOWN,
    /* 0xB7 */ Input::KEY_UNKNOWN,
    /* 0xB8 */ Input::KEY_UNKNOWN,
    /* 0xB9 */ Input::KEY_UNKNOWN,
    /* 0xBA */ Input::KEY_UNKNOWN,
    /* 0xBB */ Input::KEY_PLUS,  // VK_OEM_PLUS
    /* 0xBC */ Input::KEY_UNKNOWN,
    /* 0xBD */ Input::KEY_MINUS, // VK_OEM_MINUS

    // Zbytek 0xBE–0xFF nastavíme na KEY_UNKNOWN
};

static_assert(sizeof(KEYMAP) / sizeof(KEYMAP[0]) == 256, "KEYMAP must have 256 entries");

// Klavesa enginu pro kod klavesy Windows. Raw input nese kod jako USHORT a
// zarizeni umi poslat i hodnotu mimo tabulku (napr. 0xFFFF); takovy kod je
// KEY_UNKNOWN, nikdy cteni za koncem KEYMAP. Okno nepouziva KEYMAP primo.
inline constexpr Input::KeyMap keyFromVirtualKey(unsigned vk) noexcept
{
    return vk < sizeof(KEYMAP) / sizeof(KEYMAP[0]) ? KEYMAP[vk] : Input::KEY_UNKNOWN;
}

// Totez pro klavesu, u ktere rozhoduje misto na klavesnici: klavesa pod Esc ma
// na kazdem rozlozeni jiny kod Windows, ale stejny kod mista.
inline constexpr Input::KeyMap keyFromScanCode(unsigned scanCode, bool extended, unsigned vk) noexcept
{
    constexpr unsigned kUnderEscape = 0x29;
    return scanCode == kUnderEscape && !extended ? Input::KEY_GRAVE : keyFromVirtualKey(vk);
}

// Mez tabulky hlida prekladac: cteni za koncem pole v konstantnim vyrazu
// se neprelozi (napr. mez o jedna vedle), za behu by to bylo jen tiche UB.
static_assert(keyFromVirtualKey(256) == Input::KEY_UNKNOWN && keyFromVirtualKey(0xFFFF) == Input::KEY_UNKNOWN,
              "kod mimo tabulku musi byt KEY_UNKNOWN");

}
