#pragma once

#include <atomic>
#include <cstdint>

namespace GLibpp::Input
{

    // Rozmer okna pro logiku hry (Engine-37), v tychz pixelech jako poloha mysi.
    // Zapisuje vlakno okna (set), cte vlakno logiky; v kroku se nemeni.
    // Obraz muze byt o snimek pozadu a s rozdelenym pohledem uzsi: ke kresleni
    // patri FrameInfo::viewport.
    class WindowSize
    {
    public:

        // Vlakno okna. Zmensene okno (0 x 0) necha posledni rozmer.
        void set(uint32_t newWidth, uint32_t newHeight) noexcept
        {
            if (newWidth == 0 || newHeight == 0)
            {
                return;
            }
            // v jednom cisle, aby logika nevidela sirku a vysku ze dvou zmen
            latest.store((uint64_t(newWidth) << 32) | newHeight, std::memory_order_relaxed);
        }

        // Vlakno logiky, zacatek kroku (LogicPipeline).
        void update() noexcept
        {
            const uint64_t size = latest.load(std::memory_order_relaxed);
            currentWidth = uint32_t(size >> 32);
            currentHeight = uint32_t(size);
        }

        // 0, dokud okno zadny rozmer nehlasilo (okno, ktere vzniklo zmensene).
        uint32_t width() const noexcept
        {
            return currentWidth;
        }

        uint32_t height() const noexcept
        {
            return currentHeight;
        }

        // sirka / vyska; 1, dokud rozmer neni znamy
        float aspectRatio() const noexcept
        {
            return currentHeight > 0 ? float(currentWidth) / float(currentHeight) : 1.0f;
        }

    private:

        std::atomic<uint64_t> latest{ 0 };   // sirka v hornich 32 bitech
        uint32_t currentWidth = 0;
        uint32_t currentHeight = 0;
    };

}
