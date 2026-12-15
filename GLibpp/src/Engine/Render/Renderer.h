#pragma once

#include "FramePipeline.h"
#include "FrameTelemetry.h"
#include "TextureStreaming.h"
#include "WindowWin32.h"
#include <cstdint>
#include <fstream>
#include <optional>
#include <iostream>
#include <cstdio>
#include <string>
#include <string_view>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")

#include "AtomicMailbox.h"
#include "Log.h"
#include "RunState.h"
#include "TimeManager.h"

namespace GLibpp::Render {

    // pozadavek na resize z vlakna okna (WM_SIZE); do render vlakna
    // cestuje pres Core::AtomicMailbox - oba rozmery se prenaseji nedelitelne
    // jednim atomikem a novejsi pozadavek prepise starsi (posledni vyhrava).
    // Minimalizace (0x0) se pakuje na nulu = prazdna schranka; to nevadi,
    // resize(0,0) se stejne ignoruje.
    struct ResizeRequest {
        uint32_t width = 0;
        uint32_t height = 0;
    };

    // Co vykreslovaci smycka sdili s vlakny, ktera ji ridi. Vlastni to ten, kdo
    // smycku spousti (hostitel), a musi to prezit Renderer i jeho vlakno -
    // Renderer sam vznika a zanika na render vlakne, takze na nej jine vlakno
    // sahat nemuze.
    template <typename Device>
    struct RenderLoopControl {
        // stop() z ridiciho vlakna smycku ukonci (i kdyz jeste nezacala);
        // smycka sama vola jen start() a isRunning()
        Core::RunState running;

        // set() z vlakna okna: nova velikost klientske plochy. Smycka si
        // pozadavek vybere na zacatku dalsiho snimku, posledni vyhrava.
        Core::AtomicMailbox<ResizeRequest> resizeRequest;

        // streamovane textury (Streaming-12, -13): smycka na zacatku snimku
        // zapoji hotove nahrane textury a provede pusteni (applyResults);
        // nullptr = nic
        TextureStreamer<Device>* textureStreamer = nullptr;
    };

    // kolik streamovanych textur smi smycka zapojit za jeden snimek. Se
    // zarizenim, ktere nahrava mimo render vlakno (CUDA), je zapojeni
    // levne; bez nej (DIB) je to kopie desitek az stovek MB (0,5 m/px blok
    // ~80 MB), vic naraz by snimek protahlo
    constexpr uint32_t kStreamedUploadsPerFrame = 1;

    // Nastaveni vykreslovaci smycky. Plni je aplikace (demo z configu) a
    // Renderer si drzi kopii - zadne citani configu za behu. Nastaveni
    // VZHLEDU sceny (barva pozadi, shadery) sem nepatri: ta zna jen hra a
    // pouzije je pri stavbe draw listu.
    struct RenderSettings {
        // Takt snimku urcuji fpsLimit a vsync dohromady:
        //  - vsync a fpsLimit == 0: jeden snimek na kompozici obrazovky
        //    (DwmFlush), tedy obnovovaci frekvence monitoru;
        //  - vsync a fpsLimit > 0: jeden snimek na kazdou N-tou kompozici,
        //    N = obnovovaci frekvence / fpsLimit zaokrouhleno (nejmene 1).
        //    Snimkova frekvence je tedy nejblizsi podil obnovovaci frekvence,
        //    ne presne fpsLimit: 120 na 200Hz monitoru da 100, 60 da 67.
        //    Duvod: snimek, ktery neni svazany s obrazovkou, na ni zustava
        //    stridave ruzny pocet obnoveni (120 na 200 Hz: 5, 10, 10, 5 ms)
        //    a pohyb se trha. Plynuly je jen cely pocet obnoveni na snimek;
        //  - bez vsync a fpsLimit > 0: presne fpsLimit snimku za sekundu,
        //    bez ohledu na obrazovku - s trhanim popsanym vyse, pokud fpsLimit
        //    neni podilem obnovovaci frekvence;
        //  - bez vsync a fpsLimit == 0: bez omezeni, smycka toci naplno.
        //    Je to merici rezim - teprve bez stropu je videt skutecny vykon
        //    backendu (viz skill glib-detect-machine) - a vytizi jedno jadro
        //    na 100 %.

