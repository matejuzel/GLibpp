#pragma once

#include "FramePipeline.h"
#include "FrameMeasurement.h"
#include "FrameStats.h"
#include "Presenter.h"
#include "Screenshot.h"
#include "Telemetry.h"
#include "TextureStreaming.h"
#include "MeshStreaming.h"
#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>

#include "AtomicMailbox.h"
#include "ZeroAllocTripleBuffer.h"
#include "Log.h"
#include "RunState.h"
#include "Sleeper.h"
#include "TimeManager.h"

namespace GLibpp::Render
{

    // pozadavek na resize z vlakna okna (WM_SIZE); do render vlakna
    // cestuje pres Core::AtomicMailbox - oba rozmery se prenaseji nedelitelne
    // jednim atomikem a novejsi pozadavek prepise starsi (posledni vyhrava).
    // Minimalizace (0x0) se pakuje na nulu = prazdna schranka; to nevadi,
    // resize(0,0) se stejne ignoruje.
    struct ResizeRequest
    {
        uint32_t width = 0;
        uint32_t height = 0;
    };

    // Rychlost kresleni za posledni sekundu, stejna cisla jako v titulku; 0 = jeste nezmerena.
    struct FrameRates
    {
        double fps = 0.0;
        double low1 = 0.0;    // 1% Low
        double low01 = 0.0;   // 0.1% Low

        // posledni snimek te sekundy
        size_t drawCommands = 0;
        bool trianglesCounted = false;   // RenderSettings::triangleStats
        FrameStats triangles;
    };

    // Zadost o mereni useku (Core::FrameMeasurement); id 0 = zadna.
    struct MeasureRequest
    {
        uint32_t id = 0;
        uint32_t milliseconds = 0;
    };

    // Cim vykreslovaci smycka mluvi s okolim. Patri hostiteli a prezije vymenu
    // backendu za behu: pozadavek, ktery prijde behem ni, vyridi dalsi smycka.
    struct RenderLinks
    {
        // set() z vlakna okna: nova velikost klientske plochy. Smycka si
        // pozadavek vybere na zacatku dalsiho snimku, posledni vyhrava.
        Core::AtomicMailbox<ResizeRequest> resizeRequest;

        // Ulozeni snimku (Funkce-48): kdokoli nastavi true, smycka dalsi snimek
        // precte z backendu a preda ho saveScreenshot. Ta bezi na render
        // vlakne, nesmi cekat na disk ani vyhodit; prazdna = nic se necte.
        std::atomic<bool> screenshotRequest{ false };
        std::function<void(Screenshot&&)> saveScreenshot;

        // Rozdeleny pohled (SplitView.h, Funkce-49): plati od dalsiho snimku.
        // Zapisuje okno (F8) i logika (konzole), plati posledni zapis.
        std::atomic<bool> splitView{ false };

        // Pocet snimku vlevo nahore v obraze: plati od dalsiho snimku, zapisuje
        // konzole (logika). Pismo se nastavi pred startem vlakna vykreslovani;
        // nullptr = pocitadlo nejde zapnout.
        std::atomic<bool> fpsCounter{ false };
        const Assets::Font* fpsFont = nullptr;

        // Konzole pres obraz; nastavi se pred startem vlakna vykreslovani a pak se nemeni.
        ConsoleSource console;

        // Kam smycka jednou za sekundu posle titulek (UTF-8, text plati jen po
        // dobu volani); prazdne = nikam. Vola se z render vlakna, takze nesmi
        // cekat ani hodit vyjimku. Nastavuje se pred startem smycky.
        std::function<void(const char*)> postTitle;

        // Jednou za sekundu; zapisuje smycka, cte vlakno logiky. Mezi dvema
        // smyckami (vymena vykreslovani) ho smi zapsat vlakno logiky.
        Core::ZeroAllocTripleBuffer<FrameRates> frameRates;

