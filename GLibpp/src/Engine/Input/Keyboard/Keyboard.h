#pragma once

#include "ButtonStates.h"
#include "Keymap.h"

#include <cstddef>

namespace GLibpp::Input
{

    // Stav klavesnice pro logiku s pevnym krokem. Klavesy jsou hodnoty KeyMap
    // (klavesy enginu, ne kody Windows - ty preklada okno, Platform/Win32/Input/KeymapWin32.h).
    //
    // Okno hlasi stisky a pusteni (setKeyState, releaseAll), logika si jednou
    // na zacatku kazdeho kroku stav zmrazi (update) a pak cte (isDown,
    // wasPressed, wasReleased). Pravidla zmrazeni, zapamatovani kratkeho
    // stisku a dvou vlaken jsou v ButtonStates.h.
    class Keyboard
    {
    public:

        // --- ZAPIS (vlakno okna) ---

        // Okno hlasi stisk (true) nebo pusteni (false) klavesy. Logika ho
        // uvidi az pri pristim update (kratky stisk se neztrati, pravidla v
        // ButtonStates.h). Jediny zapisovatel je vlakno okna, nikdy neceka.
        // key mimo KEY_COUNT se ignoruje (v Debug assert).
        void setKeyState(KeyMap key, bool isDown)
        {
            m_keys.set(static_cast<size_t>(key), isDown);
        }

        // Ztrata fokusu okna: vsechny klavesy se pusti, jejich uvolneni uz
        // okno nedostane a zustaly by navzdy drzene.
        void releaseAll()
        {
            m_keys.releaseAll();
        }

        // --- CTENI (vlakno logiky) ---

        // Zmrazi stav klaves pro tento krok; JEDNOU na zacatku kazdeho kroku.
        void update()
        {
            m_keys.update();
        }

        // Je klavesa v tomto kroku drzena?
        bool isDown(KeyMap key) const
        {
            return m_keys.isDown(static_cast<size_t>(key));
        }

        // Byla klavesa stisknuta presne v tomto kroku?
        bool wasPressed(KeyMap key) const
        {
            return m_keys.wasPressed(static_cast<size_t>(key));
        }

        // Byla klavesa uvolnena presne v tomto kroku?
        bool wasReleased(KeyMap key) const
        {
            return m_keys.wasReleased(static_cast<size_t>(key));
        }

        // Zatajit klavesy hre v tomto kroku (ButtonStates::hide).
        void hide()
        {
            m_keys.hide();
        }

    private:
        ButtonStates<static_cast<size_t>(KEY_COUNT)> m_keys;
    };

}
