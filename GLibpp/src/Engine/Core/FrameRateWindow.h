#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

namespace GLibpp::Core
{

// Casy snimku za posledni usek (okno) a statistika z nich pro titulek: FPS,
// nejkratsi a nejdelsi snimek, percentily. Vlastni hodiny nema - casy dostava,
// takze jde zkouset s vymyslenymi.
//
// Alokuje jen v konstruktoru. push i vsechny dotazy se volaji ve vykreslovaci
// smycce a haldy se nedotknou: v Debugu by tam cekaly na jeji zamek, kdyz jine
// vlakno prave alokuje velky blok (Chyba-22, Chyba-27).
//
// Pamatuje si nejvys capacity casu. Kdyz jich do okna spadne vic (snimky
// kratsi nez okno / capacity), nejstarsi vypadnou a statistika plati pro
// kratsi usek; FPS zustane spravne.
//
// Patri jednomu vlaknu.
class FrameRateWindow
{
public:

    // 1 s pri 4096 FPS; pole ma 32 kB
    static constexpr size_t kDefaultCapacity = 4096;

    // capacity aspon 2 (mensi se zvedne)
    explicit FrameRateWindow(double windowSeconds, size_t capacity = kDefaultCapacity)
        : window(windowSeconds)
        , times((std::max)(capacity, size_t(2)))
        , sorted(times.size())
    {
    }

    // Zapise cas snimku v sekundach (nesmi klesat) a zapomene casy starsi nez okno.
    void push(double time) noexcept
    {
        while (count > 0 && at(0) < time - window)
        {
            dropOldest();
            overflowed = false;
        }
        if (count == times.size())
        {
            dropOldest();
            overflowed = true;
        }
        times[(first + count) % times.size()] = time;
        ++count;
    }

    void clear() noexcept
    {
        first = 0;
        count = 0;
        overflowed = false;
    }

    size_t size() const noexcept
    {
        return count;
    }

    // Snimku za sekundu; mene nez dva casy = 0.
    double fps() const noexcept
    {
        if (count < 2)
        {
            return 0.0;
        }
        if (overflowed)
        {
            const double span = at(count - 1) - at(0);
            return span > 0.0 ? static_cast<double>(count - 1) / span : 0.0;
        }
        return static_cast<double>(count) / window;
    }

    // Nejkratsi a nejdelsi snimek v sekundach; mene nez dva casy = 0.
    double minFrameTime() const noexcept
    {
        if (count < 2)
        {
            return 0.0;
        }
        double best = at(1) - at(0);
        for (size_t i = 2; i < count; ++i)
        {
            best = (std::min)(best, at(i) - at(i - 1));
        }
        return best;
    }

    double maxFrameTime() const noexcept
    {
        double worst = 0.0;
        for (size_t i = 1; i < count; ++i)
        {
            worst = (std::max)(worst, at(i) - at(i - 1));
        }
        return worst;
    }

    // FPS, ktere odpovida p-temu percentilu doby snimku (0.99 = 1% Low);
    // mene nez tri casy = 0.
    double lowPercentileFps(double p) noexcept
    {
        if (count < 3)
        {
            return 0.0;
        }
        const size_t frames = count - 1;
        for (size_t i = 0; i < frames; ++i)
        {
            sorted[i] = at(i + 1) - at(i);
        }
        std::sort(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(frames));
        const double frameTime = sorted[static_cast<size_t>(p * static_cast<double>(frames - 1))];
        return frameTime > 0.0 ? 1.0 / frameTime : 0.0;
    }

private:

    double at(size_t i) const noexcept
    {
        return times[(first + i) % times.size()];
    }

    void dropOldest() noexcept
    {
        first = (first + 1) % times.size();
        --count;
    }

    double window;
    std::vector<double> times;    // kruh: count casu od indexu first
    std::vector<double> sorted;   // pracovni pole percentilu
    size_t first = 0;
    size_t count = 0;
    bool overflowed = false;      // v okne je vic snimku, nez se vejde
};

}
