#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <filesystem>
#include <string>

namespace GLibpp::Platform
{

    // Slozka, ve ktere lezi exe tohoto procesu (absolutni). Smi kterekoli
    // vlakno; alokuje. Kdyz ji Windows nevrati, prazdna cesta.
    inline std::filesystem::path executableDirectory()
    {
        // delku cesty Windows predem nerekne; useknutou pozna podle plneho bufferu
        std::wstring path(MAX_PATH, L'\0');
        for (;;)
        {
            const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
            if (length == 0)
            {
                return {};
            }
            if (length < path.size())
            {
                path.resize(length);
                return std::filesystem::path(path).parent_path();
            }
            if (path.size() > 32768)
            {
                return {};   // nejdelsi mozna cesta ve Windows
            }
            path.resize(path.size() * 2);
        }
    }

}
