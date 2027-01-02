#pragma once

// Hlavicku backendu (GuardedBackendDIB.h, GuardedBackendCUDA.h) a platformy
// (HostPlatformWin32.h) si vklada, kdo Host::run vola - obvykle
// HostBackends.h. Tady se nic z GLibpp::Platform objevit nesmi (backlog
// Engine-23, hlida docs/schema/zavislosti.ps1). Poradi
// vuci teto hlavicce je libovolne - kazda hlavicka enginu se prelozi sama a
// nenecha po sobe makra min/max (backlog Build-3, kontrola: skill
// glib-check-headers).
#include "CommandFile.h"
#include "DeviceRecovery.h"
#include "GameLogic.h"
#include "LogicPipeline.h"
#include "GameWorld.h"
#include "HostPlatform.h"
#include "HostSettings.h"
#include "OwnedThread.h"
#include "RenderSession.h"
#include "ScreenshotSaver.h"

#include "AssetLoader.h"
#include "InputState.h"
#include "Log.h"
#include "ConsoleLog.h"
#include "LogWriter.h"
#include "LogicSnapshot.h"
#include "ResourceManager.h"
#include "RunState.h"
#include "TaskSystem.h"
#include "TimeManager.h"
#include "TextureStreaming.h"
#include "Utf8Path.h"

#include <algorithm>
#include <chrono>
#include <thread>
#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <cmath>

namespace GLibpp::Host
{

    namespace detail
    {

        // kolik kroku logiky si telemetrie pamatuje pro CSV (~250 s pri 60 Hz, ~150 kB)
        inline constexpr size_t kLogicTelemetryHistorySteps = 15000;

        // Vymeni bezici vykreslovani za to, ktere je vybrane v backends a wanted
        // (stejny objekt jako surroundings.settings.render). Hra zatim
        // stoji a o vymene nevi. Kdyz nove nejde spustit, vrati se
        // k predchozimu (used) a duvod napise do konzole a do hlaseni; vyhodi, az kdyz
        // nejde ani to.
        template <typename Game, typename OS>
        void changeRendering(std::unique_ptr<RenderSession>& rendering, RenderBackends<Game, OS>& backends,
                             const RenderSurroundings<Game, OS>& surroundings, LogicPipeline<Game>& logic,
                             Render::RenderSettings& wanted, Render::RenderSettings& used)
        {
            rendering->stopAndJoin();
            if (rendering->failed())
            {
                return;   // selhalo jeste stare; ohlasi to smycka logiky
            }
            rendering.reset();
            // zapisujici vlakno uz neni; rychlost stareho vykreslovani neplati
            surroundings.links.frameRates.get_write_buffer() = {};
            surroundings.links.frameRates.publish();

            const auto start = [&rendering, &backends, &surroundings, &logic]()
            {
                rendering = backends.start(surroundings);
                rendering->waitUntilReady();
                logic.renderingStarted(rendering->rendering());
            };

            // mimo try: vola kod hry a jeho vyjimka neni selhani backendu
            logic.renderingRestarted();
            std::string message;
            bool succeeded = true;
            try
            {
                start();
                used = wanted;
                message = "kreslí " + backends.current();
            }
            catch (const std::exception& error)
            {
                succeeded = false;
                message = backends.current() + " s tímto nastavením nejde spustit: " + error.what();
                Core::Log::error("vykreslovani: %s", message.c_str());
                rendering.reset();
                backends.takeBack();
                wanted = used;
                logic.renderingRestarted();
                start();
                message += "; dál kreslí " + backends.current();
            }
            Core::Log::info("vykreslovani: %s", message.c_str());
            logic.renderingChanged(succeeded, message);
        }

        // Spusti vykreslovani nad svetem, ktery uz bezel. Karta se po chybe muze chvili
        // vzpamatovavat, proto na nekolik pokusu; kdyz nevyjde zadny, vyhodi vyjimku
        // posledniho. Zavre-li se mezitim okno, vrati se a rendering je prazdny.
        template <typename Game, typename OS>
        void restartRendering(std::unique_ptr<RenderSession>& rendering, RenderBackends<Game, OS>& backends,
                              const RenderSurroundings<Game, OS>& surroundings, LogicPipeline<Game>& logic,
                              const Core::RunState& running)
        {
            for (uint32_t attempt = 1; running.isRunning(); ++attempt)
            {
                logic.renderingRestarted();
                try
                {
                    rendering = backends.start(surroundings);
                    rendering->waitUntilReady();
                    logic.renderingStarted(rendering->rendering());
                    return;
                }
                catch (const std::exception& error)
                {
                    rendering.reset();
                    Core::Log::warning("vykreslovani: pokus %u z %u nevysel: %s", attempt, DeviceRecovery::kAttempts, error.what());
                    if (attempt == DeviceRecovery::kAttempts)
                    {
                        throw;
                    }
                }
                std::this_thread::sleep_for(DeviceRecovery::kPause);
            }
        }

