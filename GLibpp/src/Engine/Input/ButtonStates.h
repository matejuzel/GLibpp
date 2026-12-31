#pragma once

#include <array>
#include <atomic>
#include <cassert>
#include <cstddef>

namespace GLibpp::Input
{

    // Stav N tlacitek pro logiku s pevnym krokem - spolecny zaklad klavesnice
    // (Keyboard) a tlacitek mysi (Mouse).
    //
    // Jedna strana zapisuje, co se prave deje (set, releaseAll). Druha si
    // jednou na zacatku kazdeho kroku stav "zmrazi" (update) a po cely krok
    // cte nemenny snimek (isDown, wasPressed, wasReleased).
    //
    // Stisk se pamatuje az do pristiho update(): tlacitko stisknute i pustene
    // mezi dvema kroky je v nasledujicim kroku videt jako drzene a prave
    // stisknute a krok pote se pusti. Rozlisi se tim "nic" od "kratky stisk";
    // nerozlisi se pocet stisku mezi dvema kroky ani kratke pusteni drzeneho
    // tlacitka (vypada jako neprerusene drzeni).
    //
    // Vlakna: prave DVE. Jedno ZAPISUJE (vlakno, ktere pumpuje zpravy okna:
    // set, releaseAll), druhe CTE (vlakno logiky: update a dotazy). Mezi nimi
    // jdou jen atomicke priznaky po tlacitkach, bez zamku - ani jedna strana
    // nikdy neceka. Kdyz zapis prijde presne behem update(), uvidi ho logika
    // bud v tomto kroku, nebo az v pristim; zadny stisk se neztrati, nezdvoji
    // a tlacitko nezustane viset.
    // Kvuli atomickym clenum nejde objekt kopirovat.
    template <size_t N>
    class ButtonStates
    {
    public:

        // --- ZAPIS (vlakno okna) ---

        // Tlacitko index je stisknute (true) nebo pustene (false).
        // Index mimo rozsah se ignoruje (v Debug assert).
        void set(size_t index, bool isDown)
        {
            assert(index < N);
            if (index >= N)
            {
                return;
            }

            // Nejdriv zapamatovany stisk, potom surovy stav (update() cte v
            // opacnem poradi): kdyz update() uvidi tlacitko drzene, vybere
            // ve stejnem kroku i jeho zapamatovany stisk a ten se v pristim
            // kroku neprojevi podruhe.
            if (isDown)
            {
                m_pressedSinceUpdate[index].store(true, std::memory_order_release);
            }
            m_raw[index].store(isDown, std::memory_order_release);
        }

        // "Pusti" vsechna tlacitka - kdyz okno prestane dostavat vstup a
        // jejich uvolneni uz neprijde. Pristi update() je vyhodnoti jako
        // uvolnena (wasReleased). Stisk, ktery jeste zadny krok nevidel,
        // zustava zapamatovany: pristi krok ho uvidi a krok pote se pusti.
        void releaseAll()
        {
            for (auto& button : m_raw)
            {
                button.store(false, std::memory_order_release);
            }
        }

        // --- CTENI (vlakno logiky) ---

        // Zmrazi stav pro tento krok. Vola se JEDNOU na zacatku kazdeho kroku.
        void update()
        {
            m_previous = m_current;

            // Zapamatovany stisk se vybira jednou nedelitelnou operaci, takze
            // se zadny neztrati.
            for (size_t i = 0; i < N; ++i)
            {
                const bool down = m_raw[i].load(std::memory_order_acquire);
                const bool pressed = m_pressedSinceUpdate[i].exchange(false, std::memory_order_acq_rel);
                if (!down)
                {
                    m_hidden[i] = false;
                }
                m_current[i] = (down || pressed) && !m_hidden[i];
            }
        }

        // Zatajit tlacitka tomu, kdo bude cist dal: v tomto kroku jsou vsechna
        // pustena a drzene zustane pustene i v dalsich krocich, dokud ho
        // uzivatel opravdu nepusti. Vola se po update(), kazdy krok, ve kterem
        // vstup patri nekomu jinemu nez hre (otevrena konzole).
        void hide()
        {
            for (size_t i = 0; i < N; ++i)
            {
                m_hidden[i] = m_hidden[i] || m_current[i];
                m_current[i] = false;
            }
        }

        // Je tlacitko v tomto kroku drzene? (index mimo rozsah: ne)
        bool isDown(size_t index) const
        {
            return index < N && m_current[index];
        }

        // Bylo stisknuto presne v tomto kroku?
        bool wasPressed(size_t index) const
        {
            return index < N && m_current[index] && !m_previous[index];
        }

        // Bylo uvolneno presne v tomto kroku?
        bool wasReleased(size_t index) const
        {
            return index < N && !m_current[index] && m_previous[index];
        }

    private:
        // zapisuje vlakno okna, cte update()
        std::array<std::atomic<bool>, N> m_raw{};
        std::array<std::atomic<bool>, N> m_pressedSinceUpdate{};

        // zmrazeny stav - jen vlakno logiky
        std::array<bool, N> m_current{};
        std::array<bool, N> m_previous{};
        std::array<bool, N> m_hidden{};   // drzene pri hide, ceka na pusteni
    };

}
