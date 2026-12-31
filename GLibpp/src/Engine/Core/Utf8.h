#pragma once

#include <cstddef>
#include <string_view>

namespace GLibpp::Core
{

    // Znak, kterym se nahrazuje neplatna sekvence UTF-8.
    inline constexpr char32_t kReplacementCharacter = 0xFFFD;

    // Precte z textu v UTF-8 znak na pozici position a posune ji za nej.
    // position musi byt mensi nez delka textu. Neplatna sekvence (cizi bajt,
    // useknuty znak, zbytecne dlouhy zapis, nahradni polovina UTF-16, kod nad
    // U+10FFFF) vrati U+FFFD a posune se aspon o bajt; useknuta sekvence konci
    // tam, kde se zlomila. Cista funkce, nic nealokuje.
    inline char32_t nextCharacter(std::string_view utf8, size_t& position) noexcept
    {
        const unsigned char lead = static_cast<unsigned char>(utf8[position]);
        if (lead < 0x80)
        {
            ++position;
            return lead;
        }

        size_t length = 0;
        char32_t code = 0;
        char32_t minimum = 0;   // mensi kod patri do kratsiho zapisu
        if ((lead & 0xE0) == 0xC0)
        {
            length = 2;
            code = lead & 0x1F;
            minimum = 0x80;
        }
        else if ((lead & 0xF0) == 0xE0)
        {
            length = 3;
            code = lead & 0x0F;
            minimum = 0x800;
        }
        else if ((lead & 0xF8) == 0xF0)
        {
            length = 4;
            code = lead & 0x07;
            minimum = 0x10000;
        }
        else   // pokracovaci nebo neplatny bajt
        {
            ++position;
            return kReplacementCharacter;
        }

        size_t bytesRead = 1;
        for (; bytesRead < length && position + bytesRead < utf8.size(); ++bytesRead)
        {
            const unsigned char next = static_cast<unsigned char>(utf8[position + bytesRead]);
            if ((next & 0xC0) != 0x80)
            {
                break;
            }
            code = (code << 6) | (next & 0x3F);
        }
        position += bytesRead;

        const bool truncated = bytesRead < length;
        const bool surrogate = code >= 0xD800 && code <= 0xDFFF;
        if (truncated || code < minimum || code > 0x10FFFF || surrogate)
        {
            return kReplacementCharacter;
        }
        return code;
    }

    // Je cely text platne UTF-8? Znak U+FFFD, ktery v textu opravdu je, nevadi.
    inline bool isUtf8(std::string_view text) noexcept
    {
        constexpr std::string_view kWrittenReplacement = "\xEF\xBF\xBD";
        size_t position = 0;
        while (position < text.size())
        {
            const size_t start = position;
            const bool replaced = nextCharacter(text, position) == kReplacementCharacter;
            if (replaced && text.substr(start, position - start) != kWrittenReplacement)
            {
                return false;
            }
        }
        return true;
    }

}
