#pragma once

// DIB sekce (HBITMAP, HDC) - backend DIB je vazany na Windows
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <stdexcept>
#include <string>

namespace GLibpp::Render {

    // Obraz 32 bitu na pixel (0xAARRGGBB, radky shora dolu), do ktereho jde psat
    // primo pres ukazatel a ktery umi GDI prenest do okna (BitBlt z dc()).
    // Vlastni bitmapu i jeji DC a uvolni je v destruktoru.
    //
    // Kdyz Windows neco z toho odmitne, konstruktor po sobe uklidi a vyhodi
    // std::runtime_error se systemovym textem. Rozmery overuje volajici
    // (aspon 1 x 1). Pouziva ji jedno vlakno (render).
    class DibSection
    {
    public:

        DibSection(uint32_t width, uint32_t height)
        {
            BITMAPINFO bmi = {};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = int(width);
            bmi.bmiHeader.biHeight = -int(height);
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;

            HDC screen = GetDC(nullptr);

            hBitmap = CreateDIBSection(
                screen,
                &bmi,
                DIB_RGB_COLORS,
                (void**)&bits,
                nullptr,
                0
            );

            if (!hBitmap || !bits)
            {
                // kod chyby precist HNED - dalsi Win32 volani (ReleaseDC) ho muze prepsat
                const DWORD err = GetLastError();
                ReleaseDC(nullptr, screen);

                // konstruktor hazi, takze destruktor nepobezi - uklidit rucne
                if (hBitmap) { DeleteObject(hBitmap); hBitmap = nullptr; }
                bits = nullptr;

                throw std::runtime_error("Failed to create DIB section. GetLastError Message: " + systemMessage(err));
            }

            ReleaseDC(nullptr, screen);

            memDC = CreateCompatibleDC(nullptr);
            if (!memDC)
            {
                const DWORD err = GetLastError();
                DeleteObject(hBitmap);
                throw std::runtime_error("Failed to create memory DC. GetLastError Message: " + systemMessage(err));
            }
            oldBitmap = SelectObject(memDC, hBitmap);
        }

        ~DibSection()
        {
            // bitmapu nejdriv z DC vyndat - vybranou by DeleteObject neuvolnil
            SelectObject(memDC, oldBitmap);
            DeleteObject(hBitmap);
            DeleteDC(memDC);
        }

        // vlastni GDI handly -> kopie by je uvolnila dvakrat
        DibSection(const DibSection&) = delete;
        DibSection& operator=(const DibSection&) = delete;

        HDC dc() const noexcept { return memDC; }
        uint32_t* pixels() const noexcept { return bits; }

    private:

        static std::string systemMessage(DWORD err)
        {
            // GDI kod chyby nenastavi vzdy; text k nule by hlasil uspech
            if (err == 0) return "Windows neuvedly duvod";

            // buf zustava nullptr, kdyz FormatMessageA selze (drive neinicializovany
            // pointer -> std::string z nahodne adresy primo uvnitr hlaseni chyby)
            LPSTR buf = nullptr;
            const DWORD len = FormatMessageA(
                FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                nullptr, err, 0, (LPSTR)&buf, 0, nullptr
            );
            std::string msg = (len != 0 && buf != nullptr)
                ? std::string(buf, len)
                : "kod " + std::to_string(err);
            if (buf) LocalFree(buf);

            // systemovy text konci na "\r\n" - do zpravy vyjimky nepatri
            while (!msg.empty() && (msg.back() == '\r' || msg.back() == '\n' || msg.back() == ' '))
                msg.pop_back();
            return msg;
        }

        HBITMAP hBitmap = nullptr;
        HDC memDC = nullptr;
        HGDIOBJ oldBitmap = nullptr;
        uint32_t* bits = nullptr;
    };

}
