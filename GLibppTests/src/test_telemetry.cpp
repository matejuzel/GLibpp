// Testy telemetrie snimku (Core::FrameTelemetry, backlog Telemetrie-1):
// usek trva od predchoziho mezniku, souhrn okna (prumer, maximum), zaseky
// nad prahem se stropem hlaseni, historie pro CSV a jeho format. Casy jsou
// vymyslene; porovnava se s toleranci 1 us (desetinne kroky nejsou presne).

#include "TestRunner.h"
#include "FrameTelemetry.h"

#include <sstream>
#include <string>

namespace {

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

    bool near(float a, double b) { return a > b - 1e-3 && a < b + 1e-3; }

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
        check(r.frame == 2 && near(r.totalMs, 50.0), "telemetrie: zasek nese cislo snimku a celkovou dobu");
        check(near(r.phaseMs[size_t(FramePhase::Streaming)], 1.0) && near(r.phaseMs[size_t(FramePhase::Step)], 40.0)
              && near(r.phaseMs[size_t(FramePhase::Present)], 2.0) && near(r.phaseMs[size_t(FramePhase::Pacing)], 7.0),
            "telemetrie: usek trva od predchoziho mezniku do sveho konce");
        check(near(r.phaseMs[size_t(FramePhase::Resize)], 0.0) && near(r.phaseMs[size_t(FramePhase::Title)], 0.0),
            "telemetrie: neukonceny usek ma 0");
        check(near(r.otherMs(), 0.0), "telemetrie: cas mimo useky (jinde) je 0, kdyz useky pokryly celou iteraci");

        // cas po poslednim useku (bez endPhase) je "jinde" - snimek i souhrn
        t.beginFrame(now);
        t.endPhase(FramePhase::Step, now + 0.002);
        now += 0.030;
        t.endFrame(now, 3);
        check(t.takeSpike(r) && near(r.otherMs(), 28.0), "telemetrie: cas mimo merene useky se vykaze jako jinde");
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
        for (uint32_t i = 0; i < 99; ++i) frame(t, now, i, 4.0, 10.0);
        check(!t.takeSummary(s), "telemetrie: okno se pred svou delkou neuzavre");
        frame(t, now, 99, 20.0, 30.0);   // 100. snimek prekroci 1 s
        check(t.takeSummary(s), "telemetrie: po uplynuti okna je souhrn");
        check(s.frames == 100, "telemetrie: souhrn pocita snimky okna");
        check(near(s.avgTotalMs, (99 * 10.0 + 30.0) / 100.0) && near(s.maxTotalMs, 30.0),
            "telemetrie: souhrn ma prumer a maximum celku");
        check(near(s.avgPhaseMs[size_t(FramePhase::Step)], (99 * 4.0 + 20.0) / 100.0)
              && near(s.maxPhaseMs[size_t(FramePhase::Step)], 20.0),
            "telemetrie: souhrn ma prumer a maximum kazdeho useku");
        check(s.spikes == 1, "telemetrie: souhrn pocita zaseky okna");
        check(near(s.avgOtherMs, 0.0) && near(s.maxOtherMs, 0.0), "telemetrie: souhrn ma i cas mimo useky");
        check(!t.takeSummary(s), "telemetrie: souhrn se vyzvedne jen jednou");
        frame(t, now, 100, 1.0, 10.0);
        for (uint32_t i = 0; i < 99; ++i) frame(t, now, 101 + i, 1.0, 10.0);
        check(t.takeSummary(s) && s.frames == 100 && near(s.maxTotalMs, 10.0) && s.spikes == 0,
            "telemetrie: dalsi okno zacina od nuly");
    }

    void testSpikeCap()
    {
        FrameTelemetry::Config c;
        c.spikeMs = 25.0;
        c.maxSpikesPerWindow = 3;
        FrameTelemetry t(c);
        double now = 0.0;
        for (uint32_t i = 0; i < 5; ++i) frame(t, now, i, 30.0, 40.0);
        FrameRecord r;
        uint32_t taken = 0;
        while (t.takeSpike(r)) ++taken;
        check(taken == 3, "telemetrie: jednotlivych zaseku za okno nejvys maxSpikesPerWindow");
        for (uint32_t i = 0; i < 81; ++i) frame(t, now, 5 + i, 1.0, 10.0);   // kratke snimky az za konec okna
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
        check(t.historyFramesRecorded().size() == 2 && t.historyFramesRecorded()[0].frame == 7
              && t.historyFramesRecorded()[1].frame == 8 && t.droppedHistoryFrames() == 1,
            "telemetrie: historie drzi prvnich historyFrames snimku, dalsi spocita jako zahozene");

        FrameTelemetry none(FrameTelemetry::Config{});
        frame(none, now, 1, 2.0, 5.0);
        check(none.historyFramesRecorded().empty() && none.droppedHistoryFrames() == 0,
            "telemetrie: bez historie se nic neuklada ani nepocita");

        std::ostringstream out;
        FrameTelemetry::writeCsv(out, t.historyFramesRecorded());
        const std::string csv = out.str();
        check(csv.rfind("snimek;celkem_ms;streaming_ms;zmena_velikosti_ms;krok_ms;present_ms;titulek_ms;takt_ms;jinde_ms\n", 0) == 0,
            "telemetrie: CSV ma hlavicku se vsemi useky");
        check(csv.find("\n7;5.000;1.000;0.000;2.000;2.000;0.000;0.000;0.000\n") != std::string::npos,
            "telemetrie: radek CSV = snimek a doby useku v ms, desetinna tecka");
    }
}

namespace GLibppTests {

    void runTelemetryTests()
    {
        section("Telemetrie snimku (Telemetrie-1)");
        testPhasesAndSpike();
        testSummary();
        testSpikeCap();
        testHistoryAndCsv();
    }

}
