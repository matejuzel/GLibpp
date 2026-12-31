#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <exception>
#include <filesystem>
#include <fstream>
#include <ostream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "Log.h"
#include "Utf8Path.h"

namespace GLibpp::Core
{

    // ---- useky, ktere telemetrie meri ----
    // Kazda sada je vycet zakonceny Count a ma dve funkce nalezene pres ADL:
    // telemetryPhaseName (do hlaseni) a telemetryPhaseCsvName (hlavicka CSV).

    // Usek snimku render smycky (poradi = poradi v iteraci, Renderer::runLoop;
    // Telemetrie-1).
    enum class FramePhase : uint8_t
    {
        Streaming,   // zapojeni streamovanych textur (TextureStreamer::applyResults)
        Resize,      // prevzeti zmeny velikosti okna
        Step,        // hodiny a krok snimku (stavba a prehrani draw listu)
        Present,     // finishFrame backendu a prezenter (u CUDA cekani na predchozi snimek + GDI) a statistika
        Title,       // 1x za sekundu titulek okna
        Pacing,      // takt: cekani na obrazovku / strop fpsLimit
        Count
    };

    inline const char* telemetryPhaseName(FramePhase phase) noexcept
    {
        static constexpr const char* kNames[] = { "streaming", "velikost", "krok", "present", "titulek", "takt" };
        const size_t i = static_cast<size_t>(phase);
        return i < static_cast<size_t>(FramePhase::Count) ? kNames[i] : "?";
    }

    inline const char* telemetryPhaseCsvName(FramePhase phase) noexcept
    {
        static constexpr const char* kNames[] = {
            "streaming", "zmena_velikosti", "krok", "present", "titulek", "takt",
        };
        const size_t i = static_cast<size_t>(phase);
        return i < static_cast<size_t>(FramePhase::Count) ? kNames[i] : "?";
    }

    // Usek jednoho kroku logiky (poradi = poradi v Host::LogicPipeline::step;
    // Telemetrie-2).
    enum class LogicPhase : uint8_t
    {
        Input,       // zmrazeni klavesnice, mysi a volantu pro krok
        Streaming,   // vysledky streamovani od render vlakna (TextureStreaming::beginStep)
        Update,      // krok hry (Game::update)
        Publish,     // zverejneni stavu render vlaknu (trojita vyrovnavaci pamet)
        Count
    };

    inline const char* telemetryPhaseName(LogicPhase phase) noexcept
    {
        static constexpr const char* kNames[] = { "vstup", "streaming", "update", "publikace" };
        const size_t i = static_cast<size_t>(phase);
        return i < static_cast<size_t>(LogicPhase::Count) ? kNames[i] : "?";
    }

    inline const char* telemetryPhaseCsvName(LogicPhase phase) noexcept
    {
        static constexpr const char* kNames[] = { "vstup", "streaming", "update", "publikace" };
        const size_t i = static_cast<size_t>(phase);
        return i < static_cast<size_t>(LogicPhase::Count) ? kNames[i] : "?";
    }

    template <typename Phase>
    inline constexpr size_t kTelemetryPhaseCount = static_cast<size_t>(Phase::Count);

    // Zpozdeni jednotky v ms: o kolik pozdeji zacala (startedAt), nez mela
    // (scheduledAt), oboji v sekundach od tehoz pocatku; drive = 0.
    // Krok logiky: skutecny cas zacatku minus jeho logicky cas.
    inline float telemetryLateMs(double startedAt, double scheduledAt) noexcept
    {
        const double late = (startedAt - scheduledAt) * 1000.0;
        return late > 0.0 ? float(late) : 0.0f;
    }

