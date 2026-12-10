#pragma once

#include "ButtonStates.h"
#include "MouseButton.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace GLibpp::Core {

    // Stav mysi pro logiku s pevnym krokem: poloha kurzoru v okne a tlacitka.
    //
    // Okno zapisuje, co se prave deje (setPosition, setButtonState,
    // releaseAll), logika si jednou na zacatku kroku stav zmrazi (update) a
    // po cely krok cte nemenny snimek.
    //
    // Poloha je v pixelech klientske plochy okna, pocatek vlevo nahore, x
    // doprava, y dolu. Pri tazeni s drzenym tlacitkem chodi i poloha mimo
    // okno, takze souradnice mohou byt zaporne nebo vetsi nez okno.
    // deltaX/deltaY je posun mezi timto a predchozim krokem; kolik pohybu
    // mezi kroky probehlo, se nerozlisuje. Dokud okno zadnou polohu
    // neohlasilo, je poloha (0, 0) a posun nulovy; prvni ohlasena poloha se
    // jako posun nepocita (kurzor "neskocil" z rohu okna).
    //
    // Tlacitka se chovaji jako klavesy (ButtonStates.h): kliknuti kratsi nez
    // krok logiky je videt prave jeden krok.
    //
    // Vlakna: prave DVE, stejne jako u klavesnice - vlakno okna ZAPISUJE,
    // vlakno logiky CTE (update a dotazy). Mezi nimi jdou jen atomicke
    // hodnoty, bez zamku. Kvuli nim nejde objekt kopirovat.
    class Mouse {
    public:

        // --- ZAPIS (vlakno okna) ---

        // Okno hlasi polohu kurzoru v klientske plose.
        void setPosition(int x, int y) {
            m_rawPosition.store(pack(x, y), std::memory_order_release);
            m_rawPositionKnown.store(true, std::memory_order_release);
        }

        // Okno hlasi stisk nebo pusteni tlacitka.
        void setButtonState(MouseButton button, bool isDown) {
            m_buttons.set(static_cast<size_t>(button), isDown);
        }

        // Ztrata fokusu nebo zachyceni mysi: vsechna tlacitka se pusti, jejich
        // uvolneni uz okno nedostane. Poloha zustava.
        void releaseAll() {
            m_buttons.releaseAll();
        }

        // --- CTENI (vlakno logiky) ---

        // Zmrazi polohu a tlacitka pro tento krok; JEDNOU na zacatku kazdeho kroku.
        void update() {
            m_buttons.update();

            if (!m_rawPositionKnown.load(std::memory_order_acquire)) return;

            int x = 0, y = 0;
            unpack(m_rawPosition.load(std::memory_order_acquire), x, y);
            if (!m_positionKnown) {
                // prvni ohlasena poloha: neni odkud merit posun
                m_positionKnown = true;
                m_x = x;
                m_y = y;
            }
            m_previousX = m_x;
            m_previousY = m_y;
            m_x = x;
            m_y = y;
        }

        // poloha kurzoru v tomto kroku
        int x() const { return m_x; }
        int y() const { return m_y; }

        // posun kurzoru proti predchozimu kroku
        int deltaX() const { return m_x - m_previousX; }
        int deltaY() const { return m_y - m_previousY; }

        // Je tlacitko v tomto kroku drzene?
        bool isDown(MouseButton button) const {
            return m_buttons.isDown(static_cast<size_t>(button));
        }

        // Bylo tlacitko stisknuto presne v tomto kroku?
        bool wasPressed(MouseButton button) const {
            return m_buttons.wasPressed(static_cast<size_t>(button));
        }

        // Bylo tlacitko uvolneno presne v tomto kroku?
        bool wasReleased(MouseButton button) const {
            return m_buttons.wasReleased(static_cast<size_t>(button));
        }

    private:
        // x v hornich 32 bitech, y v dolnich; oboji se znamenkem
        static uint64_t pack(int x, int y) {
            return (static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32) | static_cast<uint32_t>(y);
        }
        static void unpack(uint64_t packed, int& x, int& y) {
            x = static_cast<int32_t>(static_cast<uint32_t>(packed >> 32));
            y = static_cast<int32_t>(static_cast<uint32_t>(packed));
        }

        // zapisuje vlakno okna, cte update(); poloha jednim atomikem, aby se
        // x a y nikdy neprecetly ze dvou ruznych zprav
        std::atomic<uint64_t> m_rawPosition{ 0 };
        std::atomic<bool> m_rawPositionKnown{ false };

        ButtonStates<static_cast<size_t>(MouseButton::Count)> m_buttons;

        // zmrazena poloha - jen vlakno logiky
        bool m_positionKnown = false;
        int m_x = 0, m_y = 0;
        int m_previousX = 0, m_previousY = 0;
    };

}
