#pragma once

#include "DeviceTargetDIB.h"
#include "WindowWin32.h"

namespace GLibpp::Render {

    // Prenese hotovy obraz do okna pres GDI (BitBlt). Jedina cast backendu DIB,
    // ktera okno potrebuje. Okno drzi jen odkazem a musi ho prezit; nemusi byt
    // postavene - present pak nema kam kreslit a nic neudela. Vola ho
    // jen render vlakno.
    class PresenterGDI
    {
    public:

        explicit PresenterGDI(Platform::WindowWin32& window) noexcept : window(window) {}

        // Target bez DIB sekce (hloubka, textura) se preskoci.
        void present(const DeviceTargetDIB& target) const noexcept
        {
            const HDC source = target.getDC();
            if (!source) return;
            BitBlt(window.getHDC(), 0, 0,
                   static_cast<int>(target.descriptor.width), static_cast<int>(target.descriptor.height),
                   source, 0, 0, SRCCOPY);
        }

    private:

        Platform::WindowWin32& window;
    };

}