    // Jedna merena jednotka (snimek render smycky, krok logiky): celkova doba,
    // doba kazdeho useku (ms) a zpozdeni - o kolik pozdeji jednotka zacala,
    // nez mela (krok logiky: skutecny cas minus jeho logicky cas; snimek 0).
    // "Jinde" = cas jednotky mimo merene useky.
    template <typename Phase>
    struct TelemetryRecord
    {
        uint32_t frame = 0;   // poradove cislo jednotky (snimek / krok)
        float totalMs = 0.0f;
        float lateMs = 0.0f;
        std::array<float, kTelemetryPhaseCount<Phase>> phaseMs{};

        float otherMs() const noexcept
        {
            float sum = 0.0f;
            for (const float milliseconds : phaseMs)
            {
                sum += milliseconds;
            }
            const float rest = totalMs - sum;
            return rest > 0.0f ? rest : 0.0f;
        }
    };

    // Souhrn jednoho okna (vychozi 1 s): pocet jednotek, prumer a maximum
    // celku, kazdeho useku a zpozdeni, pocet zaseku (nad prahem) a kolik z nich
    // se kvuli stropu nenahlasilo jednotlive.
    template <typename Phase>
    struct TelemetrySummary
    {
        uint32_t frames = 0;
        float avgTotalMs = 0.0f;
        float maxTotalMs = 0.0f;
        std::array<float, kTelemetryPhaseCount<Phase>> avgPhaseMs{};
        std::array<float, kTelemetryPhaseCount<Phase>> maxPhaseMs{};
        // cas mimo merene useky
        float avgOtherMs = 0.0f;
        float maxOtherMs = 0.0f;
        float avgLateMs = 0.0f;
        float maxLateMs = 0.0f;
        uint32_t spikes = 0;
        uint32_t spikesNotReported = 0;
    };

    // Telemetrie opakovane prace po usecich (backlog Telemetrie-1: snimky
    // render smycky, Telemetrie-2: kroky logiky). Hodiny NEMA: casy (sekundy)
    // dostava od volajiciho, takze se testuje s vymyslenymi casy
    // (test_telemetry.cpp). Vola ji jedine vlakno (to, jehoz praci meri).
    // Nealokuje za behu: historie pro CSV se alokuje jednou v konstruktoru a
    // kdyz se zaplni, nova jednotka prepise nejstarsi - historie tak drzi
    // POSLEDNICH historyFrames jednotek (droppedHistoryFrames = kolik jich
    // vypadlo). Zasek po delsi dobe behu tak v CSV nechybi.
    //
    // Pouziti pro jednu jednotku:
    //   beginFrame(t0[, zpozdeniMs]); ... endPhase(A, t1); ... endPhase(B, t2); ...
    //   endFrame(tN, poradoveCislo);
    // Usek trva od predchoziho mezniku (beginFrame nebo endPhase) do sveho
    // endPhase; usek, ktery se neukoncil, ma 0, a usek ukonceny dvakrat se
    // secte. endPhase a endFrame mimo jednotku (bez beginFrame) se ignoruji;
    // casy maji jit dopredu (cas pred predchozim meznikem da zapornou dobu
    // useku). Zasek = jednotka delsi nez spikeMs, nebo (lateSpikeMs > 0)
    // zpozdena vic nez lateSpikeMs. Po endFrame:
    //   - takeSpike: zasek - nejvys min(maxSpikesPerWindow, 16) za okno, dalsi
    //     se jen spocitaji v souhrnu (spikesNotReported),
    //   - takeSummary: souhrn okna, kdyz od zacatku okna ubehlo windowSeconds.
    // Poradi: nejdriv vyzvednout zaseky (takeSpike az do false), pak souhrn -
    // takeSummary uvolni frontu zaseku pro dalsi okno a nevyzvednute zahodi.
    template <typename Phase>
    class Telemetry
    {
    public:
        using Record = TelemetryRecord<Phase>;
        using Summary = TelemetrySummary<Phase>;
        static constexpr size_t kPhaseCount = kTelemetryPhaseCount<Phase>;

