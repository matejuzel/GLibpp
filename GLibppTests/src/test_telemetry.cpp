// Testy telemetrie (Core::Telemetry: snimky Telemetrie-1, kroky logiky Telemetrie-2):
// usek trva od predchoziho mezniku, souhrn okna (prumer, maximum), zaseky
// nad prahem se stropem hlaseni, historie pro CSV a jeho format. Casy jsou
// vymyslene; porovnava se s toleranci 1 us (desetinne kroky nejsou presne).

#define NOMINMAX
#include <windows.h>
#include "TestRunner.h"
#include "Telemetry.h"
#include "TimeManager.h"
#include "SleeperWin32.h"
#include "FrameRateWindow.h"
#include "HeapOps.h"
#include "ReferenceImage.h"
#include "Utf8Path.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

namespace
{

    using GLibpp::Core::FramePhase;
    using GLibpp::Core::FrameRecord;
    using GLibpp::Core::FrameSummary;
    using GLibpp::Core::FrameTelemetry;
    using GLibppTests::check;

    // jeden snimek: streaming 1 ms, krok `stepMs`, present 2 ms, takt zbytek do `totalMs`
    void frame(FrameTelemetry& t, double& now, uint32_t index, double stepMs, double totalMs)
    {
        t.beginFrame(now);
        t.endPhase(FramePhase::Streaming, now + 0.001);
        t.endPhase(FramePhase::Step, now + 0.001 + stepMs / 1000.0);
        t.endPhase(FramePhase::Present, now + 0.003 + stepMs / 1000.0);
        t.endPhase(FramePhase::Pacing, now + totalMs / 1000.0);
        now += totalMs / 1000.0;
        t.endFrame(now, index);
    }

    bool approx(float a, double b)
    {
        return a > b - 1e-3 && a < b + 1e-3;
    }

    void testPhasesAndSpike()
    {
        FrameTelemetry::Config c;
        c.spikeMs = 25.0;
        FrameTelemetry t(c);
        double now = 10.0;
        frame(t, now, 1, 2.0, 5.0);
        FrameRecord r;
        check(!t.takeSpike(r), "telemetrie: snimek pod prahem neni zasek");

        frame(t, now, 2, 40.0, 50.0);
        check(t.takeSpike(r), "telemetrie: snimek nad prahem je zasek");
        check(r.frame == 2 && approx(r.totalMs, 50.0), "telemetrie: zasek nese cislo snimku a celkovou dobu");
        check(approx(r.phaseMs[size_t(FramePhase::Streaming)], 1.0) && approx(r.phaseMs[size_t(FramePhase::Step)], 40.0)
              && approx(r.phaseMs[size_t(FramePhase::Present)], 2.0) && approx(r.phaseMs[size_t(FramePhase::Pacing)], 7.0),
            "telemetrie: usek trva od predchoziho mezniku do sveho konce");
        check(approx(r.phaseMs[size_t(FramePhase::Resize)], 0.0) && approx(r.phaseMs[size_t(FramePhase::Title)], 0.0),
            "telemetrie: neukonceny usek ma 0");
        check(approx(r.otherMs(), 0.0), "telemetrie: cas mimo useky (jinde) je 0, kdyz useky pokryly celou iteraci");

        // cas po poslednim useku (bez endPhase) je "jinde" - snimek i souhrn
        t.beginFrame(now);
        t.endPhase(FramePhase::Step, now + 0.002);
        now += 0.030;
        t.endFrame(now, 3);
        check(t.takeSpike(r) && approx(r.otherMs(), 28.0), "telemetrie: cas mimo merene useky se vykaze jako jinde");
        check(!t.takeSpike(r), "telemetrie: kazdy zasek se vyzvedne jen jednou");
    }