        // vsync: svazat snimky s kompozici obrazovky
        bool vsync = true;

        // Strop snimkove frekvence v snimcich za sekundu; 0 = bez stropu.
        // Kdyz snimek trva dele, nez strop dovoluje, dalsi zacne hned a
        // zpozdeni se nedohani.
        double fpsLimit = 0.0;

        // 1x/s vypis pocitadel clampu interpolacni alfy (zaseky logiky)
        bool interpClampLog = true;

        // Statistika trojuhelniku v titulku okna: vykreslene (po orezu
        // frustumem) / odeslane za posledni snimek pred obnovou titulku
        // (FrameStats.h). Vychozi vypnuto - na CUDA stoji maly kernel na
        // draw a jedno cteni z GPU za snimek, DIB skoro nic.
        bool triangleStats = false;

        // Backend vybral Auto: titulek pak ukaze "[<backend> · auto]", aby bylo
        // videt, ze nebyl vyzadan vyslovne. Nastavuje Host::runWithBackend;
        // hra a klient volajici Host::run primo ho nechavaji false.
        bool backendAutomatic = false;

        // Telemetrie snimku (Core::FrameTelemetry, backlog Telemetrie-1): 1x za
        // sekundu souhrn useku smycky (prumer a maximum) a kazdy snimek delsi
        // nez telemetrySpikeMs s rozpisem, kde stal (Core::Log). Vychozi
        // vypnuto - vypnuta stoji jednu podminku na usek. telemetryCsv = soubor,
        // kam se po skonceni smycky zapise kazdy snimek (prvnich ~75 s pri
        // 200 FPS); prazdne = bez souboru. Kdyz smycku ukonci vyjimka, CSV se
        // nezapise.
        bool telemetry = false;
        double telemetrySpikeMs = 25.0;
        std::string telemetryCsv;

        // Jmeno aplikace na zacatek titulku okna (frameTitle); prazdne = jen
        // statistiky. Nastavuje hostitel z Host::Settings::title - hodnotu,
        // kterou sem aplikace zapise sama, Host::run prepise.
        std::string appName;
    };

    // Co vykreslovaci smycka jednou za sekundu pise do titulku okna.
    struct FrameTitleInput {
        std::string_view appName;    // jmeno aplikace; prazdne = bez nej
        std::string_view backend;    // backend, ktery opravdu bezi (vcetne "· auto")
        double fps = 0.0;
        double low1 = 0.0;           // 1% Low
        double low01 = 0.0;          // 0.1% Low
        double minFps = 0.0;         // nejpomalejsi snimek prevedeny na FPS
        double maxFps = 0.0;         // nejrychlejsi snimek prevedeny na FPS
        std::string_view extra;      // pripojeny text (statistika trojuhelniku); prazdny = nic
        long frameIndex = 0;
    };

    // Text titulku: "<aplikace> · [<backend>] FPS: ... [Frame: N]". Backend je
    // hned za jmenem aplikace zamerne - vybira se pri startu, takze jinak neni
    // z beziciho okna poznat, ktery bezi (backlog Engine-15); jmeno aplikace
    // zustava videt (backlog Engine-7). Bez alokace (pevne pole, UTF-8): render
    // smycka za behu nealokuje - alokace cekala na zamek debugove haldy, kdyz
    // pracovni vlakno streamovani alokovalo stovky MB (Chyba-22). Delsi text
    // se orizne.
    struct FrameTitleText { char text[256] = {}; };

    inline FrameTitleText frameTitle(const FrameTitleInput& in) noexcept
    {
        FrameTitleText t;
        std::snprintf(t.text, sizeof(t.text), "%.*s%s[%.*s] FPS: %.0f ||| 1%% Low: %.0f ||| 0.1%% Low: %.0f ||| Min/Max: %.0f/%.0f%s%.*s [Frame: %ld]",
            static_cast<int>(in.appName.size()), in.appName.data(), in.appName.empty() ? "" : " \u00b7 ",
            static_cast<int>(in.backend.size()), in.backend.data(),
            in.fps, in.low1, in.low01, in.minFps, in.maxFps,
            in.extra.empty() ? "" : " ||| ", static_cast<int>(in.extra.size()), in.extra.data(), in.frameIndex);
        return t;
    }

