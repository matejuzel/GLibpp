#pragma once

#include <cstddef>
#include <utility>

namespace GLibpp::Core
{

// Ring poslednich N stavu (bez alokaci) - historie pro snapshot interpolaci.
// N = 2 je klasicky prev/curr par; vetsi N umoznuje vybrat par stavu, ktery
// cilovy (vizualni) cas skutecne obklopuje, i kdyz se render drzi vic nez
// jeden tick za simulaci (viz kInterpDelayTicks ve FramePipeline).
//
// Vsech N slotu existuje od zacatku a nese vychozi hodnotu (nebo hodnotu z
// konstruktoru); get() je proto platne pro kazde stari < N. Kolik stavu do
// historie SKUTECNE prislo, rika size() - kdo ze stavu neco pocita (napr.
// interpolaci), smi sahat jen na stari < size(), jinak by pracoval se slotem,
// do ktereho nikdo nic nevlozil.
//
// Patri jednomu vlaknu, zadna synchronizace.
template <typename T, size_t N = 2>
class ZeroAllocStateHistory
{
    static_assert(N >= 2, "historie potrebuje aspon dva stavy (prev/curr)");

public:
    ZeroAllocStateHistory()
    {
        for (size_t i = 0; i < N; ++i)
        {
            history[i] = T();
        }
    }

    explicit ZeroAllocStateHistory(const T& initial_value)
    {
        for (size_t i = 0; i < N; ++i)
        {
            history[i] = initial_value;
        }
    }

    // Totez s hodnotami z make() - pro T, ktere jde jen presouvat (unique_ptr).
    struct FilledBy {};
    template <typename Make>
    ZeroAllocStateHistory(FilledBy, Make&& make)
    {
        for (size_t i = 0; i < N; ++i)
        {
            history[i] = make();
        }
    }

    // Zakážeme kopírování/přesouvání držáku historie
    ZeroAllocStateHistory(const ZeroAllocStateHistory&) = delete;
    ZeroAllocStateHistory& operator=(const ZeroAllocStateHistory&) = delete;
    ZeroAllocStateHistory(ZeroAllocStateHistory&&) = delete;
    ZeroAllocStateHistory& operator=(ZeroAllocStateHistory&&) = delete;

    // --- MANIPULACE A ZÁPIS ---

    // Posune ring a vrátí referenci na nový aktuální stav pro zápis
    T& advance_and_get_current()
    {
        head = (head + 1) % N;
        if (count < N)
        {
            ++count;
        }
        return history[head];
    }

    void advance_and_load_current(const T& state)
    {
        advance_and_get_current() = state;
    }

    void advance_and_load_current(T&& state)
    {
        advance_and_get_current() = std::move(state);
    }

    // --- PŘÍSTUP PRO ČTENÍ ---

    // stav podle stari: age 0 = nejnovejsi, age 1 = predchozi, ... age N-1 = nejstarsi
    const T& get(size_t age) const
    {
        return history[(head + N - (age % N)) % N];
    }

    const T& get_current() const
    {
        return get(0);
    }

    const T& get_previous() const
    {
        return get(1);
    }

    static constexpr size_t capacity()
    {
        return N;
    }

    // pocet stavu, ktere byly do historie vlozeny; roste od 0 a zastavi se na N
    // (pocatecni vypln slotu se nepocita)
    size_t size() const
    {
        return count;
    }

private:
    T history[N];
    size_t head = 0; // index nejnovejsiho stavu
    size_t count = 0; // kolik stavu bylo vlozeno (nejvys N)
};

}
