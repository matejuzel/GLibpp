#pragma once

#include "Utf8.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <type_traits>

namespace GLibpp::Core
{

    // Cesty k souborum jsou v enginu std::string v UTF-8 (ModelImporter,
    // ImageLoaderWin32, TextureStreaming, RenderSettings::telemetryCsv,
    // argumenty z Platform::commandLineArgumentsUtf8). std::filesystem::path
    // i std::ifstream z std::string je ale v MSVC vykladaji v ANSI kodove
    // strance (cp1250 na ceskych Windows), takze cesta s diakritikou by se
    // nenasla. Kdo s takovou cestou otevira soubor nebo se pta na jeho
    // existenci, prevede ji temito funkcemi. Ciste, smi kterekoli vlakno;
    // alokuji (jinak nehazi - prevod std::filesystem z u8string by pri
    // neplatnem UTF-8 hodil std::system_error, proto vlastni prevod).

    static_assert(std::is_same_v<std::filesystem::path::value_type, wchar_t>,
        "Utf8Path predpoklada cesty Windows v UTF-16");

    // UTF-8 retezec -> cesta. Neplatna sekvence (cizi bajt, useknuty znak,
    // zbytecne dlouhy zapis, nahradni polovina UTF-16, kod nad U+10FFFF) se
    // nahradi znakem U+FFFD; takova cesta se pak jen nenajde. (Kolik
    // znaku U+FFFD vznikne, se muze lisit od MultiByteToWideChar.)
    inline std::filesystem::path pathFromUtf8(std::string_view utf8)
    {
        std::wstring wide;
        wide.reserve(utf8.size());
        size_t i = 0;
        while (i < utf8.size())
        {
            char32_t code = nextCharacter(utf8, i);
            if (code >= 0x10000)
            {
                code -= 0x10000;
                wide.push_back(static_cast<wchar_t>(0xD800 + (code >> 10)));
                wide.push_back(static_cast<wchar_t>(0xDC00 + (code & 0x3FF)));
            }
            else
            {
                wide.push_back(static_cast<wchar_t>(code));
            }
        }
        return std::filesystem::path(std::move(wide));
    }

    // cesta -> UTF-8 retezec (opak pathFromUtf8). Osamela nahradni polovina
    // UTF-16 (NTFS ji ve jmene dovoli) se zapise jako U+FFFD.
    inline std::string pathToUtf8(const std::filesystem::path& path)
    {
        const std::wstring& wide = path.native();
        std::string utf8;
        utf8.reserve(wide.size());
        for (size_t i = 0; i < wide.size(); ++i)
        {
            char32_t code = static_cast<char32_t>(wide[i]);
            if (code >= 0xD800 && code <= 0xDBFF && i + 1 < wide.size()
                && wide[i + 1] >= 0xDC00 && wide[i + 1] <= 0xDFFF)
            {
                code = 0x10000 + ((code - 0xD800) << 10) + (static_cast<char32_t>(wide[i + 1]) - 0xDC00);
                ++i;
            }
            else if (code >= 0xD800 && code <= 0xDFFF)
            {
                code = 0xFFFD;
            }
            if (code < 0x80)
            {
                utf8.push_back(static_cast<char>(code));
            }
            else if (code < 0x800)
            {
                utf8.push_back(static_cast<char>(0xC0 | (code >> 6)));
                utf8.push_back(static_cast<char>(0x80 | (code & 0x3F)));
            }
            else if (code < 0x10000)
            {
                utf8.push_back(static_cast<char>(0xE0 | (code >> 12)));
                utf8.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
                utf8.push_back(static_cast<char>(0x80 | (code & 0x3F)));
            }
            else
            {
                utf8.push_back(static_cast<char>(0xF0 | (code >> 18)));
                utf8.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
                utf8.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
                utf8.push_back(static_cast<char>(0x80 | (code & 0x3F)));
            }
        }
        return utf8;
    }

}
