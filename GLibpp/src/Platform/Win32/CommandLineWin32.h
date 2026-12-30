#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#pragma comment(lib, "Shell32.lib")

namespace GLibpp::Platform
{

    // Argumenty prikazove radky v UTF-8 - cesty v enginu jsou UTF-8
    // (Core/Utf8Path.h). argv z main je v ANSI kodove strance (cp1250 na
    // ceskych Windows), takze cesta s diakritikou z argv by se v loaderu
    // nenasla a znaky mimo kodovou stranku se ztrati uplne.

    // Rozdeli prikazovou radku v UTF-16 podle pravidel Windows
    // (CommandLineToArgvW: uvozovky, zpetna lomitka; "" uvnitr uvozovek a \"
    // se vykladaji trochu jinak nez argv z CRT) a kazdy argument prevede do
    // UTF-8. Prvni prvek je program, jako argv[0]. Prazdna nebo nullptr
    // radka = prazdny seznam (CommandLineToArgvW by vratil cestu k exe).
    // Ciste, smi kterekoli vlakno; alokuje. Selhani Windows = chyba
    // prostredi pri startu: std::runtime_error s mistem.
    inline std::vector<std::string> commandLineToUtf8(const wchar_t* commandLine)
    {
        std::vector<std::string> args;
        if (commandLine == nullptr || commandLine[0] == L'\0')
        {
            return args;
        }

        int count = 0;
        // LocalFree i pri vyjimce z alokace nize
        const std::unique_ptr<LPWSTR, decltype(&LocalFree)> wide(CommandLineToArgvW(commandLine, &count), &LocalFree);
        if (!wide)
        {
            throw std::runtime_error("commandLineToUtf8: CommandLineToArgvW selhal (chyba "
                + std::to_string(GetLastError()) + ")");
        }

        args.reserve(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i)
        {
            const wchar_t* arg = wide.get()[i];
            if (arg[0] == L'\0')
            {
                args.emplace_back();
                continue;
            }
            const int length = WideCharToMultiByte(CP_UTF8, 0, arg, -1, nullptr, 0, nullptr, nullptr);
            if (length <= 0)
            {
                throw std::runtime_error("commandLineToUtf8: argument " + std::to_string(i)
                    + " nejde prevest do UTF-8");
            }
            std::string utf8(static_cast<size_t>(length), '\0');
            WideCharToMultiByte(CP_UTF8, 0, arg, -1, utf8.data(), length, nullptr, nullptr);
            utf8.resize(static_cast<size_t>(length) - 1); // bez koncove nuly
            args.push_back(std::move(utf8));
        }
        return args;
    }

    // Argumenty tohoto procesu v UTF-8 (GetCommandLineW) - nahrada argv
    // v main. Prvni prvek je program.
    inline std::vector<std::string> commandLineArgumentsUtf8()
    {
        return commandLineToUtf8(GetCommandLineW());
    }

}