        // Nacte scenu name (HasScenes::openScene) a vymeni za ni celou hru i s
        // vykreslovanim. Nova se pripravi vedle stare, ta se pritom dal kresli. Kdyz
        // nova nejde nacist nebo nakreslit, zustane stara a duvod rekne konzole. Zavre-li
        // se mezitim okno nebo selze stare vykreslovani, nic nevymeni; zaridi se podle
        // toho smycka logiky. Vyhodi, az kdyz nejde znovu spustit ani stara.
        template <typename Game, typename OS>
        void changeScene(std::unique_ptr<GameWorld<Game, OS>>& world, const std::string& name, std::unique_ptr<RenderSession>& rendering,
                         RenderBackends<Game, OS>& backends, OS& platform, Input::InputState& input,
                         Render::RenderLinks& links, const Settings& settings, const Core::RunState& running)
        {
            const auto refuse = [&world, &name](const std::exception& error)
            {
                const std::string message = "scéna " + name + " nejde načíst, zůstává dosavadní: " + error.what();
                Core::Log::error("import: %s", message.c_str());
                world->logic.renderingChanged(false, message);
            };

            std::unique_ptr<GameWorld<Game, OS>> next;
            try
            {
                std::unique_ptr<Game> opened = std::as_const(world->game).openScene(name);
                if (!opened)
                {
                    throw std::runtime_error("hra ji nezna");
                }
                next = std::make_unique<GameWorld<Game, OS>>(std::move(opened), input, settings);
                next->prepare(platform, settings, world->logic.lastPublishedTime(), []() {});
            }
            catch (const std::exception& error)
            {
                refuse(error);
                return;
            }
            if (!running.isRunning())
            {
                return;
            }

            rendering->stopAndJoin();
            if (rendering->failed())
            {
                return;
            }
            if (rendering->deviceLost())
            {
                // nejdriv se musi vzpamatovat karta; obnovi ji smycka logiky
                refuse(std::runtime_error("karta mezitím přestala odpovídat, zkus to znovu"));
                return;
            }
            rendering.reset();
            links.frameRates.get_write_buffer() = {};
            links.frameRates.publish();

            const auto show = [&links](const GameWorld<Game, OS>& shown)
            {
                links.fpsFont = shown.font;
                links.console.font = shown.font;
            };
            try
            {
                show(*next);
                rendering = backends.start(next->surroundings(platform, links, settings));
                rendering->waitUntilReady();
                next->logic.renderingStarted(rendering->rendering());
            }
            catch (const std::exception& error)
            {
                rendering.reset();
                show(*world);
                restartRendering(rendering, backends, world->surroundings(platform, links, settings), world->logic, running);
                refuse(error);
                return;
            }
            catch (...)
            {
                rendering.reset();   // kresli z next, musi skoncit driv
                throw;
            }
            // Od ted se kresli z nove hry, patri proto volajicimu; stara zanikne na konci.
            // Kod hry v takeConsole smi vyhodit vyjimku.
            std::swap(world, next);
            world->logic.takeConsole(next->logic);
            const std::string message = "načtená scéna " + name;
            Core::Log::info("import: %s", message.c_str());
            world->logic.renderingChanged(true, message);
        }