    // Kolik kompozic obrazovky pripada na jeden snimek, kdyz je zapnuty
    // vsync i strop (viz RenderSettings). Neznama obnovovaci frekvence
    // (refreshHz <= 0) nebo vypnuty strop davaji 1.
    inline uint32_t compositionsPerFrame(double refreshHz, double fpsLimit) noexcept
    {
        if (refreshHz <= 0.0 || fpsLimit <= 0.0) return 1;
        const double n = refreshHz / fpsLimit + 0.5;
        return n < 1.0 ? 1u : static_cast<uint32_t>(n);
    }

    // Text statistiky trojuhelniku do titulku okna:
    // "Tri: <vykreslene> / <odeslane>", cisla po tisicich oddelena mezerou
    // (napr. "Tri: 23 410 / 165 628"). Bez alokace (render vlakno, Chyba-22),
    // bez okna a hodin, testovane; vejde se i UINT64_MAX.
    struct TriangleStatsText { char text[64] = {}; };

    inline TriangleStatsText triangleStatsText(const FrameStats& stats) noexcept
    {
        auto grouped = [](uint64_t value, char* out, size_t cap) {
            char digits[24];
            const int n = std::snprintf(digits, sizeof(digits), "%llu", static_cast<unsigned long long>(value));
            size_t o = 0;
            for (int i = 0; i < n && o + 1 < cap; ++i) {
                if (i > 0 && (n - i) % 3 == 0 && o + 1 < cap) out[o++] = ' ';
                if (o + 1 < cap) out[o++] = digits[i];
            }
            out[o] = '\0';
        };
        char drawn[32], submitted[32];
        grouped(stats.trianglesDrawn, drawn, sizeof(drawn));
        grouped(stats.trianglesSubmitted, submitted, sizeof(submitted));
        TriangleStatsText t;
        std::snprintf(t.text, sizeof(t.text), "Tri: %s / %s", drawn, submitted);
        return t;
    }

    // Obnovovaci frekvence, se kterou sklada obraz kompozitor; 0 = nezjisteno.
    inline double compositionRefreshHz() noexcept
    {
        DWM_TIMING_INFO ti{};
        ti.cbSize = sizeof(ti);
        if (FAILED(DwmGetCompositionTimingInfo(nullptr, &ti)) || ti.rateRefresh.uiDenominator == 0) return 0.0;
        return static_cast<double>(ti.rateRefresh.uiNumerator) / ti.rateRefresh.uiDenominator;
    }

    // Vykreslovaci smycka nad zarizenim Device pro hru Game.
    //
    // O obsahu sceny nevi nic: stav sveta, jeho interpolaci, stavbu draw
    // listu i jeho kapacitu dodava typ Game (pozadavky viz DrawListSource).
    // Samotny snimek (prijem stavu od logiky, interpolace v case, stavba a
    // prehrani draw listu, targety okna) je krok FramePipeline::step. Renderer
    // k nemu pridava to, co krok zamerne nema: zarizeni, hodiny, prevzeti
    // pozadavku na zmenu velikosti z vlakna okna, poslani obrazu na
    // obrazovku, cekani na obrazovku, titulek okna a vypisy.
    //
    // Vlakna: cely Renderer zije na RENDER vlakne - konstruktor (vznik
    // zarizeni a targetu), runLoop i destruktor (zanik zarizeni). Ostatni
    // vlakna s nim mluvi jen pres RenderLoopControl. Zarizeni tak ma jedine
    // vlakno, coz potrebuje backend s kontextem vazanym na vlakno (OpenGL).
    template <typename Device, typename Game>
        requires DrawListSource<Game>
    class Renderer {

    private:

        using Pipeline = FramePipeline<Device, Game>;
        using SnapshotBuffer = typename Pipeline::SnapshotBuffer;

        // poradi clenu je poradi vzniku: pipeline si drzi odkaz na device
        Device device;
        Pipeline pipeline;

        // stav behu a pozadavek na zmenu velikosti - vlastni je ten, kdo smycku ridi
        RenderLoopControl<Device>& control;

        float logicHz;

        // nastaveni z configu (viz RenderSettings) - kopie, cte se jen odsud
        RenderSettings settings;

    public:

