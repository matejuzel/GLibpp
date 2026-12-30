#pragma once

#include <atomic>
#include <cstddef>
#include <memory>
#include <type_traits>
#include <utility>

namespace GLibpp::Core
{

// Omezena fronta bez zamku pro PRAVE DVE vlakna: jedno vklada (tryPush),
// druhe vybira (tryPop). Prvky se presouvaji (T muze vlastnit pamet -
// retezec, vektor), poradi je FIFO a zadna operace neceka: plna fronta
// vklad odmitne (false) a volajici to zkusi pozdeji, prazdna vrati false.
//
// Pamet: `capacity` mist se alokuje jednou v konstruktoru; vklad ani vyber
// samy nealokuji ani neuvolnuji (presun do existujiciho mista, zadny docasny
// prvek - ani v Debugu, kde kazdy novy std::vector / std::string alokuje
// pomocny objekt; Chyba-23). Uvolneni pameti, kterou prvek vlastni, probehne
// u toho, kdo ho vybral. Pozadavek na T: presun zdroj vyprazdni (jako
// kontejnery std) - misto po vyberu drzi presunuty prvek, dokud ho dalsi
// vklad neprepise.
//
// Vlakna: tryPush a full smi volat jen producent, tryPop a empty jen
// konzument. Druhy producent nebo konzument je chyba (fronta to nepozna).
// Mezi nimi jen dva atomicke indexy (release/acquire), zadny zamek.
template <typename T>
class SpscQueue
{

    static_assert(std::is_default_constructible_v<T>, "misto fronty drzi zkonstruovany prvek");
    static_assert(std::is_nothrow_move_assignable_v<T>, "presun do mista nesmi vyhodit");

public:

    // capacity >= 1: kolik prvku se do fronty vejde naraz
    explicit SpscQueue(size_t capacity)
        : slots(std::make_unique<T[]>(capacity + 1))
        , size(capacity + 1)   // jedno misto zustava prazdne: odlisi plnou frontu od prazdne
    {
    }

    SpscQueue(const SpscQueue&) = delete;
    SpscQueue& operator=(const SpscQueue&) = delete;

    // --- producent ---

    // Vlozi prvek na konec. Plna fronta: vrati false a prvek NECHA volajicimu
    // (presune se jen pri uspechu).
    bool tryPush(T& item) noexcept
    {
        if (full())
        {
            return false;
        }
        const size_t end = tail.load(std::memory_order_relaxed);
        slots[end] = std::move(item);
        tail.store(next(end), std::memory_order_release);
        return true;
    }

    bool tryPush(T&& item) noexcept
    {
        return tryPush(item);
    }

    // Neni misto? false = nasledujici tryPush projde (misto jen pribyva) -
    // producent tak prvek, ktery by se nevesel, nemusi vubec vyrabet.
    bool full() const noexcept
    {
        return next(tail.load(std::memory_order_relaxed)) == head.load(std::memory_order_acquire);
    }

    // --- konzument ---

    // Vybere prvek ze zacatku do `out`. Prazdna fronta: false, out se nemeni.
    bool tryPop(T& out) noexcept
    {
        const size_t begin = head.load(std::memory_order_relaxed);
        if (begin == tail.load(std::memory_order_acquire))
        {
            return false;      // prazdno
        }
        out = std::move(slots[begin]);   // misto zustane vyprazdnene presunem
        head.store(next(begin), std::memory_order_release);
        return true;
    }

    bool empty() const noexcept
    {
        return head.load(std::memory_order_relaxed) == tail.load(std::memory_order_acquire);
    }

    size_t capacity() const noexcept
    {
        return size - 1;
    }

private:

    // misto za danym; za poslednim je zase prvni
    size_t next(size_t index) const noexcept
    {
        return (index + 1 == size) ? 0 : index + 1;
    }

    std::unique_ptr<T[]> slots;
    const size_t size;
    alignas(64) std::atomic<size_t> head{ 0 };   // pise jen konzument
    alignas(64) std::atomic<size_t> tail{ 0 };   // pise jen producent
};

}
