#pragma once

#include <vector>
#include <memory>
#include <limits>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <string>

namespace GLibpp::Core {

template<typename T>
class StableRegistry {
public:

    struct Handle {
        // default = INVALID, aby default-konstruovany handle nikdy omylem nemiril na slot 0
        uint32_t index = std::numeric_limits<uint32_t>::max();
        uint32_t generation = 0;

        bool operator==(const Handle& other) const
        {
            return index == other.index && generation == other.generation;
        }

        friend std::ostream& operator<<(std::ostream& os, const Handle& h) {
            return os << "Handle(index=" << h.index << ", generation=" << h.generation << ")";
        }
    };

    static constexpr Handle INVALID{ std::numeric_limits<uint32_t>::max(), 0 };


    StableRegistry() = default;

    StableRegistry(const StableRegistry&) = delete;
    StableRegistry& operator=(const StableRegistry&) = delete;

    // Kontrakt registru:
    //  - handle plati, dokud objekt nekdo neodebere pres remove(); handle na
    //    odebrany objekt uz nikdy platny nebude, ani kdyz se jeho slot pouzije
    //    znovu (hlida generace)
    //  - adresa objektu se po celou dobu jeho zivota nemeni
    //  - uvolnene sloty se pouzivaji znovu driv, nez registr vyroste: index
    //    handlu je vzdy mensi nez nejvyssi pocet soucasne zivych objektu.
    //    Backendy si podle handle.index vedou vedlejsi tabulky (residency),
    //    takze by s nerecyklovanymi indexy rostly bez omezeni
    //  - add() a reset() pri vyjimce z konstruktoru T nechaji registr i vsechny
    //    existujici handly presne tak, jak byly
    template<typename... Args>
    Handle add(Args&&... args) {
        // Objekt se vytvori DRIV, nez se sahne na stav registru: kdyz jeho
        // konstruktor vyhodi, registr zustava presne takovy, jaky byl. Drive se
        // volny slot odebral z freeListu jeste pred konstrukci a pri vyjimce
        // se nenavratne ztratil.
        auto fresh = std::make_unique<T>(std::forward<Args>(args)...);

        uint32_t index;

        if (!freeList.empty()) {
            index = freeList.back();
            freeList.pop_back();
            slots[index].item = std::move(fresh);
        }
        else {
            assert(slots.size() < std::numeric_limits<uint32_t>::max());
            index = static_cast<uint32_t>(slots.size());

            // jediny push_back: bud se slot prida cely, nebo vubec (objekt
            // i jeho generace ziji v jednom zaznamu, nemaji se jak rozejit)
            slots.push_back(Slot{ std::move(fresh), 0 });
        }

        return Handle{ index, slots[index].generation };
    }

    void remove(Handle h) {
        if (!isValid(h)) return;

        // misto ve freeListu se zajisti driv, nez se objekt znici - kdyby
        // push_back selhal, registr zustane beze zmeny
        freeList.push_back(h.index);

        slots[h.index].item.reset();
        slots[h.index].generation++;
    }

    bool isValid(Handle h) const {
        if (h == INVALID) return false;
        if (h.index >= slots.size()) return false;
        const Slot& slot = slots[h.index];
        return slot.item != nullptr && slot.generation == h.generation;
    }

    // iterace pres vsechny zive polozky (handle + data) - napr. upload geometrie do backendu
    template<typename F>
    void forEach(F&& f) const {
        for (uint32_t i = 0; i < slots.size(); ++i) {
            if (slots[i].item) f(Handle{ i, slots[i].generation }, *slots[i].item);
        }
    }

    T& get(Handle h) {
        assert(isValid(h));
        return *slots[h.index].item;
    }

    const T& get(Handle h) const {
        assert(isValid(h));
        return *slots[h.index].item;
    }

    template<typename... Args>
    void reset(Handle h, Args&&... args) {
        assert(isValid(h));

        // Nový objekt se vytvoří DŘÍV, než se starý zahodí: když jeho konstruktor
        // vyhodí, slot dál drží původní objekt a handle zůstává platný. Dříve se
        // starý objekt zničil napřed a po výjimce zůstal slot prázdný = handle
        // navždy mrtvý. Cena: oba objekty krátce existují zároveň (u render
        // targetu dvojnásobná paměť po dobu výměny).
        auto fresh = std::make_unique<T>(std::forward<Args>(args)...);

        // starý objekt zaniká až tady, přiřazením
        slots[h.index].item = std::move(fresh);

        // generace se NEMĚNÍ → handle zůstává validní
    }

private:
    // Objekt a jeho generace v jednom zaznamu: jedno pole misto dvou
    // paralelnich, ktera by se musela hlidat, aby zustala stejne dlouha.
    // Objekt sam zije na halde (unique_ptr), takze jeho adresa se nemeni,
    // ani kdyz pole slotu roste.
    struct Slot {
        std::unique_ptr<T> item;
        uint32_t generation = 0;
    };

    std::vector<Slot> slots;
    std::vector<uint32_t> freeList;
};

}