    void testSummary()
    {
        FrameTelemetry::Config c;
        c.windowSeconds = 1.0;
        FrameTelemetry t(c);
        double now = 0.0;
        FrameSummary s;
        // 99 snimku po 10 ms (krok 4 ms) = 0,99 s; okno se jeste neuzavre
        for (uint32_t i = 0; i < 99; ++i)
        {
            frame(t, now, i, 4.0, 10.0);
        }
        check(!t.takeSummary(s), "telemetrie: okno se pred svou delkou neuzavre");
        frame(t, now, 99, 20.0, 30.0);   // 100. snimek prekroci 1 s
        check(t.takeSummary(s), "telemetrie: po uplynuti okna je souhrn");
        check(s.frames == 100, "telemetrie: souhrn pocita snimky okna");
        check(approx(s.avgTotalMs, (99 * 10.0 + 30.0) / 100.0) && approx(s.maxTotalMs, 30.0),
            "telemetrie: souhrn ma prumer a maximum celku");
        check(approx(s.avgPhaseMs[size_t(FramePhase::Step)], (99 * 4.0 + 20.0) / 100.0)
              && approx(s.maxPhaseMs[size_t(FramePhase::Step)], 20.0),
            "telemetrie: souhrn ma prumer a maximum kazdeho useku");
        check(s.spikes == 1, "telemetrie: souhrn pocita zaseky okna");
        check(approx(s.avgOtherMs, 0.0) && approx(s.maxOtherMs, 0.0), "telemetrie: souhrn ma i cas mimo useky");
        check(!t.takeSummary(s), "telemetrie: souhrn se vyzvedne jen jednou");
        frame(t, now, 100, 1.0, 10.0);
        for (uint32_t i = 0; i < 99; ++i)
        {
            frame(t, now, 101 + i, 1.0, 10.0);
        }
        check(t.takeSummary(s) && s.frames == 100 && approx(s.maxTotalMs, 10.0) && s.spikes == 0,
            "telemetrie: dalsi okno zacina od nuly");
    }

    void testSpikeCap()
    {
        FrameTelemetry::Config c;
        c.spikeMs = 25.0;
        c.maxSpikesPerWindow = 3;
        FrameTelemetry t(c);
        double now = 0.0;
        for (uint32_t i = 0; i < 5; ++i)
        {
            frame(t, now, i, 30.0, 40.0);
        }
        FrameRecord r;
        uint32_t taken = 0;
        while (t.takeSpike(r))
        {
            ++taken;
        }
        check(taken == 3, "telemetrie: jednotlivych zaseku za okno nejvys maxSpikesPerWindow");
        for (uint32_t i = 0; i < 81; ++i)
        {
            frame(t, now, 5 + i, 1.0, 10.0);   // kratke snimky az za konec okna
        }
        FrameSummary s;
        check(t.takeSummary(s) && s.spikes == 5 && s.spikesNotReported == 2,
            "telemetrie: zaseky nad strop se spocitaji v souhrnu");
        frame(t, now, 99, 30.0, 40.0);
        check(t.takeSpike(r) && r.frame == 99, "telemetrie: po souhrnu se zaseky hlasi znovu");
    }

