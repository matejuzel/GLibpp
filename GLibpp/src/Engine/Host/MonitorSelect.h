#pragma once

#include <format>         // WindowWin32.h pouziva std::format a neincluduje ho
#include "WindowWin32.h"

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace GLibpp::Host {

    // Vybere obrazovku pro okno: ze seznamu obrazovek a zapisu volby vrati
    // systemove jmeno zarizeni, ktere ceka WindowWin32::build().
    //
    // Zapis volby (Settings::monitor):
    //   "smallest"   obrazovka s nejmensi plochou; pri shode ma prednost ta,
    //                ktera neni hlavni. Okno tak nezabira hlavni, typicky
    //                vetsi obrazovku. Rozmery jsou takove, jak je system
    //                hlasi aplikaci (pri skalovani DPI logicke, ne fyzicke).
    //   "primary"    hlavni obrazovka; kdyz zadna neni oznacena, prvni v seznamu
    //   "secondary"  prvni obrazovka, ktera neni hlavni
    //   "0", "1"...  poradi v seznamu
    //   cokoli jineho se bere jako jmeno zarizeni ("\\.\DISPLAY1") a vraci
    //   se tak, jak je; jestli existuje, zjisti az WindowWin32::build().
    //
    // Prazdny retezec ve vysledku znamena "vychozi umisteni okna". Vraci se,
    // kdyz je seznam obrazovek nebo zapis prazdny, kdyz neni zadna vedlejsi
    // obrazovka a kdyz poradi v seznamu neexistuje (posledni dva pripady se
    // vypisi na standardni vystup).
    //
    // Cista funkce az na ten vypis: na okno ani na system nesaha.
    inline std::wstring selectMonitor(const std::vector<Platform::WindowWin32::MonitorData>& monitors,
                                      const std::string& spec)
    {
        if (monitors.empty() || spec.empty()) return L"";

        if (spec == "smallest") {
            const auto* best = &monitors.front();
            for (const auto& m : monitors) {
                const int64_t area = int64_t(m.width) * m.height;
                const int64_t bestArea = int64_t(best->width) * best->height;
                if (area < bestArea || (area == bestArea && best->isPrimary && !m.isPrimary)) best = &m;
            }
            return best->name;
        }

        if (spec == "primary") {
            for (const auto& m : monitors) if (m.isPrimary) return m.name;
            return monitors.front().name;   // zadna neni oznacena jako hlavni
        }

        if (spec == "secondary") {
            for (const auto& m : monitors) if (!m.isPrimary) return m.name;
            std::cout << "monitor = secondary, ale vedlejsi obrazovka neni - okno pujde na vychozi misto" << std::endl;
            return L"";
        }

        // poradi v seznamu
        if (spec.find_first_not_of("0123456789") == std::string::npos) {
            // prevod po cislicich se zastavi, jakmile je poradi mimo seznam -
            // libovolne dlouhe cislo tak nepretece ani nevyhodi vyjimku
            size_t idx = 0;
            for (const char digit : spec) {
                idx = idx * 10 + size_t(digit - '0');
                if (idx >= monitors.size()) break;
            }
            if (idx < monitors.size()) return monitors[idx].name;
            std::cout << "monitor " << spec << " neexistuje (obrazovek je "
                      << monitors.size() << ") - okno pujde na vychozi misto" << std::endl;
            return L"";
        }

        // jmeno zarizeni - overi se az ve WindowWin32::build(), tady jen prevod
        return std::wstring(spec.begin(), spec.end());
    }

}