        // Mereni useku: pozadavek dava vlakno logiky, smycka ho vybere na zacatku
        // snimku a po jeho uplynuti zapise vysledek se stejnym id. Novy
        // pozadavek rozpracovane mereni zahodi, konec smycky take.
        Core::AtomicMailbox<MeasureRequest> measureRequest;
        Core::ZeroAllocTripleBuffer<Core::FrameMeasurementResult> measured;
    };

    // Co vykreslovaci smycka sdili s vlakny, ktera ji ridi. Vlastni to ten, kdo
    // smycku spousti, a musi to prezit Renderer i jeho vlakno -
    // Renderer sam vznika a zanika na render vlakne, takze na nej jine vlakno
    // sahat nemuze.
    template <typename Backend>
    struct RenderLoopControl
    {
        explicit RenderLoopControl(RenderLinks& links) noexcept : links(links) {}

        // stop() z ridiciho vlakna smycku ukonci (i kdyz jeste nezacala);
        // smycka sama vola jen start() a isRunning()
        Core::RunState running;

        RenderLinks& links;

        // true = smycka sama skoncila, protoze karta prestala odpovidat; kreslit
        // dal jde jen s novym backendem. Pise smycka, cte ridici vlakno.
        std::atomic<bool> deviceLost{ false };

        // streamovane textury (Streaming-12, -13): smycka na zacatku snimku
        // zapoji hotove nahrane textury a provede pusteni (applyResults);
        // nullptr = nic
        TextureStreamer<Backend>* textureStreamer = nullptr;

        // totez pro streamovane site (Streaming-20)
        MeshStreamer<Backend>* meshStreamer = nullptr;
    };

    // kolik streamovanych textur smi smycka zapojit za jeden snimek. Se
    // backendem, ktery nahrava mimo render vlakno (CUDA), je zapojeni
    // levne; bez nej (DIB) je to kopie desitek az stovek MB (0,5 m/px blok
    // ~80 MB), vic naraz by snimek protahlo
    constexpr uint32_t kStreamedUploadsPerFrame = 1;

    // totez pro site; zapojeni je jen presun ukazatele
    constexpr uint32_t kStreamedMeshesPerFrame = 8;

    // Nastaveni vykreslovaci smycky. Plni je aplikace (demo z configu) a
    // Renderer si drzi kopii - zadne citani configu za behu. Nastaveni
    // VZHLEDU sceny (barva pozadi, shadery) sem nepatri: ta zna jen hra a
    // pouzije je pri stavbe draw listu.
    struct RenderSettings
    {
        // Takt snimku urcuji fpsLimit a vsync dohromady:
        //  - vsync a fpsLimit == 0: jeden snimek na kompozici obrazovky
        //    (ceka prezenter), tedy obnovovaci frekvence monitoru;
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

        // O kolik kroku logiky je obraz pozadu za simulaci, 1 az 8 (mimo rozsah
        // krajni hodnota, NaN = vychozi). Mensi = rychlejsi odezva, ale krok logiky, ktery se opozdi, je
        // hned videt jako zaskub; vetsi = klid i pri opozdenych krocich, cena je
        // zpozdeni (2 kroky pri 60 Hz = 33 ms) a jeden stav hry v pameti za kazdy krok navic.
        double interpolationDelay = InterpolationDelay::kDefault;

        // 1x/s vypis pocitadel clampu interpolacni alfy (zaseky logiky)
        bool interpClampLog = true;

        // Vyhlazovani hran (MSAA): vzorku na pixel, 1 = bez nej. Umi ho jen
        // backendy na karte (OpenGL, Direct3D 12); vic, nez karta umi, se snizi.
        uint32_t samples = 4;

        // Stiny (DrawList::castShadows): strana mapy v texelech, 0 = vypnute.
        // Rozumne je sude cislo od 1024 (pod 256 se stiny nekresli). Umi je
        // jen OpenGL a Direct3D 12; 4096 zabere na karte 64 MiB.
        uint32_t shadowMapSize = 0;