        struct Config
        {
            double spikeMs = 25.0;            // jednotka delsi = zasek
            double lateSpikeMs = 0.0;         // zpozdeni vetsi = zasek; 0 = zpozdeni se nesoudi
            uint32_t maxSpikesPerWindow = 5;  // jednotlivych hlaseni zaseku za okno (nejvys 16)
            double windowSeconds = 1.0;       // delka okna souhrnu
            size_t historyFrames = 0;         // kapacita historie pro CSV; 0 = bez historie
        };

        explicit Telemetry(const Config& config)
            : config(config)
        {
            history.reserve(config.historyFrames);
        }

        void beginFrame(double t, float lateMs = 0.0f) noexcept
        {
            frameStart = t;
            lastMark = t;
            current = Record{};
            current.lateMs = lateMs;
            inFrame = true;
            if (!windowStarted)
            {
                windowStart = t;
                windowStarted = true;
            }
        }

        void endPhase(Phase p, double t) noexcept
        {
            if (!inFrame || p >= Phase::Count)
            {
                return;
            }
            current.phaseMs[static_cast<size_t>(p)] += float((t - lastMark) * 1000.0);
            lastMark = t;
        }

        void endFrame(double t, uint32_t frameIndex) noexcept
        {
            if (!inFrame)
            {
                return;
            }
            inFrame = false;
            current.frame = frameIndex;
            current.totalMs = float((t - frameStart) * 1000.0);

            window.frames += 1;
            sumTotal += current.totalMs;
            if (current.totalMs > window.maxTotalMs)
            {
                window.maxTotalMs = current.totalMs;
            }
            for (size_t i = 0; i < kPhaseCount; ++i)
            {
                sumPhase[i] += current.phaseMs[i];
                if (current.phaseMs[i] > window.maxPhaseMs[i])
                {
                    window.maxPhaseMs[i] = current.phaseMs[i];
                }
            }
            const float other = current.otherMs();
            sumOther += other;
            if (other > window.maxOtherMs)
            {
                window.maxOtherMs = other;
            }
            sumLate += current.lateMs;
            if (current.lateMs > window.maxLateMs)
            {
                window.maxLateMs = current.lateMs;
            }

            const bool late = config.lateSpikeMs > 0.0 && current.lateMs > config.lateSpikeMs;
            if (current.totalMs > config.spikeMs || late)
            {
                window.spikes += 1;
                if (spikeCount < config.maxSpikesPerWindow && spikeCount < spikeQueue.size())
                {
                    spikeQueue[spikeCount] = current;
                    ++spikeCount;
                }
                else
                {
                    window.spikesNotReported += 1;
                }
            }

            if (history.size() < config.historyFrames)
            {
                history.push_back(current);
            }
            else if (config.historyFrames > 0)
            {
                history[historyOldest] = current;
                historyOldest = (historyOldest + 1 == history.size()) ? 0 : historyOldest + 1;
                droppedHistory += 1;
            }

            if (t - windowStart >= config.windowSeconds)
            {
                readySummary = window;
                if (window.frames > 0)
                {
                    readySummary.avgTotalMs = float(sumTotal / window.frames);
                    for (size_t i = 0; i < kPhaseCount; ++i)
                    {
                        readySummary.avgPhaseMs[i] = float(sumPhase[i] / window.frames);
                    }
                    readySummary.avgOtherMs = float(sumOther / window.frames);
                    readySummary.avgLateMs = float(sumLate / window.frames);
                }
                summaryReady = true;
                window = Summary{};
                sumTotal = 0.0;
                sumPhase.fill(0.0);
                sumOther = 0.0;
                sumLate = 0.0;
                windowStart = t;
            }
        }

        // nejstarsi dosud nevyzvednuty zasek; false = zadny
        bool takeSpike(Record& out) noexcept
        {
            if (spikeTaken >= spikeCount)
            {
                return false;
            }
            out = spikeQueue[spikeTaken];
            ++spikeTaken;
            return true;
        }

