#pragma once

// Hlavicku zarizeni (DeviceDIB.h, DeviceCUDA.h) si vklada aplikace; poradi
// vuci teto hlavicce je libovolne - kazda hlavicka enginu se prelozi sama a
// nenecha po sobe makra min/max (backlog Build-3, kontrola: skill
// glib-check-headers).
#include "Renderer.h"

#include "GameLogic.h"
#include "LogicPipeline.h"
#include "MonitorSelect.h"
#include "OwnedThread.h"

#include "AssetLoader.h"
#include "ControllerDirectInput.h"
#include "ExecutableDirWin32.h"
#include "InputState.h"
#include "Keymap.h"
#include "Log.h"
#include "LogWriter.h"
#include "LogicSnapshot.h"
#include "ResourceManager.h"
#include "RunState.h"
#include "TimeManager.h"
#include "WindowWin32.h"
#include "PresenterGDI.h"
#include "ImageLoaderWin32.h"
#include "TextureStreaming.h"

#include <cstdint>
#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <atomic>
#include <chrono>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace GLibpp::Host {

    // Nastaveni behu: okno a casovani. Aplikace ho vyplni (demo z glibpp.ini)
    // a preda Host::run; hostitel si z nej cte jen pri startu.
    struct Settings {
        // klientska plocha okna v pixelech
        uint32_t width = 800;
        uint32_t height = 600;

        // Jmeno aplikace v titulku okna: pri startu samotne, pak jako zacatek
        // radku se statistikami, ktery vykreslovaci smycka pise jednou za
        // sekundu (Render::frameTitle). Prazdne = vychozi text okna, pak jen
        // statistiky.
        std::string title;

        // na ktere obrazovce okno vznikne - zapis viz Host::selectMonitor
        std::string monitor = "smallest";

        bool fullscreen = false;   // okno bez ramu pres celou obrazovku, bez kurzoru
        // okno se po vzniku maximalizuje (s ramem a listou); s fullscreen
        // nema smysl - kombinace se nezkousela
        bool maximized = false;
        // kurzor nad oknem skryty po celou dobu behu (fullscreen ho skryva
        // sam); rozhlizeni mysi (mouseLook) si kurzor ridi samo
        bool hideCursor = false;

        // Rozhlizeni mysi (backlog Funkce-14): kliknuti do okna kurzor zamkne
        // a skryje, hra pak cte relativni pohyb mysi (Input::Mouse::motionX/Y,
        // isLocked); ESC nebo prepnuti do jine aplikace ho pusti - ten ESC hra
        // nedostane, az dalsi. Pravidla podrobne u WindowWin32::enableMouseLook.
        bool mouseLook = false;

        // frekvence pevneho kroku logiky
        float logicHz = 60.0f;

        // nastaveni vykreslovaci smycky (vsync, vypisy)
        Render::RenderSettings render;

        // Hra cte herni volant (Input::RacingWheel, LogicStep::input.wheel).
        // Jen tehdy hostitel spusti vlakno ovladace, ktere zarizeni hleda a
        // cte; bez nej je volant trvale neaktivni.
        bool racingWheel = false;

        // Vypis pro prvni zapojeni volantu: nalezena zarizeni, osy a jejich
        // rozsahy, kazda zmena tlacitka a pohyb osy (Core::Log, uroven info).
        // Podle nej se opravuji profily (Input/Controller/WheelProfiles.h).
        bool racingWheelLog = false;
    };

    namespace detail {

        // kolik kroku logiky si telemetrie pamatuje pro CSV (~250 s pri 60 Hz, ~150 kB)
        inline constexpr size_t kLogicTelemetryHistorySteps = 15000;

        // Pracovni vlakno streamovani textur (Render::TextureStreamer::workOne):
        // cte a dekoduje soubory a stavi filtracni urovne, takze logika ani
        // vykreslovani na disk necekaji. Nizka priorita. Vlakno vznikne s
        // objektem a v destruktoru se zastavi a pripoji - i kdyz Host::run
        // opousti vyjimka. Spi, kdyz neni prace; workOne nikdy nevyhodi.
        template <typename Device>
        class TextureStreamingWorker {
        public:
            explicit TextureStreamingWorker(Render::TextureStreamer<Device>& streaming)
                : streaming(streaming)
                , thread([this]() {
                      SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
                      while (!stopRequested.load(std::memory_order_acquire)) {
                          if (!this->streaming.workOne())
                              this->streaming.waitForWork(std::chrono::milliseconds(50));
                      }
                  })
            {
            }

            ~TextureStreamingWorker()
            {
                stopRequested.store(true, std::memory_order_release);
                streaming.wake();
                thread.join();
            }

            TextureStreamingWorker(const TextureStreamingWorker&) = delete;
            TextureStreamingWorker& operator=(const TextureStreamingWorker&) = delete;

        private:
            Render::TextureStreamer<Device>& streaming;
            std::atomic<bool> stopRequested{ false };
            std::thread thread;   // posledni clen: vznika az po ostatnich
        };

        // priorita volajiciho vlakna; neuspech se nehlasi, program bezi dal
        inline void setCurrentThreadPriority(int priority) noexcept
        {
            SetThreadPriority(GetCurrentThread(), priority);
        }

        // Udalost Windows: jedno vlakno ji nastavi, jine na ni ceka - a umi
        // na ni cekat zaroven se zpravami okna (waitForSignalOrMessages).
        // Jednou nastavena uz zustava.
        class Signal {
            HANDLE handle;

        public:
            Signal() : handle(CreateEventW(nullptr, TRUE, FALSE, nullptr))
            {
                if (!handle) throw std::runtime_error("Failed to create event");
            }
            ~Signal() { CloseHandle(handle); }

            Signal(const Signal&) = delete;
            Signal& operator=(const Signal&) = delete;

            // z libovolneho vlakna
            void set() noexcept { SetEvent(handle); }

            // Uspi volajici vlakno, dokud nekdo nezavola set() nebo dokud ma
            // vlakno ve fronte nejakou zpravu (i takovou, o ktere uz vi -
            // MWMO_INPUTAVAILABLE). Vraci true, kdyz se uz na zpravy cekat
            // nema: udalost je nastavena, nebo cekani selhalo (pak by se
            // jinak tocilo naprazdno a konec by se nikdy nepoznal).
            bool waitForSignalOrMessages() const noexcept
            {
                const DWORD result = MsgWaitForMultipleObjectsEx(1, &handle, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                return result == WAIT_OBJECT_0 || result == WAIT_FAILED;
            }
        };
    }

    // Spusti hru: vytvori okno, necha hru pripravit assety a pocatecni stav,
    // rozbehne vykreslovani a pak hru krokuje pevnym krokem, dokud neskonci.
    // Vraci se az po ukonceni; do te doby blokuje.
    //
    // Co dodava hra, rikaji koncepty Host::GameLogic (setup, update) a
    // Render::DrawListSource (stav, interpolace, stavba draw listu). O oknu,
    // vlaknech, hodinach a predavani stavu mezi vlakny hra nevi nic.
    //
    // Vlakna hry jsou tri, se settings.racingWheel ctyri; k nim po celou dobu
    // volani patri vlakno vypisu hlaseni (Core::LogWriter, nizka priorita):
    //  - VOLAJICI vlakno (hlavni) vlastni okno: vytvori ho, pumpuje jeho
    //    zpravy a nakonec ho zrusi. Nic jineho nedela, takze okno reaguje, i
    //    kdyz logika nebo vykreslovani nestihaji.
    //  - vlakno LOGIKY: Game::setup a pak Game::update pevnym krokem
    //    settings.logicHz. Priorita THREAD_PRIORITY_HIGHEST. Na zpravach okna
    //    nezavisi - bezi dal, i kdyz uzivatel okno tahne nebo meni jeho
    //    velikost (Windows v tu chvili drzi vlakno okna ve vlastni smycce).
    //  - RENDER vlakno vlastni zarizeni Device od vzniku po zanik: vytvori ho
    //    i s targety okna, nahraje do nej assety, kresli tak rychle, jak staci
    //    (Renderer::runLoop, takt dava obrazovka; vola Game::buildDrawList), a
    //    na konci ho zrusi. Priorita THREAD_PRIORITY_ABOVE_NORMAL.
    //  - vlakno OVLADACE (jen se settings.racingWheel) vlastni DirectInput a
    //    herni volant od vzniku po zanik: hleda zarizeni (i pri pripojeni za
    //    behu), cte ho a predava logice. Priorita THREAD_PRIORITY_ABOVE_NORMAL.
    //    Jeho selhani program neukonci - hra jede bez volantu.
    //  - vlakno VYPISU hlaseni (Core::LogWriter) vypisuje, co ostatni vlakna
    //    nahlasi pres Core::Log; samo nic nehlasi a nikdo na nej neceka.
    //    Priorita THREAD_PRIORITY_BELOW_NORMAL.
    //  Vlakno logiky spousti a zastavuje render vlakno, hlavni vlakno spousti
    //  vlakno logiky a vlakno ovladace (Host::OwnedThread).
    //
    //  Co mezi vlakny tece:
    //   - okno -> logika: stav klaves a mysi (Input::Keyboard, Input::Mouse) a
    //     zadost o konec pri zavreni okna;
    //   - ovladac -> logika: stav volantu jednim snimkem (Input::RacingWheel);
    //   - okno -> ovladac: popredi okna a zmena zarizeni v systemu
    //     (Platform::ControllerControl);
    //   - okno -> vykreslovani: pozadavek na zmenu velikosti;
    //   - logika -> vykreslovani: publikovany stav sveta
    //     (Render::LogicSnapshotBuffer) a zadost o zastaveni;
    //   - vykreslovani -> okno: obraz a zpravou text titulku;
    //   - logika -> okno: precte si jeho velikost pro Game::setup a na konci
    //     ho zadosti (bez cekani) schova.
    //  Logika a vykreslovani k tomu sdileji objekt hry (update a buildDrawList
    //  bezi soubezne, oboji ho jen cte) a uloziste assetu (pred startem
    //  vykreslovani do nej zapisuje logika, potom ho cte jen vykreslovani).
    //
    // Poradi startu: okno -> start vlakna logiky: Game::setup -> prvni stav
    // publikovan s casem 0 -> start render vlakna: zarizeni a targety,
    // zmrazeni uloziste assetu a jejich nahrani do zarizeni -> logika pocka,
    // az je tohle hotove -> smycka pevneho kroku. Hodiny logiky se spousti
    // az tady, takze priprava assetu, vznik zarizeni ani nahrani assetu se
    // do casu hry nepocitaji. Hlavni vlakno po celou dobu pumpuje zpravy.
    //
    // Konec: zavreni okna, nebo hra v kroku zavola LogicStep::requestQuit.
    // Smycka logiky dobehne, okno se schova, vykreslovani se zastavi a pocka
    // se na jeho vlakno (to pred koncem zrusi zarizeni), vlakno logiky skonci
    // a hlavni vlakno zrusi uloziste assetu a okno. Zavreni okna ho samo
    // nezrusi - okno existuje, dokud do nej render vlakno muze kreslit. Kdyz
    // uzivatel v tu chvili okno tahne, ukonceni se dokonci, az ho pusti.
    // Zavreni behem pripravy (Game::setup, vznik zarizeni) se projevi az po
    // ni. Zname omezeni: kdyz se logika nebo vykreslovani zasekne, okno po
    // zavreni zustane otevrene a program neskonci (backlog Stabilita-8).
    //
    // Chyby (std::exception i cokoli jineho): kdyz se nepodari vytvorit okno
    // (vyjimka rekne, ktere volani Windows selhalo) nebo zarizeni, kdyz
    // vyhodi Game::setup nebo Game::update, nebo kdyz vyhodi vykreslovani
    // na svem vlakne (napr. Game::buildDrawList), beh se
    // ukonci stejnym poradim jako vyse a vyjimka se vyhodi znovu na volajicim
    // vlakne. Selze-li logika i vykreslovani zaroven, preda se vyjimka logiky
    // a ta z vykreslovani se jen nahlasi (Core::Log).
    //
    // Hlaseni enginu (Core::Log) vypisuje po celou dobu volani vlakno
    // Core::LogWriter; pred navratem - i vyjimkou - vypise vse, co do te doby
    // prislo. Navrat tak ceka i na konzoli: dokud je v okne konzole oznaceny
    // text (vypis do ni stoji), run se nevrati.
    // Target okna, ktery pri startu nevznikne, jde stejnou cestou (vyjimka
    // z vykreslovani). Nepovedena zmena velikosti okna za behu nic nezastavi:
    // zarizeni ji nahlasi a kresli se dal v puvodni velikosti (Chyba-3). U CUDA
    // nepovedena alokace na GPU vyjimku nehodi, target zustane rozbity
    // (Chyba-14).
    //
    // Vstup: klavesy prijima jen okno v popredi; pri ztrate fokusu se
    // vsechny "pusti", stejne jako tlacitka mysi. Mys hlasi polohu v
    // klientske plose okna; pri tazeni s drzenym tlacitkem i mimo okno.
    // Volant je aktivni jen s oknem v popredi (Input::RacingWheel::isActive).
    //
    // game musi prezit volani a po jeho zacatku s nim volajici nesmi hybat.
    // Game::setup, Game::update a Game::publishState bezi na vlakne logiky, ne
    // na volajicim.
    template <typename Device, typename Game>
        requires Render::DrawListSource<Game> && GameLogic<Game>
    void run(Game& game, const Settings& settings)
    {
        using State = typename Game::State;
        using RendererT = Render::Renderer<Device, Game, Platform::PresenterGDI>;

        // Poradi deklaraci je poradi vlastnictvi: co je deklarovano pozdeji,
        // zanika driv. Vlakno logiky (a pres nej render vlakno) saha na
        // vsechno deklarovane pred nim - vsechno to musi prezit jeho join.

        // vypis hlaseni: prvni, aby zanikl posledni a vypsal i hlaseni z uklidu
        Core::LogWriter logWriter;

        Platform::WindowWin32 window(static_cast<int>(settings.width), static_cast<int>(settings.height), settings.maximized);

        // pri selhani vyhodi, ktere volani Windows to bylo (WindowWin32::build)
        window.build(selectMonitor(window.getMonitorInfoList(), settings.monitor));

        if (!settings.title.empty()) window.setTitle(settings.title);

        if (settings.fullscreen)
        {
            window.removeOverlapProperty();
            window.resizeWindowToFillScreen();
            window.hideCursor();
        }
        else if (settings.hideCursor)
        {
            // ve fullscreenu uz kurzor skryl blok vyse
            window.hideCursor();
        }

        Assets::ResourceManager resources;

        // streamovane textury (Streaming-12): hra rika load / release v kroku
        // logiky, pracovni vlakno nacita, render vlakno nahrava mezi snimky.
        // Pracovni vlakno zanikne (a pripoji se) pred streamingem i ulozistem.
        Render::TextureStreaming textureStreaming(resources,
            [](const std::string& path) { return Platform::ImageLoaderWin32::Load(path); });
        // pracovni a render strana pro toto zarizeni (nahravac zarizeni,
        // Streaming-13); pracovni vlakno zanikne pred nimi
        Render::TextureStreamer<Device> textureStreamer(textureStreaming);
        detail::TextureStreamingWorker<Device> textureStreamingWorker(textureStreamer);

        // stav sveta: logika zapisuje, vykreslovani cte
        Render::LogicSnapshotBuffer<State> states;

        // vstup: klavesy a mys zapisuje vlakno okna, volant vlakno ovladace;
        // cte logika
        Input::InputState input;

        // Smycka logiky a vykreslovani maji kazda svuj stav behu; logika
        // zastavuje vykreslovani, nikdy naopak.
        Core::RunState running;

        // stav behu vykreslovaci smycky a pozadavek na zmenu velikosti:
        // jedine, cim ostatni vlakna do vykreslovani mluvi
        Render::RenderLoopControl<Device> renderControl;
        renderControl.textureStreamer = &textureStreamer;

        // vlakno logiky ji nastavi, kdyz konci - hlavni vlakno na ni ceka
        // spolu se zpravami okna
        detail::Signal logicFinished;

        // Vlakno ovladace se odtud dozvida o popredi okna a o zmenach
        // zarizeni (zapisuji callbacky okna) a o konci.
        Platform::ControllerControl controllerControl;

        // vlakno ovladace ji nastavi, kdyz konci - hlavni vlakno na nej ceka
        // a pritom pumpuje zpravy
        detail::Signal controllerFinished;

        // Callbacky bezi na hlavnim vlakne (to pumpuje zpravy okna); ostatnim
        // vlaknum predavaji jen pres atomicke prostredky a nikdy necekaji.
        // Okno se pri zavreni neschovava hned: schova ho logika, az opravdu
        // konci - zaseknuty program tak nezustane bezet neviditelne.
        window.setOnCloseCallback([&running]() {
            running.stop();
        });

        window.setKeyCallback([&input](Input::KeyMap key, bool pressed) {
            input.keyboard.setKeyState(key, pressed);
        });

        // poloha kurzoru v klientske plose a tlacitka mysi
        window.setMouseButtonCallback([&input](Input::MouseButton button, bool pressed, int x, int y) {
            input.mouse.setPosition(x, y);
            input.mouse.setButtonState(button, pressed);
        });

        window.setMouseMoveCallback([&input](int x, int y) {
            input.mouse.setPosition(x, y);
        });

        window.setMouseWheelCallback([&input](int delta) {
            input.mouse.addWheel(delta);
        });

        if (settings.mouseLook)
        {
            window.setMouseMotionCallback([&input](int dx, int dy) {
                input.mouse.addMotion(dx, dy);
            });
            window.setMouseLockCallback([&input](bool locked) {
                input.mouse.setLocked(locked);
            });
            // pri selhani vyhodi (chyba prostredi pri startu)
            window.enableMouseLook();
        }

        // pri ztrate fokusu vsechny klavesy i tlacitka mysi "pustit": jejich
        // uvolneni uz okno nedostane (vstup chodi jen aplikaci v popredi) a
        // hra by je jinak povazovala za stale drzene
        window.setOnFocusLostCallback([&input, &controllerControl]() {
            input.keyboard.releaseAll();
            input.mouse.releaseAll();
            controllerControl.setFocused(false);
        });

        // fokus, ktery okno dostalo uz pri vzniku, callback neohlasil
        controllerControl.setFocused(window.hasFocus());

        window.setOnFocusGainedCallback([&controllerControl]() {
            controllerControl.setFocused(true);
        });

        window.setOnDevicesChangedCallback([&controllerControl]() {
            controllerControl.notifyDevicesChanged();
        });

        // velikost se zmeni na render vlakne, na zacatku dalsiho snimku
        window.setOnResizeCallback([&renderControl](uint32_t width, uint32_t height) {
            renderControl.resizeRequest.set({ width, height });
        });

        renderControl.postTitle = [&window](const char* title) { window.postTitle(title); };

        // Vlakno ovladace: ctecka volantu na nem vznikne, bezi a zanikne.
        // Prednost ma zarizeni, pro ktere engine zna profil. Na jeho
        // pripravenost se neceka - volant se ozve, az ho ctecka najde.
        // Jeho chyba program neukonci: vypise se hned a hra jede dal bez
        // volantu (zanikla ctecka publikuje necitelny snimek).
        std::optional<OwnedThread> controllerThread;
        if (settings.racingWheel)
        {
            controllerThread.emplace(
                [&window, &controllerControl, &input, &settings]()
                {
                    detail::setCurrentThreadPriority(THREAD_PRIORITY_ABOVE_NORMAL);
                    try {
                        return std::make_unique<Platform::ControllerReaderDirectInput>(
                            window.getHwnd(), controllerControl, input.wheel.device(),
                            [](Input::DeviceId id) { return Input::findWheelProfile(id) != nullptr; },
                            settings.racingWheelLog);
                    }
                    catch (const std::exception& error) { Core::Log::error("ovladac nejde spustit: %s", error.what()); throw; }
                    catch (...) { Core::Log::error("ovladac nejde spustit"); throw; }
                },
                [](Platform::ControllerReaderDirectInput& reader)
                {
                    try { reader.run(); }
                    catch (const std::exception& error) { Core::Log::error("ovladac selhal: %s", error.what()); }
                    catch (...) { Core::Log::error("ovladac selhal"); }
                },
                [&controllerControl]() { controllerControl.requestStop(); },
                [&controllerFinished]() noexcept { controllerFinished.set(); });
        }

        // Vlakno logiky: pripravi hru, rozbehne vykreslovani, krokuje a na
        // konci vykreslovani zase uklidi. Hlavni vlakno mezitim jen pumpuje.
        OwnedThread logicThread(
            [&game, &input, &textureStreaming, &states]()
            {
                return std::make_unique<LogicPipeline<Game>>(game, input, textureStreaming, states);
            },
            [&window, &resources, &game, &states, &settings, &renderControl, &running](LogicPipeline<Game>& logic)
            {
                detail::setCurrentThreadPriority(THREAD_PRIORITY_HIGHEST);

                // hra pripravi assety a pocatecni stav; ten je venku driv,
                // nez render vlakno zacne cist
                {
                    // nacitani ze souboru zije jen po dobu setup
                    std::error_code ignored;   // nedostupna pracovni slozka start nezastavi (prazdna cesta), hleda se u exe
                    const std::filesystem::path workingDirectory = std::filesystem::current_path(ignored);
                    Assets::AssetLoader assetLoader(resources,
                        [](const std::string& path) { return Platform::ImageLoaderWin32::Load(path); },
                        Assets::AssetLoader::defaultSearchDirectories(workingDirectory, Platform::executableDirectory()));
                    SetupContext setupContext{ resources, window.getClientWidth(), window.getClientHeight(), assetLoader };
                    logic.start(setupContext);
                }

                // Vykreslovani zije cele na svem vlakne: Renderer (zarizeni,
                // targety) tam vznikne, nahraje si assety, kresli a nakonec
                // zanikne. Sem se vraci jen zprava "pripraveno / selhalo".
                OwnedThread renderThread(
                    [&window, &resources, &game, &states, &settings, &renderControl]()
                    {
                        detail::setCurrentThreadPriority(THREAD_PRIORITY_ABOVE_NORMAL);

                        // Renderer nese historii stavu hry (jejich velikost
                        // urcuje hra) - na haldu, ne na zasobnik vlakna
                        Render::RenderSettings renderSettings = settings.render;
                        renderSettings.appName = settings.title;
                        auto renderer = std::make_unique<RendererT>(Platform::PresenterGDI(window),
                                                                    window.getClientWidth(), window.getClientHeight(),
                                                                    resources, game, states,
                                                                    settings.logicHz, renderSettings, renderControl);
                        renderer->uploadResources();
                        return renderer;
                    },
                    [](RendererT& renderer) { renderer.runLoop(); },
                    [&renderControl]() { renderControl.running.stop(); });

                // pocka, az je vykreslovani pripravene; kdyz se zarizeni
                // nepodarilo vytvorit, vyhodi tu jeho vyjimku. Ceka vlakno
                // logiky - vlakno okna mezitim dal pumpuje zpravy.
                renderThread.waitUntilReady();

                // spolecny pocatek s hodinami vykreslovani
                Core::TimeManager timer(settings.logicHz, true);

                // telemetrie logiky (Telemetrie-2) - zapina ji tentyz prepinac
                // jako telemetrii snimku; zasek = krok delsi nez telemetrySpikeMs,
                // nebo zacatek kroku pozdeji po jeho logickem case, nez je
                // interpolacni rezerva vykreslovani (od te chvile obraz stoji)
                std::optional<Core::LogicTelemetry> logicTelemetry;
                uint32_t logicStepIndex = 0;
                if (settings.render.telemetry) {
                    Core::LogicTelemetry::Config tc;
                    tc.spikeMs = settings.render.telemetrySpikeMs;
                    tc.lateSpikeMs = Render::FramePipeline<Device, Game>::kInterpDelayTicks * 1000.0 / settings.logicHz;
                    tc.historyFrames = settings.render.telemetryCsv.empty() ? 0 : detail::kLogicTelemetryHistorySteps;
                    logicTelemetry.emplace(tc);
                }

                // po zavreni okna behem pripravy uz se smycka nerozbehne
                running.start();

                try
                {
                    while (running.isRunning())
                    {
                        // pevny krok: probehne tolikrat, kolik kroku od minula
                        // ubehlo; tickTime je logicky cas kroku (nasobek delky
                        // kroku), ne okamzik vypoctu
                        timer.tickAndDispatchAction([&](double dt, double tickTime) {
                            if (!logicTelemetry) [[likely]] {
                                logic.step(dt, tickTime);
                                return;
                            }
                            const double begin = timer.sinceStart();
                            logicTelemetry->beginFrame(begin, Core::telemetryLateMs(begin, tickTime));
                            logic.step(dt, tickTime, [&](Core::LogicPhase phase) noexcept {
                                logicTelemetry->endPhase(phase, timer.sinceStart());
                            });
                            logicTelemetry->endFrame(timer.sinceStart(), logicStepIndex++);
                            Core::reportTelemetry(*logicTelemetry, "telemetrie logiky", "zasek kroku", "kroku");
                        });

                        if (logic.quitRequested() || renderThread.failed()) running.stop();

                        timer.waitUntilNextStep();
                    }
                }
                catch (...)
                {
                    // logika selhala: uklidit vykreslovani a vyjimku logiky
                    // poslat dal. Selhalo-li mezitim i vykreslovani, jeho
                    // vyjimka se jen vypise.
                    window.hide();
                    renderThread.stopAndJoin();
                    try { renderThread.rethrowIfFailed(); }
                    catch (const std::exception& error) { Core::Log::error("vykreslovani take selhalo: %s", error.what()); }
                    catch (...) { Core::Log::error("vykreslovani take selhalo"); }
                    throw;
                }

                // Okno zmizi hned; zrusi se az po dobehnuti vlaken (zanik
                // zarizeni muze chvili trvat).
                window.hide();
                renderThread.stopAndJoin();

                if (logicTelemetry && !settings.render.telemetryCsv.empty())
                    Core::writeTelemetryCsvFile(*logicTelemetry, Core::telemetryCsvPathWithSuffix(settings.render.telemetryCsv, "-logika"), "telemetrie logiky");

                // vyjimka z vykreslovani se preda dal az po uklidu jeho vlakna
                renderThread.rethrowIfFailed();
            },
            [&running]() { running.stop(); },
            [&logicFinished]() noexcept { logicFinished.set(); });

        // Hlavni vlakno: jen zpravy okna, dokud vlakno logiky neskonci. Spi,
        // dokud neprijde zprava nebo konec logiky - nic neblokuje a nic netoci.
        while (!logicFinished.waitForSignalOrMessages())
        {
            window.pollEvents();
        }

        // Vlakno ovladace skonci pred oknem (drzi jeho handle). Na jeho konec
        // se ceka s pumpovanim zprav, jako na logiku; join je pak okamzity.
        // Jeho chybu uz vypsalo samo.
        if (controllerThread)
        {
            controllerControl.requestStop();
            while (!controllerFinished.waitForSignalOrMessages())
            {
                window.pollEvents();
            }
            controllerThread->stopAndJoin();
        }

        // Vlakno logiky uz konci (render vlakno pred tim samo uklidilo), takze
        // tohle cekani je okamzite. Potom se preda pripadna chyba.
        logicThread.stopAndJoin();
        logicThread.waitUntilReady();
        logicThread.rethrowIfFailed();
    }

}
