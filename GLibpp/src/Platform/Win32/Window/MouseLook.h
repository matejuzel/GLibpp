#pragma once

namespace GLibpp::Platform
{

    // Rozhodovani rozhlizeni mysi (backlog Funkce-14, Test-14): kdy se kurzor
    // zamkne, kdy se pusti a kdy hra nedostane ESC. Bez okna a bez Windows -
    // skutecny kurzor podle nej ovlada WindowWin32, ktere sem posila udalosti
    // a udela, co mu metoda vrati. Pravidla pro hru: WindowWin32::enableMouseLook.
    //
    // Jen vlakno okna. Nealokuje a nevyhazuje.
    class MouseLook
    {
    public:

        // Co ma okno udelat s klavesou ESC.
        struct Escape
        {
            bool unlock = false;    // pustit kurzor
            bool swallow = false;   // hre klavesu nepredat
        };

        // Do zapnuti se kurzor nikdy nezamkne a ESC vzdy dostane hra.
        void enable() noexcept
        {
            m_enabled = true;
        }

        bool isLocked() const noexcept
        {
            return m_locked;
        }

        // Stisk leveho tlacitka v okne. true = kurzor se prave zamkl: okno ho
        // sevre a skryje a hre stisk neohlasi.
        bool pressLeft() noexcept
        {
            if (!m_enabled || m_locked)
            {
                return false;
            }
            m_locked = true;
            return true;
        }

        // Stisk, opakovani drzeneho (down = true) nebo pusteni ESC. Stisk,
        // ktery kurzor pustil, hra nedostane cely - ani opakovani a pusteni.
        Escape escape(bool down) noexcept
        {
            if (down && m_locked)
            {
                m_locked = false;
                m_swallowing = true;
                return { true, true };
            }
            const bool swallow = m_swallowing;
            if (!down)
            {
                m_swallowing = false;
            }
            return { false, swallow };
        }

        // Okno ztratilo fokus. true = kurzor byl zamceny a ma se pustit.
        // Pusteni drzeneho ESC uz okno nedostane, takze dalsi ESC patri hre.
        bool loseFocus() noexcept
        {
            m_swallowing = false;
            return release();
        }

        // Pustit kurzor bez ESC (minimalizace, zanik okna). true = byl zamceny.
        bool release() noexcept
        {
            const bool wasLocked = m_locked;
            m_locked = false;
            return wasLocked;
        }

    private:
        bool m_enabled = false;
        bool m_locked = false;
        bool m_swallowing = false;   // drzi se ESC, ktery kurzor pustil
    };

}
