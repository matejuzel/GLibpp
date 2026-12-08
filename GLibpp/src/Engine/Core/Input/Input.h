#pragma once
#include <vector>
#include <array>
#include <algorithm>

namespace GLibpp::Core {


    class Keyboard {
    public:
        Keyboard() {
            m_rawInput.fill(false);
            m_current.fill(false);
            m_previous.fill(false);
        }

        // --- VLÁKNO OKNA (WndProc / pollEvents) ---

        /**
            * Voláno skrze Windows message loop.
            * Zapisuje do "surové" schránky, která je oddělená od logiky.
            */
        void setKeyState(unsigned char vkey, bool isDown) {
            // Na x86 je zápis do bool (1 byte) atomický, 
            // nepotřebujeme mutex pro toto jednoduché nastavení.
            m_rawInput[vkey] = isDown;
        }


        // --- LOGICKÉ VLÁKNO (timer.tickAndDispatchAction) ---

        /**
            * Synchronizuje stavy. Volá se JEDNOU na začátku každého updateLogic kroku.
            * Překlopí surový vstup do stabilního stavu pro aktuální frame.
            */
        void update() {
            // 1. To, co bylo v minulém kroku aktuální, je teď předchozí
            m_previous = m_current;

            // 2. Načteme surová data ze schránky do aktuálního stavu
            // Tímto se "zmrazí" vstup pro celou dobu trvání updateLogic()
            m_current = m_rawInput;
        }

        /** Je klávesa aktuálně držena? */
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
            * Ztráta focusu okna: "pustí" všechny klávesy v surové schránce.
            * Stabilní stavy nechává být, takže příští update() klávesy korektně
            * vyhodnotí jako uvolněné (wasReleased) - na rozdíl od reset(), po
            * kterém by hrana uvolnění zmizela.
            */
        void releaseAll() {
            m_rawInput.fill(false);
        }

        /** Tvrdý reset všech stavů včetně historie (žádné hrany stisku/uvolnění) */
        void reset() {
            m_rawInput.fill(false);
            m_current.fill(false);
            m_previous.fill(false);
        }

    private:
        // Surová schránka - sem sype data vlákno okna (asynchronně)
        std::array<bool, 256> m_rawInput;

        // Stabilní stavy - s těmito pracuje logika (synchronně v rámci update)
        std::array<bool, 256> m_current;
        std::array<bool, 256> m_previous;
    };



    class Input {
    public:


        // Singleton přístup nebo instance v Enginu
        //Keyboard& getKeyboard() { return m_keyboard; }

        Keyboard keyboard;
    };

};