        // Kolik bodovych svetel (DrawList::addPointLight) smi byt v zaberu
        // naraz, nejvys PointLights::kMax; 0 = zadne. Samotne cislo stoji 48
        // bajtu na svetlo. Cas stoji svetla v zaberu: kazdy osvetleny pixel
        // projde vsechna.
        uint32_t pointLights = 8;

        // Kolik z nich smi vrhat stin, nejvys pointLights. Samotne cislo stoji jen
        // pamet karty (s vychozi stenou 6 MiB na kazde), cas az svetla, ktera stin vrhaji: kazde az sest
        // kresleni okoli za snimek. pointShadowTile = strana jedne steny v texelech
        // (pod PointLights::kMinTileSize se stiny nekresli); mapa pres
        // PointLights::kMaxMapSize (stena 512: vic nez 170 svetel, jedno svetlo: stena pres 5461) je chyba pri startu.
        uint32_t pointShadowLights = 0;
        uint32_t pointShadowTile = 512;

        // Kolikrat se cte mapa kvuli mekkemu stinu (ShadowSettings::lightSize,
        // PointLight::size), zaokrouhli se nahoru na nasobek deviti, 9 az 63.
        // Min = rychlejsi, vic = min zrna v sirokem polostinu. Bez mekkych
        // stinu nic nestoji.
        uint32_t softShadowSamples = 18;

        // Kolik obdelniku 2D kresleni (DrawList::drawRect, drawImage a kazdy
        // znak drawText) se vejde do snimku; zbytek se vynecha a jednou ohlasi.
        // Obdelnik zabere 48 bajtu, cas stoji jen nakreslene; 0 = bez 2D.
        uint32_t overlayQuads = 4096;

        // Kolik commandu DrawList se vejde do snimku hry, ktera nema vlastni
        // drawListCapacity; aspon 1. Zbytek se vynecha a jednou ohlasi (v Debug
        // assert). Kolik jich bylo potreba, se vypise na konci behu. Command
        // zabere asi 200 bajtu; hra s rostoucim stavem ma takovou pamet sestkrat.
        // Plati od startu; logika si ho pamatuje, za behu ho menit nejde.
        size_t drawCommands = DrawList::kDefaultCapacity;

        // Statistika trojuhelniku v titulku okna: vykreslene (po orezu
        // frustumem) / odeslane za posledni snimek pred obnovou titulku
        // (FrameStats.h). Vychozi vypnuto - na CUDA stoji maly kernel na
        // draw a jedno cteni z GPU za snimek, DIB skoro nic.
        bool triangleStats = false;

        // Telemetrie (Core::Telemetry, backlog Telemetrie-1 a -2): 1x za
        // sekundu souhrn useku (prumer a maximum) a kazdy zasek s rozpisem,
        // kde stal (Core::Log) - pro snimky render smycky i pro kroky logiky
        // (Host::run; ten prepinac zapina obe). Zasek snimku = delsi nez
        // telemetrySpikeMs; zasek kroku logiky = delsi nez telemetrySpikeMs,
        // nebo zacal pozdeji po svem logickem case, nez je interpolacni
        // rezerva (interpolationDelay kroku - od te chvile obraz
        // stoji). Vychozi vypnuto - vypnuta stoji jednu podminku na usek.
        // telemetryCsv = soubor, kam se po skonceni smycky zapise kazdy snimek
        // (poslednich ~75 s pri 200 FPS); kroky logiky jdou vedle do souboru
        // s priponou "-logika" (poslednich ~250 s). Cesta v UTF-8 (Utf8Path.h),
        // prazdne = bez souboru.
        // Kdyz smycku ukonci vyjimka, CSV teto smycky se nezapise (CSV logiky
        // se zapise i po vyjimce z vykreslovani, ne po vyjimce z logiky).
        // Po vymene backendu za behu v nem zustanou jen snimky toho posledniho.
        bool telemetry = false;
        double telemetrySpikeMs = 25.0;
        std::string telemetryCsv;

