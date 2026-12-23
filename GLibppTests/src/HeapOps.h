#pragma once

namespace GLibppTests {

    // Pocitadlo operaci haldy (alokaci i uvolneni) na vlakne, ktere ho
    // vytvorilo, od vzniku do zaniku (Chyba-23). Nevnoruje se. Pocita se pres
    // nahradu operator new / delete celeho testovaciho exe (HeapOps.cpp); v
    // Debug jde sam pres ne i std::vector a std::string.
    struct HeapOpsScope {
        HeapOpsScope() noexcept;
        ~HeapOpsScope();
        HeapOpsScope(const HeapOpsScope&) = delete;
        HeapOpsScope& operator=(const HeapOpsScope&) = delete;

        long ops() const noexcept;
    };

}
