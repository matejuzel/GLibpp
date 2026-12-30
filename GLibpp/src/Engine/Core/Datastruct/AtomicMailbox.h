#pragma once

#include <atomic>
#include <bit>
#include <cstdint>
#include <type_traits>

namespace GLibpp::Core
{

// Jednomistna atomicka schranka typu "posledni vyhrava": producent set()
// prepisuje obsah, konzument consume() vybira a soucasne vyprazdnuje.
// Cely payload T se pakuje do jednoho uint64_t (bit_cast), takze obe
// operace jsou nedelitelne - zadny roztrzeny par hodnot a set() doruceny
// behem consume() se neztrati (prezije do pristiho consume()).
//
// Urceno pro signalizaci mezi vlakny s jedinym konzumentem (napr. resize
// request logika -> render); producentu smi byt i vic (set je prosty store).
//
// Pozor: "prazdno" je vsech 64 bitu nulovych - hodnota T s celonulovou
// reprezentaci je nerozlisitelna od prazdne schranky (consume ji ohlasi
// jako "nic"). Pro payload, kde je nula platna hodnota, pridej do T
// explicitni priznak platnosti.
//
// Pozadavky na T (hlida je preklad):
//  - presne 8 bajtu; mensi data dopln explicitnim clenem, ne vypln prekladace;
//  - zadna vypln (padding) a kazda hodnota jen jeden bitovy zapis
//    (std::has_unique_object_representations). Bajty vyplne maji neurceny
//    obsah: bit_cast by z nich udelal neurcenou hodnotu a pravidlo
//    "prazdno = same nuly" by prestalo platit. Samotna velikost to nezaruci -
//    struct { uint8_t a; uint32_t b; } ma 8 bajtu a tri z nich jsou vypln.
//    Vedlejsi dusledek: neprojde ani typ s float/double (+0 a -0 jsou dva
//    zapisy teze hodnoty); takovy payload prenasej jako jeho bitovy obraz
//    v celociselnych clenech.
template <typename T>
class AtomicMailbox
{

    static_assert(std::is_trivially_copyable_v<T>, "T se prenasi bitovou kopii");
    static_assert(sizeof(T) == sizeof(uint64_t), "T musi presne vyplnit 64 bitu (padding doplnit explicitne)");
    static_assert(std::has_unique_object_representations_v<T>,
        "T nesmi obsahovat vypln ani float/double - bity vyplne jsou neurcene");

    std::atomic<uint64_t> slot{ 0 };

public:

    void set(const T& value)
    {
        slot.store(std::bit_cast<uint64_t>(value), std::memory_order_release);
    }

    // vraci false, kdyz je schranka prazdna; jinak vybere obsah do out
    bool consume(T& out)
    {
        // levna kontrola bez RMW pro bezny prazdny pripad
        if (slot.load(std::memory_order_relaxed) == 0)
        {
            return false;
        }
        uint64_t bits = slot.exchange(0, std::memory_order_acquire);
        if (bits == 0)
        {
            return false; // producent mezitim prepsal celonulovou hodnotou
        }
        out = std::bit_cast<T>(bits);
        return true;
    }
};

}
