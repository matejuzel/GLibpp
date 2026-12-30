#pragma once

#include <atomic>
#include <cassert>

namespace GLibpp::Core
{

    // Chyba programatora na hranici API enginu (CLAUDE.md, Errors and
    // reporting; backlog Stabilita-6): porusene volani zastavi v Debug assert,
    // v Release ho volajici preskoci a jednou nahlasi pres Core::Log. Volajici
    // hlasi DRIV, nez zavola GLIBPP_CONTRACT_ASSERT, takze hlaseni vznikne
    // i v Debug.
    //
    // Cena: hlaseni a assert jen na ceste selhani. Kontrolu samu (porovnani,
    // vyhledani handlu v registru) plati volajici kazdym volanim - proto se
    // dela jen na hranici API, ne uvnitr enginu.
    //
    // Assert jde vypnout jedine pro test (ScopedContractAssertsOff), aby test
    // v Debug videl chovani z Release. Nic jineho ho vypinat nema.
    namespace detail
    {
        inline std::atomic<bool> contractAssertsEnabled{ true };
    }

    inline bool contractAssertsEnabled() noexcept
    {
        return detail::contractAssertsEnabled.load(std::memory_order_relaxed);
    }

    // Jen pro testy: po dobu sve existence vypne assert porusenych kontraktu.
    // Neni vnorovatelny pres vlakna; testy bezi na jednom vlakne.
    class ScopedContractAssertsOff
    {
    public:
        ScopedContractAssertsOff() noexcept : previous(detail::contractAssertsEnabled.exchange(false)) {}

        ~ScopedContractAssertsOff()
        {
            detail::contractAssertsEnabled.store(previous);
        }

        ScopedContractAssertsOff(const ScopedContractAssertsOff&) = delete;
        ScopedContractAssertsOff& operator=(const ScopedContractAssertsOff&) = delete;
    private:
        bool previous;
    };

}

// Debug: assert(cond), pokud ho test nevypnul. Release: nic (jako assert).
// msg je retezcovy literal, ktery assert vypise s podminkou.
#define GLIBPP_CONTRACT_ASSERT(cond, msg) \
    assert(((cond) || !::GLibpp::Core::contractAssertsEnabled()) && msg)
