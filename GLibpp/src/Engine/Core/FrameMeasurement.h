#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace GLibpp::Core
{

    // Vysledek mereni: vsechny snimky od zacatku do konce useku.
    struct FrameMeasurementResult
    {
        uint32_t id = 0;
        uint32_t frames = 0;
        double seconds = 0.0;
        double fps = 0.0;
        double low1 = 0.0;      // FPS, ktere odpovida 99. percentilu doby snimku (1% Low)
        double low01 = 0.0;     // 99,9. percentil
        double longestMs = 0.0;
    };

    // Zmeri rychlost kresleni za zadany usek (prikaz konzole measure). Na rozdil
    // od FrameRateWindow neztrati pri dlouhem useku zadny snimek: doby
    // snimku scita do sloupcu po kBucketMs, takze percentily maji tuhle presnost.
    // Cas dostava, vlastni hodiny nema. Alokuje jen v konstruktoru. Patri jednomu vlaknu.
    class FrameMeasurement
    {
    public:
        static constexpr double kBucketMs = 0.01;
        static constexpr size_t kBuckets = 10000;   // do 100 ms; delsi snimek se bere jako nejdelsi

        FrameMeasurement()
            : buckets(kBuckets + 1)
        {
        }

        // Zacne znovu; rozpracovane mereni zahodi. now = cas snimku v sekundach.
        void start(uint32_t id, double seconds, double now) noexcept
        {
            std::fill(buckets.begin(), buckets.end(), 0u);
            measured = { .id = id };
            wantedSeconds = seconds;
            begin = now;
            previous = now;
            active = true;
        }

        bool isRunning() const noexcept
        {
            return active;
        }

        // Dalsi snimek, casy nesmi klesat. true = usek skoncil a result() plati.
        bool add(double now) noexcept
        {
            const double ms = (now - previous) * 1000.0;
            previous = now;
            const double bucket = (std::min)(ms / kBucketMs, double(kBuckets));
            ++buckets[size_t(bucket)];
            ++measured.frames;
            measured.longestMs = (std::max)(measured.longestMs, ms);
            measured.seconds = now - begin;
            if (measured.seconds < wantedSeconds || measured.seconds <= 0.0)
            {
                return false;
            }
            measured.fps = measured.frames / measured.seconds;
            measured.low1 = percentileFps(0.99);
            measured.low01 = percentileFps(0.999);
            active = false;
            return true;
        }

        const FrameMeasurementResult& result() const noexcept
        {
            return measured;
        }

    private:

        double percentileFps(double part) const noexcept
        {
            const uint64_t wanted = uint64_t(part * double(measured.frames - 1));
            uint64_t passed = 0;
            for (size_t i = 0; i < kBuckets; ++i)
            {
                passed += buckets[i];
                if (passed > wanted)
                {
                    return 1000.0 / ((double(i) + 0.5) * kBucketMs);
                }
            }
            return 1000.0 / measured.longestMs;
        }

        std::vector<uint32_t> buckets;
        FrameMeasurementResult measured;
        double wantedSeconds = 0.0;
        double begin = 0.0;
        double previous = 0.0;
        bool active = false;
    };

}