    void testHistoryAndCsv()
    {
        FrameTelemetry::Config c;
        c.historyFrames = 2;
        FrameTelemetry t(c);
        double now = 0.0;
        frame(t, now, 7, 2.0, 5.0);
        frame(t, now, 8, 3.0, 6.0);
        frame(t, now, 9, 3.0, 6.0);
        const auto numbers = [&t]
        {
            std::vector<uint32_t> n;
            for (const FrameRecord& r : t.historyFramesRecorded())
            {
                n.push_back(r.frame);
            }
            return n;
        };
        check(numbers() == std::vector<uint32_t>{ 8, 9 } && t.droppedHistoryFrames() == 1,
            "telemetrie: historie drzi poslednich historyFrames snimku od nejstarsiho, vypadle spocita");
        frame(t, now, 10, 3.0, 6.0);
        frame(t, now, 11, 3.0, 6.0);
        frame(t, now, 12, 2.0, 5.0);
        check(numbers() == std::vector<uint32_t>{ 11, 12 } && t.droppedHistoryFrames() == 4,
            "telemetrie: historie se prepisuje dokola a poradi snimku drzi");

        FrameTelemetry none(FrameTelemetry::Config{});
        frame(none, now, 1, 2.0, 5.0);
        check(none.historyFramesRecorded().empty() && none.droppedHistoryFrames() == 0,
            "telemetrie: bez historie se nic neuklada ani nepocita");

        std::ostringstream out;
        FrameTelemetry single(c);
        now = 0.0;
        frame(single, now, 7, 2.0, 5.0);
        FrameTelemetry::writeCsv(out, single.historyFramesRecorded());
        const std::string csv = out.str();
        check(csv.rfind("cislo;celkem_ms;zpozdeni_ms;streaming_ms;zmena_velikosti_ms;krok_ms;present_ms;titulek_ms;takt_ms;jinde_ms\n", 0) == 0,
            "telemetrie: CSV ma hlavicku se zpozdenim a vsemi useky");
        check(csv.find("\n7;5.000;0.000;1.000;0.000;2.000;2.000;0.000;0.000;0.000\n") != std::string::npos,
            "telemetrie: radek CSV = cislo, celek, zpozdeni a doby useku v ms, desetinna tecka");
    }
}

namespace
{

    // Casy snimku a statistika z nich (Chyba-27); presne binarni zlomky
    void testFrameRateWindow()
    {
        using GLibpp::Core::FrameRateWindow;
        {
            FrameRateWindow w(1.0, 16);
            check(w.fps() == 0.0 && w.minFrameTime() == 0.0 && w.maxFrameTime() == 0.0 && w.lowPercentileFps(0.99) == 0.0,
                "fps: bez snimku je vsechno 0");
            w.push(0.0);
            check(w.fps() == 0.0, "fps: jediny cas jeste neni snimek");
            w.push(0.25);
            w.push(0.375);
            w.push(0.875);
            check(w.fps() == 4.0, "fps: pocet snimku v okne deleny jeho delkou");
            check(w.minFrameTime() == 0.125 && w.maxFrameTime() == 0.5, "fps: nejkratsi a nejdelsi snimek");
            check(w.lowPercentileFps(1.0) == 2.0 && w.lowPercentileFps(0.0) == 8.0 && w.lowPercentileFps(0.5) == 4.0,
                "fps: percentil se bere z dob serazenych od nejkratsi");
            w.push(1.25);
            check(w.size() == 4 && w.minFrameTime() == 0.125, "fps: cas presne na kraji okna zustava, starsi vypadne");
            w.push(1.5);
            check(w.size() == 3 && w.maxFrameTime() == 0.375, "fps: vypadle snimky statistiku neovlivni");
            w.clear();
            check(w.size() == 0 && w.fps() == 0.0, "fps: clear zapomene vsechno");
        }
        {
            // plne pole, ale nejstarsi cas by z okna vypadl tak jako tak
            FrameRateWindow w(1.0, 4);
            for (double t : { 0.0, 0.25, 0.5, 0.75, 1.125 })
            {
                w.push(t);
            }
            check(w.size() == 4 && w.fps() == 4.0, "fps: plne pole, ktere okno pokryva cele, se pocita jako okno");
        }
        {
            // vic snimku v okne, nez se vejde: FPS se pocita z useku, ktery zbyl
            FrameRateWindow w(1.0, 8);
            for (int i = 0; i < 100; ++i)
            {
                w.push(i / 64.0);
            }
            check(w.size() == 8 && w.fps() == 64.0, "fps: pri plnem poli zustane FPS spravne");
            check(w.minFrameTime() == 1.0 / 64.0 && w.maxFrameTime() == 1.0 / 64.0, "fps: pretoceni kruhu neplete poradi casu");
            w.push(99 / 64.0 + 0.5);
            w.push(99 / 64.0 + 1.0);
            check(w.fps() == 3.0, "fps: po zpomaleni se pocita zase z celeho okna");
        }
        {
            FrameRateWindow w(1.0, 64);
            long ops = -1;
            double sum = 0.0;
            {
                GLibppTests::HeapOpsScope heap;
                for (int i = 0; i < 500; ++i)
                {
                    w.push(i / 32.0);
                    sum += w.fps() + w.lowPercentileFps(0.99) + w.maxFrameTime();
                }
                ops = heap.ops();
            }
            check(ops == 0 && sum > 0.0, "fps: zapis ani dotazy se nedotknou haldy");
        }
    }

