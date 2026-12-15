#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <ostream>
#include <vector>

namespace GLibpp::Core {

    // Usek snimku render smycky, ktery telemetrie meri (poradi = poradi v
    // iteraci smycky, Renderer::runLoop).
    enum class FramePhase : uint8_t {
        Streaming,   // zapojeni streamovanych textur (TextureStreamer::applyResults)
        Resize,      // prevzeti zmeny velikosti okna
        Step,        // hodiny a krok snimku (stavba a prehrani draw listu)
        Present,     // device.present (u CUDA cekani na predchozi snimek + GDI) a statistika
        Title,       // 1x za sekundu titulek okna
        Pacing,      // takt: DwmFlush / strop fpsLimit
        Count
    };

    constexpr size_t kFramePhaseCount = static_cast<size_t>(FramePhase::Count);

    inline const char* framePhaseName(FramePhase p) noexcept
    {
        static constexpr const char* kNames[kFramePhaseCount] = {
            "streaming", "zmena velikosti", "krok", "present", "titulek", "takt" };
        const size_t i = static_cast<size_t>(p);
        return i < kFramePhaseCount ? kNames[i] : "?";
    }

    // Jeden snimek: celkova doba iterace smycky a doba kazdeho useku (ms).
    // "Jinde" = cas iterace mimo merene useky.
    struct FrameRecord {
        uint32_t frame = 0;
        float totalMs = 0.0f;
        std::array<float, kFramePhaseCount> phaseMs{};

        float otherMs() const noexcept
        {
            float sum = 0.0f;
            for (float v : phaseMs) sum += v;
            const float rest = totalMs - sum;
            return rest > 0.0f ? rest : 0.0f;
        }
    };

    // Souhrn jednoho okna (vychozi 1 s): pocet snimku, prumer a maximum
    // celku i kazdeho useku, pocet zaseku (snimku nad prahem) a kolik z nich
    // se kvuli strope nenahlasilo jednotlive.
    struct FrameSummary {
        uint32_t frames = 0;
        float avgTotalMs = 0.0f, maxTotalMs = 0.0f;
        std::array<float, kFramePhaseCount> avgPhaseMs{}, maxPhaseMs{};
        float avgOtherMs = 0.0f, maxOtherMs = 0.0f;   // cas mimo merene useky
        uint32_t spikes = 0;
        uint32_t spikesNotReported = 0;
    };

    // Telemetrie snimku render smycky (backlog Telemetrie-1). Hodiny NEMA:
    // casy (sekundy) dostava od volajiciho, takze se testuje s vymyslenymi
    // casy (test_telemetry.cpp). Vola ji jedine vlakno - render vlakno.
    // Nealokuje za behu: historie pro CSV se alokuje jednou v konstruktoru a
    // kdyz se zaplni, dalsi snimky se do ni jen nezapisuji (pocita droppedHistory).
    //
    // Pouziti v jedne iteraci smycky:
    //   beginFrame(t0); ... endPhase(Streaming, t1); ... endPhase(Step, t2); ...
    //   endFrame(tN, frameIndex);
    // Usek trva od predchoziho mezniku (beginFrame nebo endPhase) do sveho
    // endPhase; usek, ktery se v iteraci neukoncil, ma 0, a usek ukonceny
    // dvakrat se secte. endPhase a endFrame mimo snimek (bez beginFrame) se
    // ignoruji; casy maji jit dopredu (cas pred predchozim meznikem da
    // zapornou dobu useku). Po endFrame:
    //   - takeSpike: snimek nad prahem spikeMs - nejvys min(maxSpikesPerWindow,
    //     16) za okno, dalsi se jen spocitaji v souhrnu (spikesNotReported),
    //   - takeSummary: souhrn okna, kdyz od zacatku okna ubehlo windowSeconds.
    // Poradi: nejdriv vyzvednout zaseky (takeSpike az do false), pak souhrn -
    // takeSummary uvolni frontu zaseku pro dalsi okno a nevyzvednute zahodi.
    class FrameTelemetry {
    public:
        struct Config {
            double spikeMs = 25.0;            // snimek delsi = zasek
            uint32_t maxSpikesPerWindow = 5;  // jednotlivych hlaseni zaseku za okno (nejvys 16)
            double windowSeconds = 1.0;       // delka okna souhrnu
            size_t historyFrames = 0;         // kapacita historie pro CSV; 0 = bez historie
        };

        explicit FrameTelemetry(const Config& config)
            : config(config)
        {
            history.reserve(config.historyFrames);
        }

        void beginFrame(double t) noexcept
        {
            frameStart = t;
            lastMark = t;
            current = FrameRecord{};
            inFrame = true;
            if (!windowStarted) { windowStart = t; windowStarted = true; }
        }

