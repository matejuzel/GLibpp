#pragma once

#include <cstddef>

namespace GLibppTests
{

    // Pocitadlo operaci haldy (alokaci i uvolneni) na vlakne, ktere ho
    // vytvorilo, od vzniku do zaniku (Chyba-23). Nevnoruje se. Pocita se pres
    // nahradu operator new / delete celeho testovaciho exe (HeapOps.cpp); v
    // Debug jde sam pres ne i std::vector a std::string.
    struct HeapOpsScope
    {
        HeapOpsScope() noexcept;
        ~HeapOpsScope();
        HeapOpsScope(const HeapOpsScope&) = delete;
        HeapOpsScope& operator=(const HeapOpsScope&) = delete;

        long ops() const noexcept;
    };

    // Dosla pamet: dokud zije, vyhodi na tomtez vlakne kazda alokace vetsi nez
    // maxBytes std::bad_alloc. Nevnoruje se.
    struct HeapLimitScope
    {
        explicit HeapLimitScope(size_t maxBytes) noexcept;
        ~HeapLimitScope();
        HeapLimitScope(const HeapLimitScope&) = delete;
        HeapLimitScope& operator=(const HeapLimitScope&) = delete;
    };

}