        // Slozka (UTF-8), kam CSV prijdou, kdyz telemetryCsv chybi; jmeno se slozi
        // z casu, aplikace a backendu (u kroku logiky bez nej), takze se nic neprepise. Prazdna = zadny soubor.
        // Vyplni ji hostitel, kdyz telemetrii zapne konzole.
        std::string telemetryFolder;
    };

    // Co o behu vi jen hostitel a smycka to potrebuje do titulku okna a do jmena CSV.
    struct RunNames
    {
        std::string appName;             // Host::Settings::title; prazdne = jen statistiky
        bool backendAutomatic = false;   // backend vybral Auto: titulek ukaze "[<backend> · auto]"
    };

    // Co vykreslovaci smycka jednou za sekundu pise do titulku okna.
    struct FrameTitleInput
    {
        std::string_view appName;    // jmeno aplikace; prazdne = bez nej
        std::string_view backendName; // backend, ktery opravdu bezi (vcetne "· auto" a prezenteru)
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
    struct FrameTitleText
    {
        char text[256] = {};
    };

    inline FrameTitleText frameTitle(const FrameTitleInput& in) noexcept
    {
        FrameTitleText t;
        std::snprintf(t.text, sizeof(t.text), "%.*s%s[%.*s] FPS: %.0f ||| 1%% Low: %.0f ||| 0.1%% Low: %.0f ||| Min/Max: %.0f/%.0f%s%.*s [Frame: %ld]",
            static_cast<int>(in.appName.size()), in.appName.data(), in.appName.empty() ? "" : " \u00b7 ",
            static_cast<int>(in.backendName.size()), in.backendName.data(),
            in.fps, in.low1, in.low01, in.minFps, in.maxFps,
            in.extra.empty() ? "" : " ||| ", static_cast<int>(in.extra.size()), in.extra.data(), in.frameIndex);
        return t;
    }

    // Kolik kompozic obrazovky pripada na jeden snimek, kdyz je zapnuty
    // vsync i strop (viz RenderSettings). Neznama obnovovaci frekvence
    // (refreshHz <= 0) nebo vypnuty strop davaji 1.
    inline uint32_t compositionsPerFrame(double refreshHz, double fpsLimit) noexcept
    {
        if (refreshHz <= 0.0 || fpsLimit <= 0.0)
        {
            return 1;
        }
        const double n = refreshHz / fpsLimit + 0.5;
        return n < 1.0 ? 1u : static_cast<uint32_t>(n);
    }

    // Text statistiky trojuhelniku do titulku okna:
    // "Tri: <vykreslene> / <odeslane>", cisla po tisicich oddelena mezerou
    // (napr. "Tri: 23 410 / 165 628"). Bez alokace (render vlakno, Chyba-22),
    // bez okna a hodin, testovane; vejde se i UINT64_MAX.
    struct TriangleStatsText
    {
        char text[64] = {};
    };