        // Vola se na render vlakne. Okno uz musi byt postavene; okno, game,
        // resources, logicStateBuffered i control musi Renderer prezit.
        // Kdyz se nepodari vytvorit zarizeni, targety okna nebo alokovat
        // draw list s kapacitou, kterou rekla hra, vyhodi vyjimku. Vyjimka:
        // CUDA target, kteremu nevyjde alokace na GPU, vznikne rozbity a
        // vyjimku nehodi (backlog Chyba-14).
        Renderer(Platform::WindowWin32& window, Assets::ResourceManager& resources, const Game& game,
                 SnapshotBuffer& logicStateBuffered, float logicHz,
                 const RenderSettings& settings, RenderLoopControl<Device>& control)
            : device(window)
            , pipeline(device, resources, game, logicStateBuffered, logicHz,
                    window.getClientWidth(), window.getClientHeight())
            , control(control)
            , logicHz(logicHz)
            , settings(settings)
        {
            device.frameStatsEnable(settings.triangleStats);
            const FrameInfo targets = pipeline.frameInfo();
            Core::Log::debug("vykreslovani: barevny target %u, hloubkovy target %u",
                             static_cast<unsigned>(targets.framebuffer.index), static_cast<unsigned>(targets.depthbuffer.index));
        }

        // Zmrazi uloziste assetu a nahraje je do zarizeni
        // (FramePipeline::uploadResources). Vola se prave jednou, na render
        // vlakne, pred runLoop; od te chvile do uloziste nikdo nezapisuje.
        void uploadResources()
        {
            pipeline.uploadResources();
        }