        // souhrn uzavreneho okna; false = okno jeste bezi. Vyzvednutim souhrnu
        // se uvolni i misto pro zaseky dalsiho okna.
        bool takeSummary(Summary& out) noexcept
        {
            if (!summaryReady)
            {
                return false;
            }
            out = readySummary;
            summaryReady = false;
            spikeCount = 0;
            spikeTaken = 0;
            return true;
        }

        // kopie historie od nejstarsi jednotky (alokuje - az po mereni)
        std::vector<Record> historyFramesRecorded() const
        {
            std::vector<Record> ordered(history.size());
            std::rotate_copy(history.begin(), history.begin() + historyOldest, history.end(), ordered.begin());
            return ordered;
        }

        size_t droppedHistoryFrames() const noexcept
        {
            return droppedHistory;
        }

        // CSV historie (oddelovac ';', desetinna tecka): hlavicka a radek na jednotku
        static void writeCsv(std::ostream& out, const std::vector<Record>& records)
        {
            out << "cislo;celkem_ms;zpozdeni_ms";
            for (size_t i = 0; i < kPhaseCount; ++i)
            {
                out << ';' << telemetryPhaseCsvName(static_cast<Phase>(i)) << "_ms";
            }
            out << ";jinde_ms\n";
            char buf[32];
            for (const Record& record : records)
            {
                out << record.frame;
                std::snprintf(buf, sizeof(buf), ";%.3f;%.3f", record.totalMs, record.lateMs);
                out << buf;
                for (const float milliseconds : record.phaseMs)
                {
                    std::snprintf(buf, sizeof(buf), ";%.3f", milliseconds);
                    out << buf;
                }
                std::snprintf(buf, sizeof(buf), ";%.3f", record.otherMs());
                out << buf;
                out << '\n';
            }
        }

    private:
        Config config;

        bool inFrame = false;
        double frameStart = 0.0;
        double lastMark = 0.0;
        Record current;

        bool windowStarted = false;
        double windowStart = 0.0;
        Summary window;
        double sumTotal = 0.0;
        std::array<double, kPhaseCount> sumPhase{};
        double sumOther = 0.0;
        double sumLate = 0.0;
        Summary readySummary;
        bool summaryReady = false;

        static constexpr size_t kMaxSpikeQueue = 16;
        std::array<Record, kMaxSpikeQueue> spikeQueue{};
        uint32_t spikeCount = 0;
        uint32_t spikeTaken = 0;

        std::vector<Record> history;
        size_t historyOldest = 0;   // index nejstarsi, az je historie plna
        size_t droppedHistory = 0;
    };

    using FrameTelemetry = Telemetry<FramePhase>;
    using FrameRecord = TelemetryRecord<FramePhase>;
    using FrameSummary = TelemetrySummary<FramePhase>;
    using LogicTelemetry = Telemetry<LogicPhase>;
    using LogicRecord = TelemetryRecord<LogicPhase>;
    using LogicSummary = TelemetrySummary<LogicPhase>;

    // ---- hlaseni (bez alokace) ----

    namespace detail
    {

        // Sklada radek po kouscich do pameti pevne velikosti; co se nevejde, se
        // orizne.
        class TelemetryLine
        {
            char* text;
            size_t size;
            size_t length = 0;

        public:

            TelemetryLine(char* text, size_t size) noexcept
                : text(text)
                , size(size)
            {
            }

            template <typename... Args>
            void add(const char* format, Args... args) noexcept
            {
                if (length + 1 >= size)
                {
                    return;
                }
                const int added = std::snprintf(text + length, size - length, format, args...);
                if (added > 0)
                {
                    length = (std::min)(length + size_t(added), size - 1);
                }
            }

            // pocet zapsanych znaku bez koncove nuly
            size_t written() const noexcept
            {
                return length;
            }
        };

    }