        // Karta prestala odpovidat a vykreslovani skoncilo: spusti ho znovu se
        // stejnym backendem i nastavenim, stav hry zustava. Kdyz to nejde ani po
        // nekolika pokusech nebo se karta ztraci porad dokola, vyhodi vyjimku: jiny
        // backend se misto vybraneho tise nespousti, bez obrazu se dal nebezi.
        // Zavre-li se mezitim okno, vrati se a rendering je prazdny.
        template <typename Game, typename OS>
        void recoverRendering(std::unique_ptr<RenderSession>& rendering, RenderBackends<Game, OS>& backends,
                              const RenderSurroundings<Game, OS>& surroundings, LogicPipeline<Game>& logic,
                              DeviceRecovery& recovery, const Core::RunState& running)
        {
            rendering->stopAndJoin();
            rendering.reset();
            if (!recovery.mayRecover(std::chrono::steady_clock::now()))
            {
                throw std::runtime_error("graficka karta opakovane prestala odpovidat, kreslit dal nejde");
            }
            Core::Log::warning("vykreslovani: karta prestala odpovidat, spousti se znovu");
            surroundings.links.frameRates.get_write_buffer() = {};
            surroundings.links.frameRates.publish();
            restartRendering(rendering, backends, surroundings, logic, running);
            if (rendering)
            {
                Core::Log::info("vykreslovani: obnoveno, kresli dal");
                logic.renderingChanged(true, "karta přestala odpovídat, vykreslování se spustilo znovu");
            }
        }
    }

