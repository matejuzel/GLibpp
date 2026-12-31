#pragma once

#include "Keymap.h"
#include "SpscQueue.h"

#include <array>
#include <cstddef>

namespace GLibpp::Input
{

    // Napsany znak: co uzivatel napsal podle sve klavesnice (diakritika, velka
    // pismena, opakovani drzene klavesy), ne ktera klavesa to byla.
    struct TypedCharacter
    {
        // I ridici: 8 Backspace, 9 Tab, 13 Enter, 27 Esc, 127 Ctrl+Backspace, 3 Ctrl+C.
        // 0 = zadny znak, jen klavesa pro upravu textu v key: sipky, Home, End,
        // Delete, PageUp, PageDown (drzena se opakuje jako znaky).
        char32_t character = 0;
        KeyMap key = KEY_UNKNOWN;        // klavesa, ktera ho dokoncila
        bool control = false;            // s klavesou Ctrl; jen u character 0
    };

    // Psani textu pro logiku s pevnym krokem. Text vlozeny ze schranky (Ctrl+V)
    // prijde jako napsany, konec radku jako Enter. Okno hlasi znaky jen s
    // Host::Settings::textInput nebo se zapnutou konzoli.
    //
    // Vlakna: prave dve. Vlakno okna pise (add), vlakno logiky cte (update a
    // dotazy); mezi nimi je fronta bez zamku. Kdyz logika stoji a fronta se
    // zaplni, dalsi znaky se zahodi.
    class TextInput
    {
    public:

        static constexpr size_t kPerStep = 64;   // zbytek pocka na dalsi krok

        // --- ZAPIS (vlakno okna) ---

        void add(TypedCharacter typed)
        {
            m_queue.tryPush(typed);
        }

        // --- CTENI (vlakno logiky) ---

        // Zmrazi znaky pro tento krok; jednou na zacatku kazdeho kroku.
        void update()
        {
            m_count = 0;
            while (m_count < kPerStep && m_queue.tryPop(m_typed[m_count]))
            {
                ++m_count;
            }
        }

        // Znaky napsane od minuleho kroku, v poradi psani.
        const TypedCharacter* begin() const noexcept
        {
            return m_typed.data();
        }

        const TypedCharacter* end() const noexcept
        {
            return m_typed.data() + m_count;
        }

        // Vynecha z tohoto kroku znaky napsane klavesou key.
        void removeKey(KeyMap key) noexcept
        {
            size_t kept = 0;
            for (size_t i = 0; i < m_count; ++i)
            {
                if (m_typed[i].key != key)
                {
                    m_typed[kept] = m_typed[i];
                    ++kept;
                }
            }
            m_count = kept;
        }

        // Zatajit hre znaky tohoto kroku (pise se do konzole).
        void hide() noexcept
        {
            m_count = 0;
        }

    private:
        Core::SpscQueue<TypedCharacter> m_queue{ 4096 };
        std::array<TypedCharacter, kPerStep> m_typed{};
        size_t m_count = 0;
    };

}
