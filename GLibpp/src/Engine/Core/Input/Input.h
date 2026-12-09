#pragma once
#include <vector>
#include <array>
#include <algorithm>
#include <atomic>
#include <cstddef>

namespace GLibpp::Core {


    // Stav klávesnice pro logiku s pevným krokem.
    //
    // Okno zapisuje, co se právě děje (setKeyState, releaseAll); logika si
    // jednou na začátku každého kroku stav "zmrazí" (update) a po celý krok
    // čte neměnný snímek (isDown, wasPressed, wasReleased).
    //
    // Stisk se pamatuje až do příštího update(): klávesa stisknutá i puštěná
    // mezi dvěma kroky je v následujícím kroku vidět jako držená a právě
    // stisknutá a krok poté se pustí. Rozliší se tím "nic" od "krátký stisk";
    // nerozliší se počet stisků mezi dvěma kroky ani krátké puštění držené
    // klávesy (vypadá jako nepřerušené držení).
    //
    // Vlákna: právě DVĚ. Jedno ZAPISUJE (vlákno, které pumpuje zprávy okna:
    // setKeyState, releaseAll), druhé ČTE (vlákno logiky: update, isDown,
    // wasPressed, wasReleased, reset). Mezi nimi jdou jen atomické příznaky
    // po klávesách, bez zámku - ani jedna strana nikdy nečeká. Když zápis
    // přijde přesně během update(), uvidí ho logika buď v tomto kroku, nebo
    // až v příštím; žádný stisk se neztratí, nezdvojí a klávesa nezůstane viset.
    // Kvůli atomickým členům nejde objekt kopírovat.
    class Keyboard {
    public:

        // --- ZÁPIS (vlákno okna) ---

        // Okno hlásí stisk nebo puštění klávesy.
        void setKeyState(unsigned char vkey, bool isDown) {
            // Nejdriv zapamatovany stisk, potom surovy stav (update() cte v
            // opacnem poradi): kdyz update() uvidi klavesu drzenou, vybere
            // ve stejnem kroku i jeji zapamatovany stisk a ten se v pristim
            // kroku neprojevi podruhe.
            if (isDown) m_pressedSinceUpdate[vkey].store(true, std::memory_order_release);
            m_rawInput[vkey].store(isDown, std::memory_order_release);
        }

        /**
            * Ztráta focusu okna: "pustí" všechny klávesy v surové schránce -
            * jejich uvolnění už okno nedostane a zůstaly by navždy držené.
            * Stabilní stavy nechává být, takže příští update() klávesy korektně
            * vyhodnotí jako uvolněné (wasReleased) - na rozdíl od reset(), po
            * kterém by hrana uvolnění zmizela. Stisk, který ještě žádný krok
            * neviděl, zůstává zapamatovaný: příští krok ho uvidí a krok poté
            * se klávesa pustí.
            */
        void releaseAll() {
            for (auto& key : m_rawInput) key.store(false, std::memory_order_release);
        }

        // --- ČTENÍ (vlákno logiky) ---

        /**
            * Synchronizuje stavy. Volá se JEDNOU na začátku každého kroku logiky.
            * Překlopí surový vstup do stabilního stavu pro tento krok.
            */
        void update() {
            // 1. To, co bylo v minulém kroku aktuální, je teď předchozí
            m_previous = m_current;

            // 2. Načteme surová data ze schránky do aktuálního stavu
            // Tímto se "zmrazí" vstup pro celou dobu trvání kroku.
            // Klavesa, ktera byla od minuleho update() stisknuta, plati v tomto
            // kroku za drzenou, i kdyz uz je pustena. Zapamatovany stisk se
            // vybira jednou nedelitelnou operaci, takze se zadny neztrati.
            for (size_t i = 0; i < m_current.size(); ++i) {
                const bool down = m_rawInput[i].load(std::memory_order_acquire);
                const bool pressed = m_pressedSinceUpdate[i].exchange(false, std::memory_order_acq_rel);
                m_current[i] = down || pressed;
            }
        }

        /** Je klávesa v tomto kroku držena? */
        bool isDown(unsigned char vkey) const {
            return m_current[vkey];
        }

        /** Byla klávesa stisknuta přesně v tomto logickém kroku? (Debounce) */
        bool wasPressed(unsigned char vkey) const {
            return m_current[vkey] && !m_previous[vkey];
        }

        /** Byla klávesa uvolněna přesně v tomto logickém kroku? */
        bool wasReleased(unsigned char vkey) const {
            return !m_current[vkey] && m_previous[vkey];
        }

        /**
            * Tvrdý reset všech stavů včetně historie (žádné hrany stisku/uvolnění).
            * Přepisuje i to, co patří zapisujícímu vláknu - volat jen tehdy, když
            * okno právě nezapisuje (před startem nebo po konci).
            */
        void reset() {
            releaseAll();
            for (auto& key : m_pressedSinceUpdate) key.store(false, std::memory_order_release);
            m_current.fill(false);
            m_previous.fill(false);
        }

    private:
        // Surová schránka - zapisuje vlákno okna, čte update()
        std::array<std::atomic<bool>, 256> m_rawInput{};

        // Stisky od posledniho update() - zapisuje vlakno okna, vybira update()
        std::array<std::atomic<bool>, 256> m_pressedSinceUpdate{};

        // Stabilní stavy - jen vlákno logiky (synchronně v rámci update)
        std::array<bool, 256> m_current{};
        std::array<bool, 256> m_previous{};
    };



    class Input {
    public:


        // Singleton přístup nebo instance v Enginu
        //Keyboard& getKeyboard() { return m_keyboard; }

        Keyboard keyboard;
    };

};