    // Radek zaseku: "<co> <cislo> <celkem> ms | zpozdeni x | <usek> x | ... | jinde x"
    // (zpozdeni jen kdyz > 0). Vrati pocet zapsanych znaku (oriznute na size).
    template <typename Phase>
    size_t formatTelemetrySpike(char* buf, size_t size, const char* what,
        const TelemetryRecord<Phase>& record) noexcept
    {
        detail::TelemetryLine line(buf, size);
        line.add("%s %u %.1f ms", what, static_cast<unsigned>(record.frame), double(record.totalMs));
        if (record.lateMs > 0.0f)
        {
            line.add(" | zpozdeni %.1f", double(record.lateMs));
        }
        for (size_t i = 0; i < kTelemetryPhaseCount<Phase>; ++i)
        {
            line.add(" | %s %.1f", telemetryPhaseName(static_cast<Phase>(i)), double(record.phaseMs[i]));
        }
        line.add(" | jinde %.1f", double(record.otherMs()));
        return line.written();
    }

    // Radek souhrnu: "<pocet> <jednotka>, celkem prumer/max | zpozdeni p/m |
    // <usek> p/m | ... | zaseky N (nehl. M)".
    template <typename Phase>
    size_t formatTelemetrySummary(char* buf, size_t size, const char* unit,
        const TelemetrySummary<Phase>& summary) noexcept
    {
        detail::TelemetryLine line(buf, size);
        line.add("%u %s %.1f/%.1f ms", static_cast<unsigned>(summary.frames), unit,
            double(summary.avgTotalMs), double(summary.maxTotalMs));
        if (summary.maxLateMs > 0.0f)
        {
            line.add(" | zpozdeni %.1f/%.1f", double(summary.avgLateMs), double(summary.maxLateMs));
        }
        for (size_t i = 0; i < kTelemetryPhaseCount<Phase>; ++i)
        {
            line.add(" | %s %.1f/%.1f", telemetryPhaseName(static_cast<Phase>(i)),
                double(summary.avgPhaseMs[i]), double(summary.maxPhaseMs[i]));
        }
        line.add(" | jinde %.1f/%.1f | zaseky %u (nehl. %u)",
            double(summary.avgOtherMs), double(summary.maxOtherMs),
            static_cast<unsigned>(summary.spikes), static_cast<unsigned>(summary.spikesNotReported));
        return line.written();
    }

    // Zaseky (warning) a souhrn okna (info) do Core::Log - bez cekani a bez
    // alokace; vola vlakno, ktere telemetrii vlastni. `prefix` uvozuje radky
    // ("telemetrie" / "telemetrie logiky"), `spikeWhat` a `unit` pojmenuji
    // jednotku ("zasek snimku" / "snimku").
    template <typename Phase>
    void reportTelemetry(Telemetry<Phase>& telemetry, const char* prefix,
        const char* spikeWhat, const char* unit) noexcept
    {
        char line[LogRecord::kTextSize];
        TelemetryRecord<Phase> spike;
        while (telemetry.takeSpike(spike))
        {
            formatTelemetrySpike(line, sizeof(line), spikeWhat, spike);
            Log::warning("%s: %s", prefix, line);
        }
        TelemetrySummary<Phase> summary;
        if (telemetry.takeSummary(summary))
        {
            formatTelemetrySummary(line, sizeof(line), unit, summary);
            Log::info("%s: %s", prefix, line);
        }
    }

    // Jmeno CSV dalsi telemetrie vedle zadaneho: pripona se vlozi pred
    // koncovku souboru ("w/t.csv" + "-logika" -> "w/t-logika.csv"), bez
    // koncovky se pripoji na konec. Tecka v nazvu slozky koncovka neni.
    inline std::string telemetryCsvPathWithSuffix(const std::string& path, const char* suffix)
    {
        const size_t slash = path.find_last_of("/\\");
        const size_t dot = path.find_last_of('.');
        // koncovka = tecka za posledni slozkou, ne na zacatku jmena
        const size_t nameStart = slash == std::string::npos ? 0 : slash + 1;
        const bool hasExt = dot != std::string::npos && dot > nameStart;
        return hasExt ? path.substr(0, dot) + suffix + path.substr(dot) : path + suffix;
    }

