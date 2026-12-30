#pragma once

#include <cstdint>
#include <limits>

namespace GLibpp::Core
{

    // Odkaz na objekt v registru (StableRegistry): index slotu a generace.
    //
    // Tag rozlisuje druhy handlu, nic jineho: Handle<A> a Handle<B> jsou
    // ruzne typy a nejdou zamenit ani priradit jeden do druheho. Tag staci
    // dopredne deklarovat - typ handlu tak nezavisi na tom, CO a KDE je
    // ulozene. Proto muze byt handle render targetu jeden typ pro vsechny
    // backendy (Render::TargetHandle), prestoze kazdy backend uklada jinou
    // tridu targetu (backlog Engine-1).
    //
    // Kontrakt:
    //  - vychozi (default-konstruovany) handle je neplatny a rovna se
    //    StableRegistry<..., Tag>::INVALID; nikdy nemiri na slot 0
    //  - dva handly jsou si rovny, prave kdyz maji stejny index i generaci
    //  - je trivialne kopirovatelny a nic nevlastni (smi byt v draw commandu
    //    i ve stavu sveta, ktery se kopiruje mezi vlakny)
    //  - o platnosti rozhoduje jen registr, ktery ho vydal (isValid)
    template <typename Tag>
    struct Handle
    {
        uint32_t index = std::numeric_limits<uint32_t>::max();
        uint32_t generation = 0;

        friend constexpr bool operator==(const Handle&, const Handle&) = default;
    };

}
