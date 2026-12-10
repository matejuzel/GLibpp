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

    // Zbytek 0x30–0xFF nastavíme na KEY_UNKNOWN
};

static_assert(sizeof(KEYMAP) / sizeof(KEYMAP[0]) == 256, "KEYMAP must have 256 entries");

}
