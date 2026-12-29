#pragma once

#include "Log.h"
#include "Presenter.h"
#include "WindowWin32.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")

#include <cstdint>

namespace GLibpp::Platform {

    // Ukazuje obrazy v okne pres GDI (Render::FramePresenter), stejne pro vsechny
    // backendy. Takt bere z kompozitoru Windows (DWM), ktery obraz okna sklada
    // na obrazovku. Okno jen pouziva - musi prezit prezenter. Okno, ktere jeste
    // neni postavene, nema kam kreslit a nic se nestane.
    class PresenterGDI
    {
    public:

        explicit PresenterGDI(const WindowWin32& window) noexcept : window(&window) {}
        explicit PresenterGDI(const WindowWin32&&) = delete;   // okno musi prezit prezenter

        // Kdyz GDI obraz odmitne, na obrazovce zustane predchozi a pristi snimek
        // to zkusi znovu; hlasi se jen prvni neuspech rady.
        void show(const Render::PresentImage& image) noexcept
        {
            const HDC dc = window->getHDC();
            if (!dc || image.empty()) return;

            const bool ok = draw(dc, image);
            if (!ok && !failing)
                Core::Log::warning("okno: obraz %u x %u se nepodarilo nakreslit (dalsi selhani se nehlasi, dokud se to nepovede)",
                                   static_cast<unsigned>(image.width), static_cast<unsigned>(image.height));
            failing = !ok;
        }

        double refreshHz() const noexcept
        {
            DWM_TIMING_INFO info{};
            info.cbSize = sizeof(info);
            if (FAILED(DwmGetCompositionTimingInfo(nullptr, &info)) || info.rateRefresh.uiDenominator == 0) return 0.0;
            return static_cast<double>(info.rateRefresh.uiNumerator) / info.rateRefresh.uiDenominator;
        }

        // DwmFlush blokuje do dalsi kompozice (vblank).
        bool waitForDisplay(uint32_t count) const noexcept
        {
            for (uint32_t i = 0; i < count; ++i)
                if (FAILED(DwmFlush())) return false;
            return true;
        }

        // Nakresli neprazdny obraz do dc od leveho horniho rohu, 1 : 1;
        // false = GDI ho odmitlo.
        static bool draw(HDC dc, const Render::PresentImage& image) noexcept
        {
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = static_cast<LONG>(image.width);
            info.bmiHeader.biHeight = -static_cast<LONG>(image.height);   // zaporna = radky shora dolu
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;

            return SetDIBitsToDevice(dc, 0, 0, image.width, image.height, 0, 0, 0, image.height,
                                     image.pixels, &info, DIB_RGB_COLORS) != 0;
        }

    private:

        const WindowWin32* window;
        bool failing = false;   // probiha rada neuspechu
    };

    static_assert(Render::FramePresenter<PresenterGDI>);

}
