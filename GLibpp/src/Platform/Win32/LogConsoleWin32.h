#pragma once

// Vypis hlaseni enginu (vystup pro Core::LogWriter): chyby a varovani na
// stderr, info a ladeni na stdout a vse i do okna Output ve Visual Studiu.
// Hlaseni jsou v UTF-8: konzole a okno Output je dostanou v UTF-16, takze
// diakritika nezavisi na kodove strance; vystup presmerovany do souboru nebo
// roury zustava v UTF-8.

#include "LogWriter.h"

#include <cstdio>
#include <cstring>
#include <io.h>
#include <string_view>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace GLibpp::Platform
{

    // Radek v UTF-16 s koncem radku ending (nejvys 2 znaky) a koncovou
    // nulou; vraci delku bez ni. Neplatne UTF-8 nahradi U+FFFD. Znaku
    // UTF-16 nikdy neni vic nez bajtu UTF-8, takze kLogLineSize + 3 staci.
    inline size_t toWideLogLine(std::string_view line, const wchar_t* ending,
        wchar_t (&out)[Core::kLogLineSize + 3]) noexcept
    {
        const size_t bytes = line.size() < Core::kLogLineSize ? line.size() : Core::kLogLineSize;
        size_t length = 0;
        if (bytes > 0)
        {
            length = static_cast<size_t>(MultiByteToWideChar(CP_UTF8, 0, line.data(), static_cast<int>(bytes),
                out, static_cast<int>(Core::kLogLineSize)));
        }
        for (size_t i = 0; i < 2 && ending[i] != L'\0'; ++i)
        {
            out[length] = ending[i];
            ++length;
        }
        out[length] = L'\0';
        return length;
    }

    // Vypise radek (UTF-8, bez konce radku) a konec radku. Do konzole
    // primo v UTF-16, jinam bajty beze zmeny. Radek delsi nez
    // kLogLineSize se orizne.
    inline void writeLogToStream(std::FILE* stream, std::string_view line) noexcept
    {
        std::fflush(stream);   // poradi vuci tomu, co do proudu napsal nekdo jiny

        // program bez konzole a bez presmerovani nema pod proudem soubor (zaporne cislo)
        const int file = _fileno(stream);
        const HANDLE handle = file >= 0 ? reinterpret_cast<HANDLE>(_get_osfhandle(file)) : INVALID_HANDLE_VALUE;
        DWORD mode = 0;
        if (handle != INVALID_HANDLE_VALUE && GetConsoleMode(handle, &mode))
        {
            wchar_t wide[Core::kLogLineSize + 3];
            const DWORD length = static_cast<DWORD>(toWideLogLine(line, L"\r\n", wide));
            DWORD written = 0;
            if (WriteConsoleW(handle, wide, length, &written, nullptr))
            {
                return;
            }
        }

        char text[Core::kLogLineSize + 2];
        size_t length = line.size() < Core::kLogLineSize ? line.size() : Core::kLogLineSize;
        std::memcpy(text, line.data(), length);
        text[length] = '\n';
        ++length;
        std::fwrite(text, 1, length, stream);
        std::fflush(stream);
    }

    // Jeden radek hlaseni: proud podle urovne a okno Output ve Visual Studiu.
    inline void writeLogLine(Core::LogLevel level, std::string_view line) noexcept
    {
        const bool toError = level == Core::LogLevel::Error || level == Core::LogLevel::Warning;
        writeLogToStream(toError ? stderr : stdout, line);

        wchar_t wide[Core::kLogLineSize + 3];
        toWideLogLine(line, L"\n", wide);
        OutputDebugStringW(wide);
    }

}