    // TimeManager::dispatchAction je sablona (zadne std::function, Chyba-22):
    // callback(dt) i callback(dt, logickyCas) se zavola za kazdy cely krok
    // v akumulatoru, logicky cas roste o presny krok.
    void testDispatchAction()
    {
        GLibpp::Core::TimeManager timer(100.0);   // krok 10 ms
        Sleep(35);
        timer.tick();
        int steps = 0;
        double lastTick = -1.0, firstTick = -1.0;
        bool dtOk = true, tickOk = true;
        timer.dispatchAction([&](double dt, double tickTime)
        {
            dtOk = dtOk && dt == 0.01;
            if (firstTick < 0.0)
            {
                firstTick = tickTime;
            }
            else
            {
                tickOk = tickOk && std::abs((tickTime - lastTick) - 0.01) < 1e-9;
            }
            lastTick = tickTime;
            ++steps;
        });
        check(steps >= 3, "cas: po 35 ms a kroku 10 ms se zavolaji aspon 3 kroky");
        check(dtOk && tickOk, "cas: krok dostane presne dt a logicky cas roste o krok");
        int again = 0;
        timer.dispatchAction([&](double) { ++again; });
        check(again == 0, "cas: zbytek mensi nez krok se nezavola (callback s jednim parametrem)");
    }

    // cekani na dalsi krok: spi o slack mene, nez zbyva, a zbytek dotoci
    void testWaitForStep()
    {
        struct Recording
        {
            std::vector<double> slept;
            double slackSeconds = 0.0;

            // hned se vrati
            void sleep(double seconds) noexcept
            {
                slept.push_back(seconds);
            }

            double slack() const noexcept
            {
                return slackSeconds;
            }
        };

        const auto created = std::chrono::steady_clock::now();   // pred casovacem: pauza vlakna test nezkazi
        GLibpp::Core::TimeManager timer(50.0);   // krok 20 ms
        Recording sleeper;
        sleeper.slackSeconds = 0.005;
        timer.waitUntilNextStep(sleeper);
        const double waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - created).count();
        check(sleeper.slept.size() == 1 && sleeper.slept[0] > 0.0 && sleeper.slept[0] <= 0.015 + 1e-9, "cas: do dalsiho kroku se spi o rezervu mene");
        check(waited >= 0.02, "cas: zbytek do kroku se dotoci, i kdyz uspani skonci hned");
        int steps = 0;
        timer.dispatchAction([&](double) { ++steps; });
        check(steps >= 1, "cas: po cekani je na rade dalsi krok");

        GLibpp::Core::TimeManager soon(50.0);
        Recording careful;
        careful.slackSeconds = 0.030;   // vic, nez zbyva
        soon.waitUntilNextStep(careful);
        check(careful.slept.empty(), "cas: kdyz zbyva mene nez rezerva, uz se nespi");
    }

    // skutecne uspani: nikdy ne min nez zadano o vic nez rozliseni hodin a bez
    // velkeho prestreleni (staci jednou z mnoha - pocitac muze byt vytizeny)
    void testSleeperWin32()
    {
        GLibpp::Platform::SleeperWin32 sleeper;
        double shortest = 1.0;
        double best = 1.0;
        for (int i = 0; i < 20; ++i)
        {
            const auto start = std::chrono::steady_clock::now();
            sleeper.sleep(0.004);
            const double slept = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            shortest = std::min(shortest, slept);
            best = std::min(best, std::abs(slept - 0.004));
        }
        check(shortest > 0.0035, "uspani: nevzbudi se driv (nejkratsi " + std::to_string(shortest * 1000.0) + " ms ze 4)");
        check(best <= sleeper.slack(), "uspani: umi se trefit do ohlasene rezervy");
    }
}