        // Telo render vlakna: kresli, dokud ridici vlakno nezavola
        // control.running.stop(). Predpoklad: uploadResources uz probehlo.
        void runLoop()
        {
            // diagnostika clampu interpolacni alfy (1 Hz vypis, jen kdyz k necemu doslo)
            uint32_t interpClampHi = 0; // t > 1: stav prisel pozde, snimek se opakuje
            uint32_t interpClampLo = 0; // t < 0: vizualni cas pred prev, hraje se prev
            // zaskuby (chybejici stav > pul ticku) se jen pocitaji a hlasi
            // nejvys jednou za sekundu - pri zaseknuti logiky by jinak plnily
            // buffer hlaseni kazdy snimek
            uint32_t stalls = 0;
            double worstStall = 0.0;

            // statistika trojuhelniku posledniho snimku (jen se zapnutou)
            FrameStats lastFrameStats;

            // jmeno backendu do titulku; vybrany automaticky = s poznamkou
            const std::string backendLabel = std::string(Device::kBackendName)
                + (settings.backendAutomatic ? " \u00b7 auto" : "");

            Core::TimeManager timer(logicHz, true);
            Core::TimeManager timer1Hz(1.0); // pro výpočet FPS každou sekundu
            Core::TimeManager timerSyncV(logicHz); // fallback pacing, pouzije se jen kdyz selze DwmFlush()

            // strop snimkove frekvence (jen kdyz je zapnuty)
            const bool limited = settings.fpsLimit > 0.0;
            Core::TimeManager timerLimit(limited ? settings.fpsLimit : 60.0);
            // vsync + strop: snimek na kazdou N-tou kompozici. Frekvence se cte
            // jednou pri startu smycky.
            const uint32_t syncEvery = compositionsPerFrame(compositionRefreshHz(), settings.fpsLimit);

            // telemetrie snimku (jen zapnuta): meznik useku = cas z timeru
            std::optional<Core::FrameTelemetry> telemetry;
            if (settings.telemetry) {
                Core::FrameTelemetry::Config tc;
                tc.spikeMs = settings.telemetrySpikeMs;
                tc.historyFrames = settings.telemetryCsv.empty() ? 0 : kTelemetryHistoryFrames;
                telemetry.emplace(tc);
            }
            auto mark = [&](Core::FramePhase phase) {
                if (telemetry) [[unlikely]] telemetry->endPhase(phase, timer.sinceStart());
            };

            control.running.start();

            while (control.running.isRunning())
            {
                if (telemetry) [[unlikely]] telemetry->beginFrame(timer.sinceStart());

                // streamovane textury: obsah mist se meni jen tady, mezi
                // snimky (predchozi snimek muze na GPU jeste bezet - zarizeni
                // uvolnuje razene streamem) - kontrakt DeviceBase::textureStream
                if (control.textureStreamer)
                    control.textureStreamer->applyResults(device, kStreamedUploadsPerFrame);
                mark(Core::FramePhase::Streaming);
                // budouci seam pro MESHE vznikle za behu (Streaming-2): stejny
                // vzor - fronta z logiky (Core::SpscQueue), registrace a nahrani
                // az tady na render vlakne, mezi snimky

                if (ResizeRequest rq; control.resizeRequest.consume(rq))
                {
                    // nejvys jednou za snimek, i kdyz se okraj okna tahne;
                    // selhani nahlasi zarizeni samo (DeviceBase::targetResize)
                    if (pipeline.resize(rq.width, rq.height))
                        Core::Log::debug("okno: nova velikost %u x %u", static_cast<unsigned>(rq.width), static_cast<unsigned>(rq.height));
                }

                mark(Core::FramePhase::Resize);

                timer.tickAndFlush();

                // snimek pro tento okamzik; hodiny maji spolecny pocatek s hodinami logiky
                const FrameStepInfo info = pipeline.step(timer.sinceStart());
                mark(Core::FramePhase::Step);

                device.present(pipeline.frameInfo().framebuffer);

                // statistika snimku je kompletni az po present (CUDA)
                if (settings.triangleStats) lastFrameStats = device.frameStatsTake();
                mark(Core::FramePhase::Present);

                // logujeme jen skutecne zaseky logiky (chybejici stav > pul ticku);
                // drobne pretece alfy se tise orizne
                if (info.alphaRaw >= 1.5) {
                    ++stalls;
                    if (info.alphaRaw > worstStall) worstStall = info.alphaRaw;
                }
                if (info.alphaRaw > 1.0) ++interpClampHi; else if (info.alphaRaw < 0.0) ++interpClampLo;

                timer1Hz.tickAndDispatchAction([&](double dt) {
                    const TriangleStatsText extra = settings.triangleStats ? triangleStatsText(lastFrameStats) : TriangleStatsText{};
                    FrameTitleInput title;
                    title.appName = settings.appName;
                    title.backend = backendLabel;
                    title.fps = timer.getFps();
                    title.low1 = timer.getLow1Percent();
                    title.low01 = timer.getLowPoint1Percent();
                    title.minFps = timer.getMaxFrameTimeFps();
                    title.maxFps = timer.getMinFrameTimeFps();
                    title.extra = extra.text;
                    title.frameIndex = info.frameIndex;
                    device.getWindow().postTitle(frameTitle(title).text);
                    if (stalls) {
                        Core::Log::warning("Zaskub: %u snimku za posledni sekundu, nejvic t = %.3f",
                                           static_cast<unsigned>(stalls), worstStall);
                        stalls = 0; worstStall = 0.0;
                    }
                    if (interpClampHi || interpClampLo) {
                        if (settings.interpClampLog) {
                            Core::Log::info("Interp clamp/s: t>1: %u | t<0: %u",
                                            static_cast<unsigned>(interpClampHi), static_cast<unsigned>(interpClampLo));
                        }
                        interpClampHi = 0; interpClampLo = 0;
                    }
                });
                mark(Core::FramePhase::Title);

                // Takt snimku (viz RenderSettings).
                //
                // Synchronizace s kompozitorem: DwmFlush() blokuje do dalsi kompozice (vblank),
                // takze snimky jdou na obrazovku v pravidelnem rytmu refresh rate monitoru.
                // Se stropem se ceka na syncEvery kompozic, takze kazdy snimek je
                // na obrazovce stejny pocet obnoveni. Plati, dokud se prace na
                // snimku vejde do jedne periody obrazovky; delsi snimek zabere
                // o kompozici vic.
                if (settings.vsync)
                {
                    bool synced = true;
                    for (uint32_t i = 0; i < syncEvery && synced; ++i) synced = SUCCEEDED(DwmFlush());
                    if (!synced)
                    {
                        // fallback kdyz DWM neni k dispozici: pevny pacing na strop, jinak na logicHz
                        Core::TimeManager& fallback = limited ? timerLimit : timerSyncV;
                        fallback.tick();
                        fallback.waitUntilNextStep();
                        fallback.dispatchAction([](double dt) {});
                    }
                }
                // Strop bez vsync: pocka do zacatku dalsiho kroku 1 / fpsLimit
                // (spanek + kratke dotoceni, viz TimeManager::waitUntilNextStep).
                // Zbytek casu se prenasi do dalsiho kroku, takze se chyba nescita
                // a prumer sedi presne.
                else if (limited)
                {
                    timerLimit.tick();
                    timerLimit.waitUntilNextStep();
                    timerLimit.dispatchAction([](double dt) {});
                }
                mark(Core::FramePhase::Pacing);

                if (telemetry) [[unlikely]] {
                    telemetry->endFrame(timer.sinceStart(), info.frameIndex);
                    reportTelemetry(*telemetry);
                }
            }

            if (telemetry && !settings.telemetryCsv.empty()) writeTelemetryCsv(*telemetry);
        }

