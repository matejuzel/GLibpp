#pragma once
#include <vector>
#include <array>
#include <algorithm>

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
    // Vlákna: dnes se zapisuje i čte na JEDNOM vlákně (zprávy okna pumpuje
    // vlákno logiky). Pole nejsou atomická - až bude smyčka zpráv na vlastním
    // vlákně (backlog Stabilita-7), musí se předání mezi vlákny předělat.
    class Keyboard {
    public:

        // --- ZÁPIS (zprávy okna) ---

        // Okno hlásí stisk nebo puštění klávesy.
        void setKeyState(unsigned char vkey, bool isDown) {
            m_rawInput[vkey] = isDown;

            // stisk si pamatujeme az do pristiho update(): klavesa stisknuta
            // i pustena mezi dvema kroky logiky by jinak zustala nepovsimnuta
            if (isDown) m_pressedSinceUpdate[vkey] = true;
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
            m_rawInput.fill(false);
        }

        // --- ČTENÍ (krok logiky) ---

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
            // kroku za drzenou, i kdyz uz je pustena.
            for (size_t i = 0; i < m_current.size(); ++i) {
                m_current[i] = m_rawInput[i] || m_pressedSinceUpdate[i];
                m_pressedSinceUpdate[i] = false;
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

        /** Tvrdý reset všech stavů včetně historie (žádné hrany stisku/uvolnění) */
        void reset() {
            releaseAll();
            m_pressedSinceUpdate.fill(false);
            m_current.fill(false);
            m_previous.fill(false);
        }

    private:
        // Surová schránka - sem zapisuje okno
        std::array<bool, 256> m_rawInput{};

        // Stisky od posledniho update() - zapisuje okno, vybira update()
        std::array<bool, 256> m_pressedSinceUpdate{};

        // Stabilní stavy - s těmito pracuje logika (synchronně v rámci update)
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
