#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cwchar>
#include <iostream>
#include <string>

namespace GLibpp::Platform
{

    // Text vyjimky pro Windows (UTF-16). Texty enginu jsou UTF-8; neni-li text
    // platne UTF-8 (napr. std::system_error s hlaskou Windows v ANSI kodove
    // strance), prevede se z ANSI. nullptr = prazdny text.
    inline std::wstring errorTextToWide(const char* what)
    {
        if (what == nullptr || what[0] == '\0')
        {
            return {};
        }

        auto widen = [what](UINT codePage, DWORD flags)
        {
            const int length = MultiByteToWideChar(codePage, flags, what, -1, nullptr, 0);
            std::wstring wide(length > 0 ? static_cast<size_t>(length) : 1, L'\0');
            if (length > 0)
            {
                MultiByteToWideChar(codePage, flags, what, -1, wide.data(), length);
            }
            wide.resize(std::wcslen(wide.c_str()));   // bez koncove nuly
            return wide;
        };
        std::wstring text = widen(CP_UTF8, MB_ERR_INVALID_CHARS);
        if (text.empty())
        {
            text = widen(CP_ACP, 0);
        }
        return text;
    }

    // Fatalni chyba aplikace (vyjimka z Host::run nebo z pripravy pred nim):
    // vypise ji na chybovy vystup a ukaze v okne "<appName> - chyba" - konzole
    // spustena z Pruzkumnika se pri konci hned zavre a samotny vypis by nikdo
    // nevidel. Vraci navratovy kod procesu (1).
    // Vola ji jen telo main (Host::runMain): engine jinak zadne okno se zpravou neukazuje,
    // chybu vyhodi. Okno je modalni - program skonci az po jeho zavreni (i pri
    // spusteni skriptem). Pise primo na std::cerr, ne pres Core::Log: po konci
    // Host::run uz zapisovac logu nebezi a zaznam by nikdo nevypsal.
    inline int reportFatalError(const char* what, const std::string& appName)
    {
        std::cerr << "chyba: " << (what ? what : "") << std::endl;
        MessageBoxW(nullptr, errorTextToWide(what).c_str(),
            (errorTextToWide(appName.c_str()) + L" - chyba").c_str(), MB_OK | MB_ICONERROR);
        return 1;
    }

}
