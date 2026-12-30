#pragma once

#include <cassert>
#include <cstdint>
#include <limits>
#include <vector>

#include "Handle.h"

namespace GLibpp::Core
{

    // Vedlejsi tabulka k registru: k handlu, ktery vydal nekdo jiny
    // (StableRegistry), pripoji hodnotu typu T. Backendy v ni drzi svou
    // residency - co k meshi nebo texture maji ve sve pameti.
    //
    // Kontrakt:
    //  - find() najde hodnotu, jen kdyz radek patri presne tomuto handlu
    //    (index i generace); neznamy, odebrany, zastaraly i vychozi handle
    //    dava nullptr. Je to jedine misto, kde se platnost posuzuje.
    //  - jeden index = jeden radek: put() s novou generaci nahradi stareho
    //    vlastnika a jeho handle od te chvile neplati
    //  - hodnotu tabulka sama nikdy nenuluje: put() vrati radek s tim, co
    //    v nem zustalo, a erase() ho jen odpoji. Uklidit prostredky (pamet
    //    GPU, target) a vyplnit vsechny polozky je vec volajiciho - jen on
    //    vi jak, a nulovani docasnou hodnotou by v Debugu alokovalo (Chyba-23)
    //  - alokuje jen reserve() a put() s indexem za koncem tabulky; pro handle
    //    ohlaseny pres reserve() uz put() nealokuje ani nehazi
    //  - ukazatel z find() / put() plati do dalsiho reserve() nebo put()
    //  - bez zamku: patri jednomu vlaknu (u backendu render vlaknu)
    template <typename T, typename Tag>
    class HandleMap
    {
    public:
        using Handle = Core::Handle<Tag>;

        [[nodiscard]] T* find(Handle h) noexcept
        {
            return owns(h) ? &rows[h.index].value : nullptr;
        }

        [[nodiscard]] const T* find(Handle h) const noexcept
        {
            return owns(h) ? &rows[h.index].value : nullptr;
        }

        // pripravi radek, hodnotu ani vlastnika nemeni
        void reserve(Handle h)
        {
            assert(h.index != std::numeric_limits<uint32_t>::max());
            if (rows.size() <= h.index)
            {
                rows.resize(size_t(h.index) + 1);
            }
        }

        // radek od ted patri handlu h
        T& put(Handle h)
        {
            reserve(h);
            Row& row = rows[h.index];
            row.generation = h.generation;
            row.used = true;
            return row.value;
        }

        // handle, kteremu radek nepatri, se ignoruje
        void erase(Handle h) noexcept
        {
            if (owns(h))
            {
                rows[h.index].used = false;
            }
        }

        // vsechny pripojene hodnoty (uklid pri zaniku backendu)
        template <typename F>
        void forEach(F&& f)
        {
            for (Row& row : rows)
            {
                if (row.used)
                {
                    f(row.value);
                }
            }
        }

    private:
        struct Row
        {
            T value{};
            uint32_t generation = 0;
            bool used = false;
        };

        bool owns(Handle h) const noexcept
        {
            return h.index < rows.size() && rows[h.index].used
                && rows[h.index].generation == h.generation;
        }

        std::vector<Row> rows;
    };

}