    inline TriangleStatsText triangleStatsText(const FrameStats& stats) noexcept
    {
        auto grouped = [](uint64_t value, char* out, size_t cap)
        {
            char digits[24];
            const int n = std::snprintf(digits, sizeof(digits), "%llu", static_cast<unsigned long long>(value));
            size_t o = 0;
            for (int i = 0; i < n && o + 1 < cap; ++i)
            {
                if (i > 0 && (n - i) % 3 == 0 && o + 1 < cap)
                {
                    out[o++] = ' ';
                }
                if (o + 1 < cap)
                {
                    out[o++] = digits[i];
                }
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

    // Vykreslovaci smycka nad backendem (typ Backend) pro hru Game; hotove obrazy
    // ukazuje Presenter (FramePresenter) a na strop FPS ceka Sleeper (Core::Sleeper).
    //
    // O okne ani o obrazovce nevi: rozmer dostane pri vzniku a pak zpravou
    // (resizeRequest), obraz preda prezenteru, ktery za ni i ceka na obrazovku,
    // a titulek funkci postTitle. Bezi tedy i bez okna
    // (test_renderer.cpp).
    //
    // O obsahu sceny nevi nic: stav sveta, jeho interpolaci, stavbu draw
    // listu i jeho kapacitu dodava typ Game (pozadavky viz DrawListSource).
    // Samotny snimek (prijem stavu od logiky, interpolace v case, stavba a
    // prehrani draw listu, targety okna) je krok FramePipeline::step. Renderer
    // k nemu pridava to, co krok zamerne nema: backend, hodiny, prevzeti
    // pozadavku na zmenu velikosti z vlakna okna, poslani obrazu na
    // obrazovku, cekani na obrazovku, titulek okna a vypisy.
    //
    // Vlakna: cely Renderer zije na RENDER vlakne - konstruktor (vznik
    // backendu a targetu), runLoop i destruktor (zanik backendu). Ostatni
    // vlakna s nim mluvi jen pres RenderLoopControl. Backend tak ma jedine
    // vlakno, coz potrebuje backend s kontextem vazanym na vlakno (OpenGL).
    template <typename Backend, typename Game, typename Presenter, typename Sleeper>
        requires DrawListSource<Game> && FramePresenter<Presenter> && Core::Sleeper<Sleeper>
    class Renderer
    {

    private:

        using Pipeline = FramePipeline<Backend, Game>;
        using SnapshotBuffer = typename Pipeline::SnapshotBuffer;

        // poradi clenu je poradi vzniku: pipeline si drzi odkaz na backend
        Backend backend;
        Pipeline pipeline;
        Presenter presenter;

        // stav behu a pozadavek na zmenu velikosti - vlastni je ten, kdo smycku ridi
        RenderLoopControl<Backend>& control;

        float logicHz;

        // nastaveni z configu (viz RenderSettings) - kopie, cte se jen odsud
        RenderSettings settings;
        RunNames names;

    public:

        // Vola se na render vlakne. width a height jsou pocatecni rozmer obrazu
        // (klientska plocha okna). game, resources, logicStateBuffered i control
        // musi Renderer prezit.
        // Kdyz se nepodari vytvorit backend, targety okna nebo alokovat
        // draw list s kapacitou, kterou rekla hra, vyhodi vyjimku. Vyjimka:
        // CUDA target, kteremu nevyjde alokace na GPU, vznikne rozbity a
        // vyjimku nehodi (backlog Chyba-14).
        Renderer(Presenter framePresenter, uint32_t width, uint32_t height, Assets::ResourceManager& resources, const Game& game,
                 SnapshotBuffer& logicStateBuffered, float logicHz,
                 const RenderSettings& settings, RenderLoopControl<Backend>& control, RunNames names = {})
            : pipeline(backend, resources, game, logicStateBuffered, logicHz, width, height, settings.samples, settings.shadowMapSize, settings.pointLights, settings.pointShadowLights,
                       settings.pointShadowTile, settings.softShadowSamples, settings.interpolationDelay, settings.overlayQuads,
                       settings.drawCommands)
            , presenter(std::move(framePresenter))
            , control(control)
            , logicHz(logicHz)
            , settings(settings)
            , names(std::move(names))
        {
            backend.frameStatsEnable(settings.triangleStats);
            if (control.links.console.views)
            {
                pipeline.showConsole(control.links.console);
            }
            if (control.links.fpsFont)
            {
                pipeline.enableFpsCounter(*control.links.fpsFont);
            }
            const FrameInfo targets = pipeline.frameInfo();
            Core::Log::debug("vykreslovani: barevny target %u, hloubkovy target %u",
                             static_cast<unsigned>(targets.framebuffer.index), static_cast<unsigned>(targets.depthbuffer.index));
        }

        // Cim se kresli a co z efektu je videt; po vzniku se nemeni.
        RenderingInfo renderingInfo() const
        {
            return RenderingInfo{
                .backend = Backend::kBackendName,
                .features = pipeline.frameInfo().features,
            };
        }

        // Zmrazi uloziste assetu a nahraje je do backendu
        // (FramePipeline::uploadResources). Vola se prave jednou, na render
        // vlakne, pred runLoop; od te chvile do uloziste nikdo nezapisuje.
        void uploadResources()
        {
            pipeline.uploadResources();
        }

        // Telo render vlakna: kresli, dokud ridici vlakno nezavola
        // control.running.stop() nebo dokud se neztrati karta (control.deviceLost). Predpoklad: uploadResources uz probehlo.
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

            double lastFps = 0.0;   // za posledni celou sekundu, stejne cislo jako v titulku

            Core::FrameMeasurement measurement;

            // jmeno backendu do titulku; vybrany automaticky = s poznamkou,
            // za nim prezenter, ma-li jmeno ("CUDA, auto, D3D11" s teckami)
            constexpr std::string_view presenterLabel = presenterName<Presenter>();
            const std::string backendLabel = std::string(Backend::kBackendName)
                + (names.backendAutomatic ? " \u00b7 auto" : "")
                + (presenterLabel.empty() ? std::string() : " \u00b7 " + std::string(presenterLabel));

            Sleeper sleeper;
            Core::TimeManager timer(logicHz, true);
            Core::TimeManager timer1Hz(1.0); // pro výpočet FPS každou sekundu
            Core::TimeManager timerSyncV(logicHz); // fallback pacing, jen kdyz prezenter na obrazovku cekat neumi

            // strop snimkove frekvence (jen kdyz je zapnuty)
            const bool limited = settings.fpsLimit > 0.0;
            Core::TimeManager timerLimit(limited ? settings.fpsLimit : 60.0);
            // vsync + strop: snimek na kazdou N-tou kompozici. Frekvence se cte
            // jednou pri startu smycky.
            const uint32_t syncEvery = compositionsPerFrame(presenter.refreshHz(), settings.fpsLimit);

            // telemetrie snimku (jen zapnuta): meznik useku = cas z timeru
            std::optional<Core::FrameTelemetry> telemetry;
            if (settings.telemetry)
            {
                Core::FrameTelemetry::Config tc;
                tc.spikeMs = settings.telemetrySpikeMs;
                tc.historyFrames = writesTelemetryCsv() ? kTelemetryHistoryFrames : 0;
                telemetry.emplace(tc);
            }
            auto mark = [&](Core::FramePhase phase)
            {
                if (telemetry) [[unlikely]]
                {
                    telemetry->endPhase(phase, timer.sinceStart());
                }
            };

            control.running.start();

            while (control.running.isRunning())
            {
                if (telemetry) [[unlikely]]
                {
                    telemetry->beginFrame(timer.sinceStart());
                }

                // streamovane textury: obsah mist se meni jen tady, mezi
                // snimky (predchozi snimek muze na GPU jeste bezet - backend
                // uvolnuje razene streamem) - kontrakt GuardedBackend::textureStream
                if (control.textureStreamer)
                {
                    control.textureStreamer->applyResults(backend, kStreamedUploadsPerFrame);
                }
                if (control.meshStreamer)
                {
                    control.meshStreamer->applyResults(backend, kStreamedMeshesPerFrame);
                }
                mark(Core::FramePhase::Streaming);

                if (ResizeRequest rq; control.links.resizeRequest.consume(rq) && pipeline.needsResize(rq.width, rq.height))
                {
                    // nejvys jednou za snimek, i kdyz se okraj okna tahne;
                    // selhani nahlasi backend sam (GuardedBackend::targetResize).
                    // Rozpracovany snimek by zmena rozmeru zahodila - ukaze se
                    // jeste ve stare velikosti (GuardedBackend::pendingFrame)
                    presenter.show(backend.pendingFrame());
                    if (pipeline.resize(rq.width, rq.height))
                    {
                        Core::Log::debug("okno: nova velikost %u x %u", static_cast<unsigned>(rq.width), static_cast<unsigned>(rq.height));
                    }
                }

                mark(Core::FramePhase::Resize);

                timer.tickAndFlush();

                if (measurement.isRunning() && measurement.add(timer.sinceStart())) [[unlikely]]
                {
                    control.links.measured.get_write_buffer() = measurement.result();
                    control.links.measured.publish();
                }
                if (MeasureRequest wanted; control.links.measureRequest.consume(wanted)) [[unlikely]]
                {
                    measurement.start(wanted.id, wanted.milliseconds / 1000.0, timer.sinceStart());
                }

                // snimek pro tento okamzik; hodiny maji spolecny pocatek s hodinami logiky
                const bool shoot = control.links.screenshotRequest.load(std::memory_order_relaxed)
                    && control.links.screenshotRequest.exchange(false) && control.links.saveScreenshot;
                pipeline.setShownFps(control.links.fpsCounter.load(std::memory_order_relaxed) ? lastFps : 0.0);
                const FrameStepInfo info = pipeline.step(timer.sinceStart(), shoot, control.links.splitView.load(std::memory_order_relaxed));
                mark(Core::FramePhase::Step);

                const PresentImage picture = backend.finishFrame(pipeline.frameInfo().framebuffer);
                if (backend.deviceLost()) [[unlikely]]
                {
                    if (shoot)
                    {
                        control.links.screenshotRequest = true;   // ulozi ho pristi smycka
                    }
                    control.deviceLost = true;
                    break;
                }
                if (shoot) [[unlikely]]
                {
                    // az po zobrazeni nejde: prezenter smi se snimkem na karte jeste pracovat
                    control.links.saveScreenshot(pipeline.screenshot());
                }
                presenter.show(picture);

                // statistika snimku je kompletni az po finishFrame (CUDA)
                if (settings.triangleStats)
                {
                    lastFrameStats = backend.frameStatsTake();
                }
                mark(Core::FramePhase::Present);

                // logujeme jen skutecne zaseky logiky (chybejici stav > pul ticku);
                // drobne pretece alfy se tise orizne
                if (info.alphaRaw >= 1.5)
                {
                    ++stalls;
                    if (info.alphaRaw > worstStall)
                    {
                        worstStall = info.alphaRaw;
                    }
                }
                if (info.alphaRaw > 1.0)
                {
                    ++interpClampHi;
                }
                else if (info.alphaRaw < 0.0)
                {
                    ++interpClampLo;
                }

                timer1Hz.tickAndDispatchAction([&](double)
                {
                    const TriangleStatsText extra = settings.triangleStats ? triangleStatsText(lastFrameStats) : TriangleStatsText{};
                    FrameTitleInput title;
                    title.appName = names.appName;
                    title.backendName = backendLabel;
                    title.fps = timer.getFps();
                    lastFps = title.fps;
                    title.low1 = timer.getLow1Percent();
                    title.low01 = timer.getLowPoint1Percent();
                    title.minFps = timer.getMaxFrameTimeFps();
                    title.maxFps = timer.getMinFrameTimeFps();
                    title.extra = extra.text;
                    title.frameIndex = info.frameIndex;
                    control.links.frameRates.get_write_buffer() = {
                        .fps = title.fps,
                        .low1 = title.low1,
                        .low01 = title.low01,
                        .drawCommands = info.drawCommands,
                        .trianglesCounted = settings.triangleStats,
                        .triangles = lastFrameStats,
                    };
                    control.links.frameRates.publish();
                    if (control.links.postTitle)
                    {
                        control.links.postTitle(frameTitle(title).text);
                    }
                    if (stalls)
                    {
                        Core::Log::warning("Zaskub: %u snimku za posledni sekundu, nejvic t = %.3f",
                                           static_cast<unsigned>(stalls), worstStall);
                        stalls = 0;
                        worstStall = 0.0;
                    }
                    if (interpClampHi || interpClampLo)
                    {
                        if (settings.interpClampLog)
                        {
                            Core::Log::info("Interp clamp/s: t>1: %u | t<0: %u",
                                            static_cast<unsigned>(interpClampHi), static_cast<unsigned>(interpClampLo));
                        }
                        interpClampHi = 0;
                        interpClampLo = 0;
                    }
                });
                mark(Core::FramePhase::Title);

                // Takt snimku (viz RenderSettings).
                //
                // Synchronizace s obrazovkou: prezenter blokuje do dalsi kompozice (vblank),
                // takze snimky jdou na obrazovku v pravidelnem rytmu refresh rate monitoru.
                // Se stropem se ceka na syncEvery kompozic, takze kazdy snimek je
                // na obrazovce stejny pocet obnoveni. Plati, dokud se prace na
                // snimku vejde do jedne periody obrazovky; delsi snimek zabere
                // o kompozici vic.
                if (settings.vsync)
                {
                    if (!presenter.waitForDisplay(syncEvery))
                    {
                        // fallback, kdyz cekat nejde: pevny pacing na strop, jinak na logicHz
                        Core::TimeManager& fallback = limited ? timerLimit : timerSyncV;
                        fallback.tick();
                        fallback.waitUntilNextStep(sleeper);
                        fallback.dispatchAction([](double) {});
                    }
                }
                // Strop bez vsync: pocka do zacatku dalsiho kroku 1 / fpsLimit
                // (spanek + kratke dotoceni, viz TimeManager::waitUntilNextStep).
                // Zbytek casu se prenasi do dalsiho kroku, takze se chyba nescita
                // a prumer sedi presne.
                else if (limited)
                {
                    timerLimit.tick();
                    timerLimit.waitUntilNextStep(sleeper);
                    timerLimit.dispatchAction([](double) {});
                }
                mark(Core::FramePhase::Pacing);

                if (telemetry) [[unlikely]]
                {
                    telemetry->endFrame(timer.sinceStart(), info.frameIndex);
                    reportTelemetry(*telemetry);
                }
            }

            if (telemetry && writesTelemetryCsv())
            {
                writeTelemetryCsv(*telemetry);
            }
            Core::Log::debug("vykreslovani: nejvetsi snimek mel %zu commandu", pipeline.largestDrawList());
        }

        // kolik snimku si telemetrie pamatuje pro CSV (~75 s pri 200 FPS, ~480 kB)
        static constexpr size_t kTelemetryHistoryFrames = 15000;

        // zaseky a souhrn okna do Core::Log (render vlakno, bez cekani)
        static void reportTelemetry(Core::FrameTelemetry& t) noexcept
        {
            Core::reportTelemetry(t, "telemetrie", "zasek snimku", "snimku");
        }

        bool writesTelemetryCsv() const noexcept
        {
            return !settings.telemetryCsv.empty() || !settings.telemetryFolder.empty();
        }

        // historie snimku do CSV na konci behu (render vlakno, smycka uz stoji)
        void writeTelemetryCsv(const Core::FrameTelemetry& t) const noexcept
        {
            if (settings.telemetryCsv.empty())
            {
                const std::string name = names.appName + (names.appName.empty() ? "" : "-") + Backend::kBackendName;
                Core::writeTelemetryCsvToFolder(t, settings.telemetryFolder, name, "snimky", "telemetrie");
                return;
            }
            Core::writeTelemetryCsvFile(t, settings.telemetryCsv, "telemetrie");
        }

    };

};