    // Spusti hru: vytvori okno, necha hru pripravit assety a pocatecni stav,
    // rozbehne vykreslovani a pak hru krokuje pevnym krokem, dokud neskonci.
    // Vraci se az po ukonceni; do te doby blokuje.
    //
    // Co dodava hra, rikaji koncepty Host::GameLogic (setup, update) a
    // Render::DrawListSource (stav, interpolace, stavba draw listu). O oknu,
    // vlaknech, hodinach a predavani stavu mezi vlakny hra nevi nic.
    //
    // Okno, prezenter, ovladac, cteni obrazku a priority vlaken dodava typ OS
    // (koncept HostPlatform; ve Windows HostPlatformWin32). Objekt OS vznikne
    // a zanikne na volajicim vlakne; hostitel sam zadne volani okna Windows
    // nezna, takze poradi startu i konce overuje test bez okna.
    //
    // Vlakna hry jsou tri, se settings.racingWheel ctyri; k nim po celou dobu
    // volani patri vlakno vypisu hlaseni (Core::LogWriter, nizka priorita):
    //  - VOLAJICI vlakno (hlavni) vlastni okno: vytvori ho, pumpuje jeho
    //    zpravy a nakonec ho zrusi. Nic jineho nedela, takze okno reaguje, i
    //    kdyz logika nebo vykreslovani nestihaji.
    //  - vlakno LOGIKY: Game::setup a pak Game::update pevnym krokem
    //    settings.logicHz (hra ji smi v setup prepsat). Priorita ThreadPriority::Highest. Na zpravach okna
    //    nezavisi - bezi dal, i kdyz uzivatel okno tahne nebo meni jeho
    //    velikost (Windows v tu chvili drzi vlakno okna ve vlastni smycce).
    //  - RENDER vlakno vlastni backend (typ Backend) od vzniku po zanik: vytvori ho
    //    i s targety okna, nahraje do nej assety, kresli tak rychle, jak staci
    //    (Renderer::runLoop, takt dava obrazovka; vola Game::buildDrawList), a
    //    na konci ho zrusi. Priorita ThreadPriority::AboveNormal.
    //  - vlakno OVLADACE (jen se settings.racingWheel) vlastni DirectInput a
    //    herni volant od vzniku po zanik: hleda zarizeni (i pri pripojeni za
    //    behu), cte ho a predava logice. Priorita ThreadPriority::AboveNormal.
    //    Jeho selhani program neukonci - hra jede bez volantu.
    //  - vlakno VYPISU hlaseni (Core::LogWriter) vypisuje, co ostatni vlakna
    //    nahlasi pres Core::Log; samo nic nehlasi a nikdo na nej neceka.
    //    Priorita pod beznou.
    //  - po stisku F9 kratce vlakno ukladani snimku (ScreenshotSaver); dalsi
    //    vznikne az s dalsim snimkem. Priorita pod beznou.
    //  Backend jde za behu vymenit (runWithBackend, prikaz konzole set backend):
    //  logika mezi dvema kroky zastavi render vlakno i vlakno streamovani a
    //  spusti nove s jinym backendem (detail::changeRendering). Cas hry pri tom
    //  stoji, stav hry, uloziste assetu, okno a konzole zustavaji.
    //  Hra se scenami (HasScenes) jde za behu vymenit cela i s assety a stavem
    //  (prikaz konzole import, detail::changeScene, GameWorld); okno, vstup,
    //  konzole a nastaveni zustavaji.
    //  Vlakno logiky spousti a zastavuje render vlakno, hlavni vlakno spousti
    //  vlakno logiky a vlakno ovladace (Host::OwnedThread).
    //
    //  Co mezi vlakny tece:
    //   - okno -> logika: stav klaves a mysi (Input::Keyboard, Input::Mouse) a
    //     zadost o konec pri zavreni okna;
    //   - ovladac -> logika: stav volantu jednim snimkem (Input::RacingWheel);
    //   - okno -> ovladac: popredi okna a zmena zarizeni v systemu (uvnitr
    //     platformy);
    //   - okno -> vykreslovani: pozadavek na zmenu velikosti a na ulozeni snimku (F9),
    //     rozdeleny pohled (F8);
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
    // publikovan s casem 0 -> start render vlakna: backend a targety,
    // zmrazeni uloziste assetu a jejich nahrani do backendu -> logika pocka,
    // az je tohle hotove -> smycka pevneho kroku. Hodiny logiky se spousti
    // az tady, takze priprava assetu, vznik backendu ani nahrani assetu se
    // do casu hry nepocitaji (jen pri prvnim behu v procesu: pocatek hodin
    // je spolecny, dalsi beh zacne davkou dohanejicich kroku). Hlavni vlakno po celou dobu pumpuje zpravy.
    //
    // Konec: zavreni okna, nebo hra v kroku zavola LogicStep::requestQuit.
    // Smycka logiky dobehne, okno se schova, vykreslovani se zastavi a pocka
    // se na jeho vlakno (to pred koncem zrusi backend), vlakno logiky
    // zrusi uloziste assetu a skonci, hlavni vlakno zrusi okno. Zavreni okna ho samo
    // nezrusi - okno existuje, dokud do nej render vlakno muze kreslit. Kdyz
    // uzivatel v tu chvili okno tahne, ukonceni se dokonci, az ho pusti.
    // Zavreni behem pripravy (Game::setup, vznik backendu) se projevi az po
    // ni. Zname omezeni: kdyz se logika nebo vykreslovani zasekne, okno po
    // zavreni zustane otevrene a program neskonci (backlog Stabilita-8).
    //
    // Chyby (std::exception i cokoli jineho): kdyz se nepodari vytvorit okno
    // (vyjimka rekne, ktere volani systemu selhalo) nebo backend, kdyz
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
    // backend ji nahlasi a kresli se dal v puvodni velikosti (Chyba-3). U CUDA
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
    // backends rika, cim se kresli; musi prezit volani.
    template <typename Game, typename OS>
        requires Render::DrawListSource<Game> && GameLogic<Game> && HostPlatform<OS>
    void runHost(Game& game, const Settings& startSettings, RenderBackends<Game, OS>& backends)
    {
        using State = typename Game::State;

        // Poradi deklaraci je poradi vlastnictvi: co je deklarovano pozdeji,
        // zanika driv. Vlakno logiky (a pres nej render vlakno) saha na
        // vsechno deklarovane pred nim - vsechno to musi prezit jeho join.

        // varovani a chyby pro konzoli; prezije vlakno, ktere do nej pise
        ConsoleLog consoleLog;
        const bool keepsLog = startSettings.console.enabled;

        // vypis hlaseni: pred ostatnim, aby zanikl skoro posledni a vypsal i hlaseni z uklidu
        const auto writeLog = [&consoleLog, keepsLog](Core::LogLevel level, std::string_view line)
        {
            OS::writeLog(level, line);
            if (keepsLog)
            {
                consoleLog.add(level, line);
            }
        };
        Core::LogWriter logWriter(Core::Log::buffer(), writeLog,
                                  []() { OS::setThreadPriority(ThreadPriority::BelowNormal); });

        // Vlastni kopie: vykreslovani (render) v ni za behu meni konzole, a to
        // jen na vlakne logiky; ostatni se po startu nemeni.
        Settings settings = startSettings;
        bool renderSettingsChanged = false;   // vlakno logiky

        // okno: vznikne tady, vyhodi pri selhani
        OS platform(settings);

        // vstup: klavesy a mys zapisuje vlakno okna, volant vlakno ovladace;
        // cte logika
        Input::InputState input;
        input.window.set(platform.clientWidth(), platform.clientHeight());

        // Smycka logiky a vykreslovani maji kazda svuj stav behu; logika
        // zastavuje vykreslovani, nikdy naopak.
        Core::RunState running;

        // jedine, cim ostatni vlakna do vykreslovani mluvi (krome zastaveni)
        Render::RenderLinks renderLinks;
        renderLinks.splitView = settings.splitView;
        renderLinks.fpsCounter = settings.fpsCounter;

        // konzole: logika pise obsah, vykreslovani ho cte; nullptr = konzole neni
        std::unique_ptr<Render::ConsoleViewBuffer> consoleViews;
        Render::ConsoleFeedback consoleFeedback;   // a opacne: kolik jde posunout

        // F9: render vlakno snimek jen precte, na disk ho pise vlakno ukladani;
        // to se tu na konci docka (Funkce-48)
        std::optional<ScreenshotSaver<OS>> screenshots;
        const auto outputFolder = [](const std::string& wanted)
        {
            std::error_code ignored;
            const std::filesystem::path executable = OS::executableDirectory();
            const std::filesystem::path workingDirectory = std::filesystem::current_path(ignored);
            const auto places = Assets::AssetLoader::defaultSearchDirectories(workingDirectory, executable);
            return screenshotFolder(Core::pathFromUtf8(wanted), places, executable);
        };
        if (!settings.screenshotFolder.empty())
        {
            screenshots.emplace(outputFolder(settings.screenshotFolder));
            renderLinks.saveScreenshot = [&screenshots](Render::Screenshot&& shot)
            {
                screenshots->save(std::move(shot));
            };
        }

        // Prikazy konzole ze souboru a snimky na prikaz (Settings::console).
        std::optional<CommandFile> commandFile;
        if (settings.console.enabled && !settings.console.commandFile.empty())
        {
            commandFile.emplace(Core::pathFromUtf8(settings.console.commandFile));
        }
        std::optional<std::string> wantedScene;   // prikaz import; vlakno logiky
        ConsoleLinks consoleLinks;
        if constexpr (HasScenes<Game>)
        {
            consoleLinks.changeScene = [&wantedScene](const std::string& name) { wantedScene = name; };
        }
        if (commandFile)
        {
            consoleLinks.nextLine = [&commandFile](CommandLine& line) { return commandFile->next(line); };
            consoleLinks.answer = [&commandFile](std::string text) { commandFile->answer(std::move(text)); };
        }
        if (settings.console.enabled && !settings.console.folder.empty())
        {
            consoleLinks.folder = outputFolder(settings.console.folder);
        }
        consoleLinks.render = &settings.render;
        consoleLinks.changeRender = [&renderSettingsChanged]() { renderSettingsChanged = true; };
        consoleLinks.splitView = &renderLinks.splitView;
        consoleLinks.fpsCounter = &renderLinks.fpsCounter;
        consoleLinks.isFullscreen = [&platform]() { return platform.isFullscreen(); };
        consoleLinks.setFullscreen = [&platform](bool on) { platform.setFullscreen(on); };
        consoleLinks.frameRates = [&renderLinks]()
        {
            renderLinks.frameRates.update_reader();
            return renderLinks.frameRates.get_read_buffer();
        };
        LogicTimeWindow logicTimes;   // vlakno logiky
        consoleLinks.logicTimes = [&logicTimes]() { return logicTimes.last(); };
        consoleLinks.measure = [&renderLinks, &logicTimes](uint32_t id, double seconds)
        {
            logicTimes.startMeasuring(seconds);
            renderLinks.measureRequest.set({ .id = id, .milliseconds = uint32_t(seconds * 1000.0) });
        };
        consoleLinks.measured = [&renderLinks]()
        {
            renderLinks.measured.update_reader();
            return renderLinks.measured.get_read_buffer();
        };
        consoleLinks.measuredLogic = [&logicTimes]() { return logicTimes.measured(); };
        consoleLinks.nextLogLine = [&consoleLog](std::string& line) { return consoleLog.next(line); };
        consoleLinks.missedLogLines = [&consoleLog]() { return consoleLog.missed(); };
        if (!settings.render.telemetryCsv.empty())
        {
            consoleLinks.telemetryOutput = "do " + settings.render.telemetryCsv;
        }
        else if (!settings.console.telemetryFolder.empty())
        {
            consoleLinks.telemetryOutput = "do složky " + settings.console.telemetryFolder + " u exe";
        }
        consoleLinks.feedback = &consoleFeedback;
        consoleLinks.copyText = [&platform](const std::string& text) { platform.copyText(text); };
        consoleLinks.openChanged = [&platform](bool open) { platform.keepEscape(open); };
        if (screenshots)
        {
            consoleLinks.requestScreenshot = [&screenshots, &renderLinks](const std::string& name)
            {
                if (!screenshots->nameNext(name))
                {
                    return false;
                }
                renderLinks.screenshotRequest = true;
                return true;
            };
            consoleLinks.screenshotDone = [&screenshots]() { return screenshots->idle(); };
        }
        if (!backends.names().empty())
        {
            consoleLinks.backends = backends.names();
            consoleLinks.currentBackend = [&backends]() { return backends.currentName(); };
            consoleLinks.describeBackend = [&backends]() { return backends.current(); };
            consoleLinks.backendChanges = [&backends]() { return backends.changeRequested(); };
            consoleLinks.changeBackend = [&backends](const std::string& name) { return backends.choose(name); };
        }

        // vlakno logiky ji nastavi, kdyz konci - hlavni vlakno na ni ceka
        // spolu se zpravami okna
        typename OS::Signal logicFinished;

        // vlakno ovladace ji nastavi, kdyz konci - hlavni vlakno na nej ceka
        // a pritom pumpuje zpravy
        typename OS::Signal controllerFinished;

        // Co okno hlasi: bezi na hlavnim vlakne (to pumpuje zpravy okna),
        // ostatnim vlaknum predava jen pres atomicke prostredky a nikdy neceka.
        WindowEvents windowEvents(input, running, renderLinks.resizeRequest,
                                  renderLinks.screenshotRequest, renderLinks.splitView,
                                  [&platform]() { platform.setFullscreen(!platform.isFullscreen()); });
        platform.connect(windowEvents);

        renderLinks.postTitle = [&platform](const char* title) { platform.postTitle(title); };

        // Vlakno ovladace: ctecka volantu na nem vznikne, bezi a zanikne.
        // Prednost ma zarizeni, pro ktere engine zna profil. Na jeho
        // pripravenost se neceka - volant se ozve, az ho ctecka najde.
        // Jeho chyba program neukonci: vypise se hned a hra jede dal bez
        // volantu (zanikla ctecka publikuje necitelny snimek).
        std::optional<OwnedThread> controllerThread;
        if (settings.racingWheel)
        {
            controllerThread.emplace(
                [&platform, &input, &settings]()
                {
                    OS::setThreadPriority(ThreadPriority::AboveNormal);
                    try
                    {
                        return platform.createController(input.wheel.device(), settings.racingWheelLog);
                    }
                    catch (const std::exception& error)
                    {
                        Core::Log::error("ovladac nejde spustit: %s", error.what());
                        throw;
                    }
                    catch (...)
                    {
                        Core::Log::error("ovladac nejde spustit");
                        throw;
                    }
                },
                [](typename OS::Controller& reader)
                {
                    try
                    {
                        reader.run();
                    }
                    catch (const std::exception& error)
                    {
                        Core::Log::error("ovladac selhal: %s", error.what());
                    }
                    catch (...)
                    {
                        Core::Log::error("ovladac selhal");
                    }
                },
                [&platform]() { platform.stopController(); },
                [&controllerFinished]() noexcept { controllerFinished.set(); });
        }

        // Vlakno logiky: pripravi hru, rozbehne vykreslovani, krokuje a na
        // konci vykreslovani zase uklidi. Hlavni vlakno mezitim jen pumpuje.
        OwnedThread logicThread(
            [&game, &input, &settings]()
            {
                return std::make_unique<std::unique_ptr<GameWorld<Game, OS>>>(
                    std::make_unique<GameWorld<Game, OS>>(game, input, settings));
            },
            [&platform, &input, &settings, &backends, &consoleViews, &consoleFeedback, &consoleLinks,
             &renderLinks, &renderSettingsChanged, &wantedScene, &logicTimes, &running](std::unique_ptr<GameWorld<Game, OS>>& world)
            {
                OS::setThreadPriority(ThreadPriority::Highest);

                // hra pripravi assety a pocatecni stav; ten je venku driv,
                // nez render vlakno zacne cist
                world->prepare(platform, settings, 0.0, [&]()
                {
                    renderLinks.fpsFont = world->font;
                    if (!settings.console.enabled)
                    {
                        return;
                    }
                    consoleViews = std::make_unique<Render::ConsoleViewBuffer>();
                    world->logic.enableConsole(*consoleViews, settings.console.key, consoleLinks);
                    renderLinks.console = Render::ConsoleSource{
                        .views = consoleViews.get(),
                        .font = world->font,
                        .height = std::clamp(settings.console.height, 0.0f, 1.0f),
                        .feedback = &consoleFeedback,
                    };
                });

                // Vykreslovani zije cele na svem vlakne: Renderer (backend,
                // targety) tam vznikne, nahraje si assety, kresli a nakonec
                // zanikne. Sem se vraci jen zprava "pripraveno / selhalo".
                Render::RenderSettings usedRender = settings.render;   // s cim se opravdu kresli
                std::unique_ptr<RenderSession> rendering = backends.start(world->surroundings(platform, renderLinks, settings));

                // pocka, az je vykreslovani pripravene; kdyz se backend
                // nepodarilo vytvorit, vyhodi tu jeho vyjimku. Ceka vlakno
                // logiky - vlakno okna mezitim dal pumpuje zpravy.
                rendering->waitUntilReady();
                world->logic.renderingStarted(rendering->rendering());

                // spolecny pocatek s hodinami vykreslovani
                typename OS::Sleeper sleeper;
                std::optional<Core::TimeManager> timer(std::in_place, world->logicHz, true);

                // telemetrie logiky (Telemetrie-2) - zapina ji tentyz prepinac
                // jako telemetrii snimku; zasek = krok delsi nez telemetrySpikeMs,
                // nebo zacatek kroku pozdeji po jeho logickem case, nez je
                // interpolacni rezerva vykreslovani (od te chvile obraz stoji)
                std::optional<Core::LogicTelemetry> logicTelemetry;
                uint32_t logicStepIndex = 0;
                const auto startLogicTelemetry = [&]()
                {
                    const double reserveSteps = Render::InterpolationDelay::usable(settings.render.interpolationDelay);
                    const bool writesCsv = !settings.render.telemetryCsv.empty() || !settings.render.telemetryFolder.empty();
                    Core::LogicTelemetry::Config config;
                    config.spikeMs = settings.render.telemetrySpikeMs;
                    config.lateSpikeMs = reserveSteps * 1000.0 / world->logicHz;
                    config.historyFrames = writesCsv ? detail::kLogicTelemetryHistorySteps : 0;
                    logicTelemetry.emplace(config);
                };
                const auto stopLogicTelemetry = [&]()
                {
                    if (logicTelemetry && !settings.render.telemetryCsv.empty())
                    {
                        const std::string csvPath =
                            Core::telemetryCsvPathWithSuffix(settings.render.telemetryCsv, "-logika");
                        Core::writeTelemetryCsvFile(*logicTelemetry, csvPath, "telemetrie logiky");
                    }
                    else if (logicTelemetry && !settings.render.telemetryFolder.empty())
                    {
                        Core::writeTelemetryCsvToFolder(*logicTelemetry, settings.render.telemetryFolder,
                                                        settings.title, "logika", "telemetrie logiky");
                    }
                    logicTelemetry.reset();
                };
                if (settings.render.telemetry)
                {
                    startLogicTelemetry();
                }

                // po zavreni okna behem pripravy uz se smycka nerozbehne
                running.start();

                DeviceRecovery recovery;
                try
                {
                    while (running.isRunning())
                    {
                        // pevny krok: probehne tolikrat, kolik kroku od minula
                        // ubehlo; tickTime je logicky cas kroku (nasobek delky
                        // kroku), ne okamzik vypoctu
                        timer->tickAndDispatchAction([&](double dt, double tickTime)
                        {
                            const double begin = timer->sinceStart();
                            if (!logicTelemetry) [[likely]]
                            {
                                world->logic.step(dt, tickTime);
                                logicTimes.add(begin, timer->sinceStart());
                                return;
                            }
                            logicTelemetry->beginFrame(begin, Core::telemetryLateMs(begin, tickTime));
                            world->logic.step(dt, tickTime, [&](Core::LogicPhase phase) noexcept
                            {
                                logicTelemetry->endPhase(phase, timer->sinceStart());
                            });
                            const double end = timer->sinceStart();
                            logicTelemetry->endFrame(end, logicStepIndex++);
                            logicTimes.add(begin, end);
                            Core::reportTelemetry(*logicTelemetry, "telemetrie logiky", "zasek kroku", "kroku");
                        });

                        if (world->logic.quitRequested() || rendering->failed())
                        {
                            running.stop();
                        }

                        if (wantedScene && running.isRunning()) [[unlikely]]
                        {
                            const std::string scene = *std::exchange(wantedScene, std::nullopt);
                            if constexpr (HasScenes<Game>)
                            {
                                const float hzBefore = world->logicHz;
                                detail::changeScene(world, scene, rendering, backends, platform, input, renderLinks, settings, running);
                                if (world->logicHz != hzBefore)
                                {
                                    timer.emplace(world->logicHz, true);
                                    if (logicTelemetry)   // meze zaseku jsou podle delky kroku
                                    {
                                        stopLogicTelemetry();
                                        startLogicTelemetry();
                                    }
                                }
                            }
                            if (!rendering)
                            {
                                break;   // behem navratu nekdo zavrel okno
                            }
                            input.mouse.dropMotion();
                            timer->reset();   // doba nacitani neni cas hry
                        }

                        const bool renderingChanges = renderSettingsChanged || backends.changeRequested();
                        if (renderingChanges && running.isRunning()) [[unlikely]]
                        {
                            renderSettingsChanged = false;
                            const bool telemetryStarts = settings.render.telemetry && !usedRender.telemetry;
                            if (telemetryStarts && !settings.console.telemetryFolder.empty())
                            {
                                settings.render.telemetryFolder = Core::pathToUtf8(
                                    OS::executableDirectory() / Core::pathFromUtf8(settings.console.telemetryFolder));
                            }
                            detail::changeRendering(rendering, backends, world->surroundings(platform, renderLinks, settings), world->logic, settings.render, usedRender);
                            if (usedRender.telemetry && !logicTelemetry)
                            {
                                startLogicTelemetry();
                            }
                            else if (!usedRender.telemetry)
                            {
                                stopLogicTelemetry();
                            }
                            timer->reset();   // doba vymeny neni cas hry
                        }
                        else if (rendering->deviceLost() && running.isRunning()) [[unlikely]]
                        {
                            detail::recoverRendering(rendering, backends, world->surroundings(platform, renderLinks, settings), world->logic, recovery, running);
                            timer->reset();
                            if (!rendering)
                            {
                                break;   // behem obnovy nekdo zavrel okno
                            }
                        }

                        timer->waitUntilNextStep(sleeper);
                    }
                }
                catch (...)
                {
                    // logika selhala: uklidit vykreslovani a vyjimku logiky
                    // poslat dal. Selhalo-li mezitim i vykreslovani, jeho
                    // vyjimka se jen vypise.
                    platform.hide();
                    if (!rendering)
                    {
                        throw;   // selhala vymena backendu a zadny nebezi
                    }
                    rendering->stopAndJoin();
                    try
                    {
                        rendering->rethrowIfFailed();
                    }
                    catch (const std::exception& error)
                    {
                        Core::Log::error("vykreslovani take selhalo: %s", error.what());
                    }
                    catch (...)
                    {
                        Core::Log::error("vykreslovani take selhalo");
                    }
                    throw;
                }

                // Okno zmizi hned; zrusi se az po dobehnuti vlaken (zanik
                // backendu muze chvili trvat).
                platform.hide();
                if (rendering)
                {
                    rendering->stopAndJoin();
                }

                stopLogicTelemetry();

                // vyjimka z vykreslovani se preda dal az po uklidu jeho vlakna
                if (rendering)
                {
                    rendering->rethrowIfFailed();
                }
            },
            [&running]() { running.stop(); },
            [&logicFinished]() noexcept { logicFinished.set(); });

        // Hlavni vlakno: jen zpravy okna, dokud vlakno logiky neskonci. Spi,
        // dokud neprijde zprava nebo konec logiky - nic neblokuje a nic netoci.
        platform.pumpUntil(logicFinished);

        // Vlakno ovladace skonci pred oknem (drzi jeho handle). Na jeho konec
        // se ceka s pumpovanim zprav, jako na logiku; join je pak okamzity.
        // Jeho chybu uz vypsalo samo.
        if (controllerThread)
        {
            platform.stopController();
            platform.pumpUntil(controllerFinished);
            controllerThread->stopAndJoin();
        }

        // Vlakno logiky uz konci (render vlakno pred tim samo uklidilo), takze
        // tohle cekani je okamzite. Potom se preda pripadna chyba.
        logicThread.stopAndJoin();
        logicThread.waitUntilReady();
        logicThread.rethrowIfFailed();
    }

    // Totez s jednim backendem po cely beh.
    template <typename Backend, typename Game, typename OS>
        requires Render::DrawListSource<Game> && GameLogic<Game> && HostPlatform<OS>
    void run(Game& game, const Settings& settings)
    {
        FixedBackend<Backend, Game, OS> backend;
        runHost<Game, OS>(game, settings, backend);
    }

}