namespace
{

    using GLibpp::Core::LogicPhase;
    using GLibpp::Core::LogicTelemetry;

    // zpozdeni kroku (Telemetrie-2): zasek, kdyz krok zacal pozdeji nez
    // lateSpikeMs, i kdyz sam trval kratce; 0 = zpozdeni se nesoudi;
    // souhrn nese prumer a maximum zpozdeni
    void testLateness()
    {
        LogicTelemetry::Config c;
        c.spikeMs = 25.0;
        c.lateSpikeMs = 25.0;
        LogicTelemetry t(c);
        double now = 0.0;
        auto step = [&](uint32_t i, float lateMs, double ms)
        {
            t.beginFrame(now, lateMs);
            t.endPhase(LogicPhase::Input, now + 0.0001);
            t.endPhase(LogicPhase::Update, now + ms / 1000.0);
            now += ms / 1000.0;
            t.endFrame(now, i);
            now += 0.0166 - ms / 1000.0;
        };
        step(1, 1.0f, 2.0);
        GLibpp::Core::LogicRecord r;
        check(!t.takeSpike(r), "zpozdeni: kratky krok vcas neni zasek");
        step(2, 40.0f, 2.0);
        check(t.takeSpike(r) && r.frame == 2 && approx(r.lateMs, 40.0) && approx(r.totalMs, 2.0),
            "zpozdeni: kratky krok zpozdeny nad prah je zasek a nese zpozdeni");
        step(3, 20.0f, 2.0);
        check(!t.takeSpike(r), "zpozdeni: zpozdeni pod prahem neni zasek");
        for (uint32_t i = 4; i < 70; ++i)
        {
            step(i, 1.0f, 2.0);
        }
        GLibpp::Core::LogicSummary s;
        check(t.takeSummary(s) && approx(s.maxLateMs, 40.0) && s.avgLateMs > 1.0f && s.avgLateMs < 3.0f && s.spikes == 1,
            "zpozdeni: souhrn nese maximum a prumer zpozdeni");

        LogicTelemetry::Config off = c;
        off.lateSpikeMs = 0.0;
        LogicTelemetry u(off);
        u.beginFrame(0.0, 500.0f);
        u.endFrame(0.002, 1);
        check(!u.takeSpike(r), "zpozdeni: s lateSpikeMs 0 se zpozdeni nesoudi");
    }

    // radky hlaseni: jmena useku dane sady, zpozdeni jen kdyz je, orez
    void testReportFormat()
    {
        GLibpp::Core::LogicRecord r;
        r.frame = 12;
        r.totalMs = 30.0f;
        r.lateMs = 45.5f;
        r.phaseMs[size_t(LogicPhase::Update)] = 29.0f;
        char buf[240];
        GLibpp::Core::formatTelemetrySpike(buf, sizeof(buf), "zasek kroku", r);
        const std::string line = buf;
        check(line.rfind("zasek kroku 12 30.0 ms | zpozdeni 45.5 | vstup 0.0 | streaming 0.0 | update 29.0 | publikace 0.0 | jinde 1.0", 0) == 0,
            "hlaseni: radek zaseku kroku nese cislo, zpozdeni a useky logiky");
        FrameRecord f;
        f.frame = 3;
        f.totalMs = 5.0f;
        GLibpp::Core::formatTelemetrySpike(buf, sizeof(buf), "zasek snimku", f);
        check(std::string(buf).find("zpozdeni") == std::string::npos && std::string(buf).find("| takt 0.0 |") != std::string::npos,
            "hlaseni: snimek bez zpozdeni ho neuvadi, useky jsou render smycky");
        char tiny[16];
        const size_t n = GLibpp::Core::formatTelemetrySpike(tiny, sizeof(tiny), "zasek kroku", r);
        check(n == sizeof(tiny) - 1 && tiny[sizeof(tiny) - 1] == '\0', "hlaseni: dlouhy radek se orizne a zustane ukonceny");
    }