        // kolik snimku si telemetrie pamatuje pro CSV (~75 s pri 200 FPS, ~480 kB)
        static constexpr size_t kTelemetryHistoryFrames = 15000;

        // zaseky a souhrn okna do Core::Log (render vlakno, bez cekani)
        static void reportTelemetry(Core::FrameTelemetry& t) noexcept
        {
            Core::FrameRecord spike;
            while (t.takeSpike(spike)) {
                Core::Log::warning("telemetrie: zasek snimku %u %.1f ms | streaming %.1f | zmena velikosti %.1f | krok %.1f | present %.1f | titulek %.1f | takt %.1f | jinde %.1f",
                    static_cast<unsigned>(spike.frame), spike.totalMs,
                    spike.phaseMs[0], spike.phaseMs[1], spike.phaseMs[2], spike.phaseMs[3], spike.phaseMs[4], spike.phaseMs[5],
                    spike.otherMs());
            }
            Core::FrameSummary s;
            if (t.takeSummary(s)) {
                Core::Log::info("telemetrie: %u sn., snimek %.2f/%.1f ms | stream %.2f/%.1f | velikost %.2f/%.1f | krok %.2f/%.1f | present %.2f/%.1f | titulek %.2f/%.1f | takt %.2f/%.1f | jinde %.2f/%.1f | zaseky %u (nehl. %u)",
                    static_cast<unsigned>(s.frames), s.avgTotalMs, s.maxTotalMs,
                    s.avgPhaseMs[0], s.maxPhaseMs[0], s.avgPhaseMs[1], s.maxPhaseMs[1], s.avgPhaseMs[2], s.maxPhaseMs[2],
                    s.avgPhaseMs[3], s.maxPhaseMs[3], s.avgPhaseMs[4], s.maxPhaseMs[4], s.avgPhaseMs[5], s.maxPhaseMs[5],
                    s.avgOtherMs, s.maxOtherMs,
                    static_cast<unsigned>(s.spikes), static_cast<unsigned>(s.spikesNotReported));
            }
        }

        // historie snimku do CSV na konci behu (render vlakno, smycka uz stoji);
        // selhani zapisu je chyba prostredi za behu: nahlasi se, beh konci normalne
        void writeTelemetryCsv(const Core::FrameTelemetry& t) const noexcept
        {
            try {
                std::ofstream out(settings.telemetryCsv, std::ios::binary);
                if (!out) {
                    Core::Log::warning("telemetrie: soubor %s nejde otevrit - CSV se nezapise", settings.telemetryCsv.c_str());
                    return;
                }
                Core::FrameTelemetry::writeCsv(out, t.historyFramesRecorded());
                out.close();
                if (out.fail()) {
                    Core::Log::warning("telemetrie: zapis do %s selhal (plny disk?) - CSV muze byt neuplne", settings.telemetryCsv.c_str());
                    return;
                }
                Core::Log::info("telemetrie: %zu snimku zapsano do %s%s", t.historyFramesRecorded().size(), settings.telemetryCsv.c_str(),
                                t.droppedHistoryFrames() ? " (dalsi se nevesly)" : "");
            }
            catch (const std::exception& e) {
                Core::Log::warning("telemetrie: zapis CSV selhal: %s", e.what());
            }
        }

    };

};