        void endPhase(FramePhase p, double t) noexcept
        {
            if (!inFrame || p >= FramePhase::Count) return;
            current.phaseMs[static_cast<size_t>(p)] += float((t - lastMark) * 1000.0);
            lastMark = t;
        }

        void endFrame(double t, uint32_t frameIndex) noexcept
        {
            if (!inFrame) return;
            inFrame = false;
            current.frame = frameIndex;
            current.totalMs = float((t - frameStart) * 1000.0);

            window.frames += 1;
            sumTotal += current.totalMs;
            if (current.totalMs > window.maxTotalMs) window.maxTotalMs = current.totalMs;
            for (size_t i = 0; i < kFramePhaseCount; ++i) {
                sumPhase[i] += current.phaseMs[i];
                if (current.phaseMs[i] > window.maxPhaseMs[i]) window.maxPhaseMs[i] = current.phaseMs[i];
            }
            const float other = current.otherMs();
            sumOther += other;
            if (other > window.maxOtherMs) window.maxOtherMs = other;

            if (current.totalMs > config.spikeMs) {
                window.spikes += 1;
                if (spikeCount < config.maxSpikesPerWindow && spikeCount < spikeQueue.size())
                    spikeQueue[spikeCount++] = current;
                else
                    window.spikesNotReported += 1;
            }

            if (history.size() < config.historyFrames) history.push_back(current);
            else if (config.historyFrames > 0) droppedHistory += 1;

            if (t - windowStart >= config.windowSeconds) {
                FrameSummary s = window;
                if (s.frames > 0) {
                    s.avgTotalMs = float(sumTotal / s.frames);
                    for (size_t i = 0; i < kFramePhaseCount; ++i) s.avgPhaseMs[i] = float(sumPhase[i] / s.frames);
                    s.avgOtherMs = float(sumOther / s.frames);
                }
                readySummary = s;
                summaryReady = true;
                window = FrameSummary{};
                sumTotal = 0.0;
                sumPhase.fill(0.0);
                sumOther = 0.0;
                windowStart = t;
            }
        }

        // nejstarsi dosud nevyzvednuty zasek; false = zadny
        bool takeSpike(FrameRecord& out) noexcept
        {
            if (spikeTaken >= spikeCount) return false;
            out = spikeQueue[spikeTaken++];
            return true;
        }

        // souhrn uzavreneho okna; false = okno jeste bezi. Vyzvednutim souhrnu
        // se uvolni i misto pro zaseky dalsiho okna.
        bool takeSummary(FrameSummary& out) noexcept
        {
            if (!summaryReady) return false;
            out = readySummary;
            summaryReady = false;
            spikeCount = 0;
            spikeTaken = 0;
            return true;
        }

        const std::vector<FrameRecord>& historyFramesRecorded() const noexcept { return history; }
        size_t droppedHistoryFrames() const noexcept { return droppedHistory; }

        // CSV historie (oddelovac ';', desetinna tecka): hlavicka a radek na snimek
        static void writeCsv(std::ostream& out, const std::vector<FrameRecord>& records)
        {
            out << "snimek;celkem_ms";
            for (size_t i = 0; i < kFramePhaseCount; ++i) out << ';' << csvName(static_cast<FramePhase>(i)) << "_ms";
            out << ";jinde_ms\n";
            char buf[32];
            for (const FrameRecord& r : records) {
                out << r.frame;
                std::snprintf(buf, sizeof(buf), ";%.3f", r.totalMs); out << buf;
                for (float v : r.phaseMs) { std::snprintf(buf, sizeof(buf), ";%.3f", v); out << buf; }
                std::snprintf(buf, sizeof(buf), ";%.3f", r.otherMs()); out << buf;
                out << '\n';
            }
        }

    private:
        static const char* csvName(FramePhase p) noexcept
        {
            static constexpr const char* kNames[kFramePhaseCount] = {
                "streaming", "zmena_velikosti", "krok", "present", "titulek", "takt" };
            return kNames[static_cast<size_t>(p)];
        }

        Config config;

        bool inFrame = false;
        double frameStart = 0.0, lastMark = 0.0;
        FrameRecord current;

        bool windowStarted = false;
        double windowStart = 0.0;
        FrameSummary window;
        double sumTotal = 0.0;
        std::array<double, kFramePhaseCount> sumPhase{};
        double sumOther = 0.0;
        FrameSummary readySummary;
        bool summaryReady = false;

        static constexpr size_t kMaxSpikeQueue = 16;
        std::array<FrameRecord, kMaxSpikeQueue> spikeQueue{};
        uint32_t spikeCount = 0, spikeTaken = 0;

        std::vector<FrameRecord> history;
        size_t droppedHistory = 0;
    };

}