    // Cesta k CSV v pripravene slozce, kdyz jmeno souboru nikdo nezadal:
    // <folder>/<RRRRMMDD>-<HHMMSS>-<name>-<part>.csv. Znaky, ktere ve jmene
    // souboru byt nesmi, nahradi pomlcka; kdyz uz soubor existuje, prida se _2, _3...
    // folder i vysledek jsou UTF-8.
    inline std::string telemetryCsvPathInFolder(const std::string& folder, const std::tm& when,
                                                std::string_view name, std::string_view part)
    {
        char time[64];
        std::snprintf(time, sizeof(time), "%04d%02d%02d-%02d%02d%02d", when.tm_year + 1900, when.tm_mon + 1,
                      when.tm_mday, when.tm_hour, when.tm_min, when.tm_sec);
        std::string base = time;
        for (const std::string_view word : { name, part })
        {
            if (!word.empty())
            {
                base += '-';
                base += word;
            }
        }
        for (char& c : base)
        {
            const bool forbidden = static_cast<unsigned char>(c) < 0x20
                || std::string_view(" <>:\"/\\|?*").find(c) != std::string_view::npos;
            c = forbidden ? '-' : c;
        }
        std::string file = base;
        std::error_code ignored;
        for (int copy = 2; std::filesystem::exists(pathFromUtf8(folder + "/" + file + ".csv"), ignored); ++copy)
        {
            file = base + "_" + std::to_string(copy);
        }
        return folder + "/" + file + ".csv";
    }

    // Historie do CSV souboru na konci behu (vlastnici vlakno, mereni uz
    // stoji); selhani zapisu je chyba prostredi za behu: nahlasi se, beh
    // konci normalne.
    template <typename Phase>
    void writeTelemetryCsvFile(const Telemetry<Phase>& telemetry, const std::string& path, const char* prefix) noexcept
    {
        try
        {
            std::ofstream out(pathFromUtf8(path), std::ios::binary);   // cesta je UTF-8
            if (!out)
            {
                Log::warning("%s: soubor %s nejde otevrit - CSV se nezapise", prefix, path.c_str());
                return;
            }
            const auto records = telemetry.historyFramesRecorded();
            Telemetry<Phase>::writeCsv(out, records);
            out.close();
            if (out.fail())
            {
                Log::warning("%s: zapis do %s selhal (plny disk?) - CSV muze byt neuplne", prefix, path.c_str());
                return;
            }
            Log::info("%s: %zu zaznamu zapsano do %s%s", prefix, records.size(), path.c_str(),
                      telemetry.droppedHistoryFrames() ? " (jen posledni, starsi se nevesly)" : "");
        }
        catch (const std::exception& error)
        {
            Log::warning("%s: zapis CSV selhal: %s", prefix, error.what());
        }
    }

    // Totez do slozky folder (zalozi ji) pod jmenem podle casu, viz telemetryCsvPathInFolder.
    template <typename Phase>
    void writeTelemetryCsvToFolder(const Telemetry<Phase>& telemetry, const std::string& folder,
                                   std::string_view name, std::string_view part, const char* prefix) noexcept
    {
        try
        {
            const std::time_t now = std::time(nullptr);
            std::tm local{};
            localtime_s(&local, &now);
            std::error_code ignored;   // kdyz slozka nevznikne, ohlasi to otevreni souboru
            std::filesystem::create_directories(pathFromUtf8(folder), ignored);
            writeTelemetryCsvFile(telemetry, telemetryCsvPathInFolder(folder, local, name, part), prefix);
        }
        catch (const std::exception& error)
        {
            Log::warning("%s: zapis CSV selhal: %s", prefix, error.what());
        }
    }

}
