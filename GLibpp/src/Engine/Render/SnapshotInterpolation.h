#pragma once

#include "ZeroAllocStateHistory.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>

namespace GLibpp::Render
{

// Rezerva interpolace: o kolik kroku logiky se obraz drzi za simulaci
// (RenderSettings::interpolationDelay). Cislo nemusi byt cele.
struct InterpolationDelay
{
    static constexpr double kDefault = 2.0;
    static constexpr double kMin = 1.0;     // pod jeden krok neni mezi cim skladat, obraz by cukal porad
    static constexpr double kMax = 8.0;

    // kolik stavu historie je potreba na nejvetsi rezervu (statesNeeded)
    static constexpr size_t kMostStates = static_cast<size_t>(kMax) + 1;

    // hodnota, ktera se opravdu pouzije: mimo rozsah krajni, NaN = vychozi
    static double usable(double steps) noexcept
    {
        if (std::isnan(steps))
        {
            return kDefault;
        }
        return std::clamp(steps, kMin, kMax);
    }

    // Kolik poslednich stavu si pamatovat, aby vizualni cas (o usableSteps kroku
    // pozadu) mel vzdy stav pred sebou i za sebou. usableSteps = vysledek usable().
    static size_t statesNeeded(double usableSteps) noexcept
    {
        assert(usableSteps >= kMin && usableSteps <= kMax);
        return static_cast<size_t>(std::ceil(usableSteps)) + 1;
    }
};

// Vysledek vyberu pro snapshot interpolaci: dva SOUSEDNI stavy historie a
// alfa mezi nimi. Stari je index do historie: 0 = nejnovejsi stav,
// 1 = predchozi, ...
struct SnapshotPair
{
    size_t olderAge = 0;
    size_t newerAge = 0;

    // 0 = starsi stav, 1 = novejsi stav; vzdy v rozsahu <0, 1>
    double alpha = 1.0;

    // Neorezana alfa, jen pro diagnostiku. Uvnitr okna historie je rovna
    // alpha; > 1 znamena, ze vizualni cas uz je ZA nejnovejsim stavem (dalsi
    // stav neprisel vcas, snimek se opakuje); < 0, ze je PRED nejstarsim.
    // Jednotkou je casove rozpeti vybrane dvojice (1.5 = pul rozpeti po
    // nejnovejsim stavu).
    double alphaRaw = 1.0;
};

// Snapshot interpolace: pro vizualni cas visualTime vybere z historie dva
// sousedni stavy a alfu tak, aby stav slozeny z teto dvojice odpovidal
// okamziku visualTime.
//
// count      - pocet stavu, ktere do historie SKUTECNE prisly (aspon 1).
//              Sloty, do kterych se jeste nezapsalo, se nepredavaji - jinak
//              by se pri startu michal skutecny stav s vychozi hodnotou.
// timeOfAge  - volatelne (size_t stari) -> double, casova znacka stavu;
//              vola se jen pro stari < count. Znacky maji se starim ostre
//              klesat (novejsi stav = vetsi cas).
//
// Slibuje (pro konecne vstupy):
//  - olderAge i newerAge jsou < count a alpha je v <0, 1>, nikdy NaN;
//  - pri vice stavech je dvojice sousedni: olderAge == newerAge + 1;
//  - visualTime uvnitr okna historie: dvojice ho obklopuje a plati
//    cas(older) + alpha * (cas(newer) - cas(older)) == visualTime
//    (az na zaokrouhleni v double);
//  - visualTime za nejnovejsim stavem: presne nejnovejsi stav
//    (newerAge == 0, alpha == 1), alphaRaw > 1;
//  - visualTime pred nejstarsim stavem: presne nejstarsi stav
//    (olderAge == count - 1, alpha == 0), alphaRaw < 0;
//  - jediny stav: olderAge == newerAge == 0 - volajici stav pouzije primo,
//    neni co interpolovat; alpha i alphaRaw jsou 1 (nepocita se jako orez);
//  - dva stavy se stejnou znackou (neplatny vstup) deleni nulou nezpusobi;
//    mezi stavy bez casoveho rozpeti se nemicha, alpha je 0 nebo 1.
//
// Cista funkce - zadny vlastni stav, zadne hodiny, zadna alokace. Vola ji
// render vlakno jednou za snimek.
template <typename TimeOfAge>
SnapshotPair selectSnapshotPair(size_t count, TimeOfAge&& timeOfAge, double visualTime)
{
    assert(count >= 1);

    if (count < 2)
    {
        return SnapshotPair{};
    }

    // Zaciname u nejnovejsi dvojice; dokud je visualTime starsi nez starsi
    // clen dvojice, posuneme se o krok do minulosti. Mimo okno historie
    // zustane krajni dvojice a alfa se nize oreze.
    size_t older = 1;
    size_t newer = 0;
    for (size_t age = 1; age + 1 < count; ++age)
    {
        if (visualTime >= timeOfAge(age))
        {
            break;
        }
        older = age + 1;
        newer = age;
    }

    const double timeOlder = timeOfAge(older);
    const double span = timeOfAge(newer) - timeOlder;

    // bez casoveho rozpeti neni mezi cim michat (a nesmi se delit nulou)
    const double raw = (span > 0.0)
        ? (visualTime - timeOlder) / span
        : (visualTime >= timeOlder ? 1.0 : 0.0);

    return SnapshotPair{ older, newer, std::clamp(raw, 0.0, 1.0), raw };
}

// Totez primo nad historii stavu: bere jen stavy, ktere do ni skutecne prisly
// (history.size()), casovou znacku stavu vraci timeOf(const T&).
// Predpoklad: history.size() >= 1.
template <typename T, size_t N, typename TimeOf>
SnapshotPair selectSnapshotPair(const Core::ZeroAllocStateHistory<T, N>& history, TimeOf&& timeOf, double visualTime)
{
    const size_t count = history.size();
    return selectSnapshotPair(
        count,
        [&](size_t age) -> double { return timeOf(history.get(age)); },
        visualTime);
}

}