    void testLatenessValueAndLength()
    {
        using GLibpp::Core::telemetryLateMs;
        check(approx(telemetryLateMs(1.040, 1.0), 40.0) && telemetryLateMs(1.0, 1.040) == 0.0f,
            "zpozdeni: skutecny cas minus planovany v ms, drive = 0");

        // nejdelsi radky souhrnu (cisla v tisicich ms - DIB v Debugu kresli
        // Tatry 2 s na snimek) se s predponou vejdou do zaznamu Core::Log;
        // snimky zpozdeni nemaji (0 se nevypisuje), kroky logiky ano
        auto fill = [](auto& sum)
        {
            sum.frames = 1000;
            sum.avgTotalMs = 1000.0f;
            sum.maxTotalMs = 9999.0f;
            sum.avgOtherMs = 1000.0f;
            sum.maxOtherMs = 9999.0f;
            sum.avgPhaseMs.fill(1000.0f);
            sum.maxPhaseMs.fill(9999.0f);
            sum.spikes = 1000;
            sum.spikesNotReported = 1000;
        };
        FrameSummary fs;
        fill(fs);
        GLibpp::Core::LogicSummary ls;
        fill(ls);
        ls.avgLateMs = 1000.0f;
        ls.maxLateMs = 9999.0f;
        char buf[512];
        const size_t nf = GLibpp::Core::formatTelemetrySummary(buf, sizeof(buf), "snimku", fs);
        const size_t nl = GLibpp::Core::formatTelemetrySummary(buf, sizeof(buf), "kroku", ls);
        check(nf + std::strlen("telemetrie: ") < GLibpp::Core::LogRecord::kTextSize
              && nl + std::strlen("telemetrie logiky: ") < GLibpp::Core::LogRecord::kTextSize,
            "hlaseni: nejdelsi souhrn snimku i kroku se vejde do zaznamu logu");
    }

    void testCsvPath()
    {
        using GLibpp::Core::telemetryCsvPathWithSuffix;
        check(telemetryCsvPathWithSuffix("work/telemetrie.csv", "-logika") == "work/telemetrie-logika.csv"
              && telemetryCsvPathWithSuffix("a.b/telemetrie", "-logika") == "a.b/telemetrie-logika"
              && telemetryCsvPathWithSuffix("t.csv", "-logika") == "t-logika.csv",
            "csv: pripona pred koncovku, tecka ve slozce neni koncovka");

        // cesta je UTF-8 (Chyba-11): soubor s diakritikou ve jmene vznikne
        const std::filesystem::path dir = GLibppTests::detail::repoRoot() / "work" / "test-telemetrie";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        const std::string path = GLibpp::Core::pathToUtf8(dir) + "/m\xC4\x9B\xC5\x99" "en\xC3\xAD.csv"; // "měření.csv"
        std::filesystem::remove(GLibpp::Core::pathFromUtf8(path), ec);
        FrameTelemetry::Config c;
        c.historyFrames = 1;
        FrameTelemetry t(c);
        GLibpp::Core::writeTelemetryCsvFile(t, path, "test");
        check(std::filesystem::exists(GLibpp::Core::pathFromUtf8(path)), "csv: soubor s diakritikou v ceste (UTF-8) se zapise");
    }
}

namespace GLibppTests
{

    void runTelemetryTests()
    {
        section("Cas: dispatchAction bez std::function (Chyba-22)");
        testDispatchAction();
        section("Cas: cekani na dalsi krok");
        testWaitForStep();
        testSleeperWin32();
        testFrameRateWindow();
        section("Telemetrie snimku (Telemetrie-1)");
        testPhasesAndSpike();
        testSummary();
        testSpikeCap();
        testHistoryAndCsv();
        section("Telemetrie logiky (Telemetrie-2)");
        testLateness();
        testReportFormat();
        testCsvPath();
        testLatenessValueAndLength();
    }

}
