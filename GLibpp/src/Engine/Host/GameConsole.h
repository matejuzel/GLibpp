#pragma once

#include "CommandFile.h"
#include "Commands.h"
#include "Console.h"
#include "ConsoleStorage.h"
#include "ConsoleView.h"
#include "FrameMeasurement.h"
#include "InputState.h"
#include "Keymap.h"
#include "Log.h"
#include "Renderer.h"   // Render::RenderSettings, FrameRates
#include "Utf8Path.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <functional>
#include <list>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace GLibpp::Host
{

    // Jak dlouho trvaly kroky logiky za posledni sekundu; 0 = jeste se nezmerily.
    struct LogicTimes
    {
        double averageMs = 0.0;
        double longestMs = 0.0;
    };

    // Pocita LogicTimes z casu zacatku a konce kroku (sekundy).
    class LogicTimeWindow
    {
        static constexpr double kSeconds = 1.0;

        LogicTimes finished;
        // usek od startMeasuring
        double measuredSeconds = 0.0;
        double measuringStart = -1.0;   // zaporny = zadny krok useku jeste nebyl
        double measuredSumMs = 0.0;
        double measuredLongestMs = 0.0;
        uint32_t measuredSteps = 0;

        double windowStart = -1.0;   // zaporny = okno jeste nezacalo
        double sumMs = 0.0;
        double longestMs = 0.0;
        uint32_t steps = 0;

    public:

        void add(double begin, double end) noexcept
        {
            if (steps > 0 && begin - windowStart >= kSeconds)
            {
                finished = { .averageMs = sumMs / steps, .longestMs = longestMs };
                sumMs = 0.0;
                longestMs = 0.0;
                steps = 0;
            }
            if (steps == 0)
            {
                windowStart = begin;
            }
            const double ms = (end - begin) * 1000.0;
            sumMs += ms;
            longestMs = (std::max)(longestMs, ms);
            ++steps;
            addMeasured(begin, ms);
        }

        // Od ted scita kroky pro measured(), nejdele seconds od prvniho z nich.
        void startMeasuring(double seconds) noexcept
        {
            measuredSeconds = seconds;
            measuringStart = -1.0;
            measuredSumMs = 0.0;
            measuredLongestMs = 0.0;
            measuredSteps = 0;
        }

        // Kroky useku od startMeasuring; zadny = nuly.
        LogicTimes measured() const noexcept
        {
            return { .averageMs = measuredSteps > 0 ? measuredSumMs / measuredSteps : 0.0, .longestMs = measuredLongestMs };
        }

        LogicTimes last() const noexcept
        {
            return finished;
        }

    private:

        void addMeasured(double begin, double ms) noexcept
        {
            if (measuringStart < 0.0)
            {
                measuringStart = begin;
            }
            if (begin - measuringStart >= measuredSeconds)
            {
                return;
            }
            measuredSumMs += ms;
            measuredLongestMs = (std::max)(measuredLongestMs, ms);
            ++measuredSteps;
        }
    };

    // Cim konzole saha do hostitele; prazdna funkce nebo nullptr = nejde to a
    // prikaz k tomu neni. Vola je vlakno logiky.
    struct ConsoleLinks
    {
        // dalsi radek prikazu zvenku (false = zadny neceka) a odpoved na nej
        std::function<bool(CommandLine& line)> nextLine;
        std::function<void(std::string text)> answer;

        // pozada o snimek obrazu (prazdne jmeno = podle casu); false = ted to nejde, zkusit znovu
        std::function<bool(const std::string& name)> requestScreenshot;

        // je posledni snimek na disku?
        std::function<bool()> screenshotDone;

        // Vymena backendu za behu (Engine-33): co jde vybrat, co bezi (jmeno a
        // popis), a pozadavek na vymenu po tomto kroku; vrati prazdny text, nebo
        // proc to nejde. backendChanges = ceka se na vymenu? (ne, kdyz uz vybrany kresli)
        std::vector<std::string> backends;
        std::function<std::string()> currentBackend;
        std::function<std::string()> describeBackend;
        std::function<std::string(const std::string& name)> changeBackend;
        std::function<bool()> backendChanges;

        // Nastaveni vykreslovani: prikaz zmeni render a zavola changeRender;
        // hostitel vykreslovani spusti znovu po tomto kroku. O vysledku obou
        // vymen se konzole dozvi z renderingChanged.
        Render::RenderSettings* render = nullptr;
        std::function<void()> changeRender;

        // Nacteni jine sceny po tomto kroku (import, HasScenes); prazdne = hra to neumi.
        // I vysledek teto vymeny prijde pres renderingChanged.
        std::function<void(const std::string& name)> changeScene;

        std::atomic<bool>* splitView = nullptr;
        std::atomic<bool>* fpsCounter = nullptr;

        // cela obrazovka: jak to je a zmena, ktera neceka; obe, nebo zadna
        std::function<bool()> isFullscreen;
        std::function<void(bool on)> setFullscreen;
        std::function<Render::FrameRates()> frameRates;   // rychlost kresleni za posledni sekundu
        std::function<LogicTimes()> logicTimes;

        // Mereni useku (measure): measure ho spusti pod cislem id, measured vrati
        // posledni hotovy vysledek (pozna se podle id).
        std::function<void(uint32_t id, double seconds)> measure;
        std::function<Core::FrameMeasurementResult()> measured;
        std::function<LogicTimes()> measuredLogic;

        // dalsi varovani nebo chyba pro show log (false = zadne neceka) a kolik se jich ztratilo
        std::function<bool(std::string& line)> nextLogLine;
        std::function<uint32_t()> missedLogLines;
        std::string telemetryOutput;   // kam jde CSV telemetrie, pro napovedu; prazdne = nikam

        const Render::ConsoleFeedback* feedback = nullptr;
        std::function<void(const std::string& text)> copyText;   // do schranky
        std::function<void(bool open)> openChanged;

        std::filesystem::path folder;   // historie, pohledy a zkratky; prazdna = neukladaji se
    };

    // Konzole hry nad stavem World: spojuje okenko (Console) s prikazy hry
    // (CommandTable) a pridava vlastni prikazy enginu (addOwnCommands).
    //
    // Radek prikazu je uloha (Job): napsany, ze souboru, nebo z klavesove
    // zkratky. Uloha se provadi po prikazech; wait ji pozdrzi, save screenshot
    // a zmena vykreslovani pozdrzi vsechny, dokud nejsou hotove. Radky ze
    // souboru jdou po jednom, dalsi az po dokonceni predchoziho, a odpovedi
    // navic hlasi do Core::Log a do ConsoleLinks::answer.
    // Cela patri vlaknu logiky.
    template <typename World>
    class GameConsole
    {
        struct Command
        {
            std::string text;
            bool afterSuccess = false;   // za "&&"
        };

        struct Job
        {
            std::deque<Command> commands;
            std::optional<uint32_t> number;   // radek souboru s prikazy
            std::string answer;
            float wait = 0.0f;                // s, prikaz wait
            uint32_t measuring = 0;           // cislo mereni, na ktere ceka (measure); 0 = nemeri
            float measureLeft = 0.0f;         // s, pak uz na vysledek neceka
            uint32_t executed = 0;
            bool lastFailed = false;
            bool failed = false;
            bool changesRendering = false;    // ceka, jak vymena dopadne
            std::string whenChanged;          // vypis prikazu, ktery plati, az vymena vyjde
            bool rejected = false;            // hostitel prikaz odmitl, duvod uz je ve vypisu
        };

        struct Shortcut
        {
            std::string name;      // klavesa nebo jmeno
            std::string commands;
        };

        struct StartValue
        {
            std::string name;
            std::string value;
            bool partOfView = true;
        };

        Render::ConsoleViewBuffer& views;
        Console window;
        CommandTable<World> table;
        ConsoleLinks links;
        ConsoleStorage storage;
        std::list<Job> jobs;
        Job* running = nullptr;             // uloha, jejiz prikaz prave bezi
        std::vector<Shortcut> bindings;     // prikaz bind
        std::vector<Shortcut> aliases;      // prikaz alias
        std::vector<StartValue> startValues;
        std::string lastAnswer;             // pro Ctrl+C
        uint32_t lastMeasurement = 0;       // cislo posledniho spusteneho mereni
        std::deque<std::string> log;        // posledni varovani a chyby (show log)
        bool quit = false;
        bool shortcutsLoaded = false;
        bool openBefore = false;
        bool renderingChanges = false;

        static constexpr std::string_view kHistoryFile = "history.txt";
        static constexpr std::string_view kShortcutFile = "shortcuts.txt";

        // Snimek ma ukazat stav po predchozich prikazech, a ten se kresli az o par kroku pozdeji.
        static constexpr float kScreenshotDelay = 0.25f;   // s

        // Jak dlouho po konci useku jeste cekat na vysledek mereni.
        static constexpr float kMeasurementDelay = 5.0f;   // s

        enum class Shot { None, Delayed, Writing };
        Shot shot = Shot::None;
        std::string shotName;
        float shotDelay = 0.0f;

        // ---- vlastni prikazy ----

        void addOwnCommands()
        {
            table.describeCategory("set", "změní nastavení");
            table.describeCategory("show", "vypíše hodnotu nebo nápovědu");
            table.describeCategory("save", "uloží do souboru");
            table.add({
                .name = "show help",
                .parameters = "[slova]",
                .description = "seznam příkazů; se slovem jen ty, které ho mají ve jméně nebo popisu",
            }, [this](World&, const CommandArguments& arguments, CommandOutput& out) { help(arguments, out); });
            for (const char* const name : { "help", "?" })
            {
                table.add({ .name = name, .parameters = "[slova]", .description = "totéž co show help", .listed = false },
                    [this](World&, const CommandArguments& arguments, CommandOutput& out) { help(arguments, out); });
            }
            table.add({ .name = "show settings", .description = "všechna nastavení a jejich hodnoty" },
                [this](World& world, const CommandArguments&, CommandOutput& out)
                {
                    table.forEachSetting(world, [&out](const std::string& name, const std::string& value, bool)
                    {
                        out.print("  " + name + " = " + value);
                    });
                });
            table.add({
                .name = "reset",
                .parameters = "<nastavení> | all",
                .description = "vrátí hodnotu, se kterou program začal",
            }, [this](World& world, const CommandArguments& arguments, CommandOutput& out) { reset(world, arguments, out); });
            table.add({ .name = "wait", .parameters = "<sekundy>", .description = "pozdrží další příkazy za sebou nebo ze souboru" },
                [this](World&, const CommandArguments& arguments, CommandOutput& out)
                {
                    float seconds = 0.0f;
                    if (arguments.count() != 1 || !arguments.number(0, seconds) || seconds < 0.0f)
                    {
                        out.fail("čekám: <sekundy>");
                        return;
                    }
                    running->wait = seconds;
                });
            if (links.requestScreenshot)
            {
                table.add({
                    .name = "save screenshot",
                    .parameters = "[jméno]",
                    .description = "zavře konzoli a uloží obraz, hloubku a mapu stínů jako PNG",
                }, [this](World&, const CommandArguments& arguments, CommandOutput& out) { orderScreenshot(arguments, out); });
            }
            addScriptCommands();
            addShortcutCommands();
            addRenderingCommands();
            addMeasuringCommands();
            if (links.changeScene)
            {
                table.add({
                    .name = "import",
                    .parameters = "<scéna>",
                    .description = "načte jinou scénu místo této; neuložené změny zmizí. Jméno z nabídky, nebo cesta",
                }, [this](World&, const CommandArguments& arguments, CommandOutput& out) { importScene(arguments, out); });
            }
            if (links.copyText)
            {
                table.add({
                    .name = "copy",
                    .parameters = "[nastavení]",
                    .description = "do schránky: příkaz, který nastavení vrátí na současnou hodnotu; bez parametru poslední odpověď",
                }, [this](World& world, const CommandArguments& arguments, CommandOutput& out) { copy(world, arguments, out); });
            }
            table.add({ .name = "clear", .description = "smaže výpis konzole" },
                [this](World&, const CommandArguments&, CommandOutput&) { window.clear(); });
            table.add({ .name = "quit", .description = "ukončí program" },
                [this](World&, const CommandArguments&, CommandOutput&) { quit = true; });
        }

        void addScriptCommands()
        {
            table.add({
                .name = "exec",
                .parameters = "<soubor> [stop]",
                .description = "provede příkazy ze souboru, jeden na řádku; # začíná poznámku, se stop skončí první chybou",
            }, [this](World&, const CommandArguments& arguments, CommandOutput& out)
            {
                const bool stops = arguments.count() == 2 && arguments.text(1) == "stop";
                if (arguments.count() != 1 && !stops)
                {
                    out.fail("čekám: <soubor> [stop]");
                    return;
                }
                const std::string name(arguments.text(0));
                auto lines = ConsoleStorage::read(Core::pathFromUtf8(name));
                if (!lines && storage.enabled())
                {
                    lines = ConsoleStorage::read(storage.path(name));
                }
                if (!lines)
                {
                    out.fail("soubor " + name + " nejde přečíst jako UTF-8");
                    return;
                }
                runFirst(*lines, stops);
            });
            if (!storage.enabled())
            {
                return;
            }
            table.describeCategory("load", "načte ze souboru");
            table.add({
                .name = "save view",
                .parameters = "<jméno>",
                .description = "uloží současná nastavení hry, třeba kameru, pod jménem",
            }, [this](World& world, const CommandArguments& arguments, CommandOutput& out) { saveView(world, arguments, out); });
            table.add({
                .name = "load view",
                .parameters = "<jméno>",
                .description = "vrátí nastavení uložená příkazem save view",
                .choices = storage.names("views"),
            }, [this](World&, const CommandArguments& arguments, CommandOutput& out)
            {
                const std::string name(arguments.text(0));
                const std::vector<std::string> lines = ConsoleStorage::isFileName(name) ? storage.load(viewFile(name)) : std::vector<std::string>();
                if (arguments.count() != 1 || lines.empty())
                {
                    out.fail("čekám jméno uloženého pohledu, nabídka se ukáže při psaní");
                    return;
                }
                runFirst(lines);
            });
        }

        void addShortcutCommands()
        {
            table.add({
                .name = "bind",
                .parameters = "<klávesa> \"<příkazy>\"",
                .description = "klávesa provede příkazy, když je konzole zavřená; třeba bind F5 \"set vsync toggle\". Hra klávesu dostane taky",
            }, [this](World&, const CommandArguments& arguments, CommandOutput& out)
            {
                const std::string key(arguments.text(0));
                const bool added = arguments.count() == 2 && bind(key, std::string(arguments.text(1)));
                if (!added)
                {
                    out.fail("čekám: <klávesa> \"<příkazy>\"; klávesy F1 až F12, A až Z, 0 až 9, NUM0 až NUM9");
                    return;
                }
                warnAboutGameKey(key, out);
                saveShortcuts(out);
            });
            table.add({ .name = "unbind", .parameters = "<klávesa>", .description = "zruší bind" },
                [this](World&, const CommandArguments& arguments, CommandOutput& out)
                {
                    const Input::KeyMap key = Input::keyFromName(arguments.text(0));
                    const auto same = [key](const Shortcut& one) { return Input::keyFromName(one.name) == key; };
                    if (std::erase_if(bindings, same) == 0)
                    {
                        out.fail("na té klávese nic není, seznam vypíše show shortcuts");
                        return;
                    }
                    saveShortcuts(out);
                });
            table.add({
                .name = "alias",
                .parameters = "<jméno> \"<příkazy>\"",
                .description = "nový příkaz ze starých; třeba alias fotka \"wait 2 && save screenshot\"",
            }, [this](World&, const CommandArguments& arguments, CommandOutput& out)
            {
                const std::string name(arguments.text(0));
                const bool added = arguments.count() == 2 && addAlias(name, std::string(arguments.text(1)));
                if (!added)
                {
                    out.fail("čekám: <jméno> \"<příkazy>\"; jméno je jedno slovo a nesmí už něco znamenat");
                    return;
                }
                saveShortcuts(out);
            });
            table.add({ .name = "unalias", .parameters = "<jméno>", .description = "zruší alias" },
                [this](World&, const CommandArguments& arguments, CommandOutput& out)
                {
                    const std::string name(arguments.text(0));
                    if (std::erase_if(aliases, [&name](const Shortcut& one) { return one.name == name; }) == 0)
                    {
                        out.fail("takový alias není, seznam vypíše show shortcuts");
                        return;
                    }
                    table.remove(name);
                    saveShortcuts(out);
                });
            table.describeKey("Esc", "zavře konzoli; pak pustí zamčený kurzor");
            if (links.splitView)
            {
                table.describeKey("F8", "vpravo živá hloubka a mapa stínů");
            }
            if (links.isFullscreen && links.setFullscreen)
            {
                table.describeKey("F11", "celá obrazovka a zpátky");
            }
            if (links.requestScreenshot)
            {
                table.describeKey("F9", "uloží obraz, hloubku a mapu stínů");
            }
            const size_t ownKeys = table.describedKeys().size();
            table.add({ .name = "show keys", .description = "co dělají klávesy hry a enginu; vlastní vypíše show shortcuts" },
                [this, ownKeys](World&, const CommandArguments&, CommandOutput& out)
                {
                    for (const CommandHintLine& key : table.describedKeys())
                    {
                        out.print("  " + key.text + " – " + key.description);
                    }
                    if (table.describedKeys().size() == ownKeys)
                    {
                        out.print("klávesy hry tu nejsou, hra je nepopsala");
                    }
                });
            table.add({ .name = "show shortcuts", .description = "vlastní klávesy (bind) a vlastní příkazy (alias)" },
                [this](World&, const CommandArguments&, CommandOutput& out)
                {
                    const std::vector<std::string> lines = shortcutLines();
                    for (const std::string& line : lines)
                    {
                        out.print("  " + line);
                    }
                    if (lines.empty())
                    {
                        out.print("žádné");
                    }
                });
        }

        void addRenderingCommands()
        {
            if (links.changeBackend)
            {
                std::string names;
                for (const std::string& name : links.backends)
                {
                    if (!names.empty())
                    {
                        names += " | ";
                    }
                    names += name;
                }
                table.addSetting({
                    .name = "backend",
                    .parameters = names,
                    .description = "čím se kreslí; přepne se za běhu a hra zůstane, jak je",
                    .choices = links.backends,
                    .partOfView = false,
                }, [this](World&) { return links.currentBackend(); },
                    [this](World&, const CommandArguments& arguments) { return changeBackend(arguments); });
            }
            if (links.render && links.changeRender)
            {
                using Render::RenderSettings;
                addRenderSetting("msaa", "vyhlazování hran: vzorků na pixel, 1 = bez něj", &RenderSettings::samples, 1, 16);
                addRenderSetting("shadows map", "strana mapy stínů v bodech, 0 = bez stínů slunce", &RenderSettings::shadowMapSize, 0, 8192);
                addRenderSetting("lights", "kolik bodových světel smí svítit naráz", &RenderSettings::pointLights, 0, Render::PointLights::kMax);
                addRenderSetting("lights shadows", "kolik bodových světel smí vrhat stín; víc, než pojme mapa (se stěnou 512 jich je 170), se odmítne",
                    &RenderSettings::pointShadowLights, 0, Render::PointLights::kMax);
                addRenderSetting("lights shadowsize", "strana jedné stěny stínu bodového světla v bodech", &RenderSettings::pointShadowTile, Render::PointLights::kMinTileSize, 4096);
                addRenderSetting("shadows samples", "kolikrát se čte mapa pro měkký stín; víc = míň zrna", &RenderSettings::softShadowSamples, 9, 63);
                addRenderSetting("renderdelay", "o kolik kroků logiky je obraz pozadu; méně = rychlejší odezva, víc = klid", &RenderSettings::interpolationDelay, 1, 8);
                addRenderSetting("vsync", "obraz drží krok s obrazovkou", &RenderSettings::vsync, 0, 1);
                addRenderSetting("fpslimit", "nejvíc snímků za sekundu, 0 = bez omezení", &RenderSettings::fpsLimit, 0, 1000);
                addRenderSetting("trianglestats", "počet trojúhelníků v titulku okna", &RenderSettings::triangleStats, 0, 1);
                const std::string csv = links.telemetryOutput.empty() ? "" : ", po skončení měření CSV " + links.telemetryOutput;
                addRenderSetting("telemetry", "měří, kde snímky a kroky logiky tráví čas: souhrn do hlášení" + csv, &RenderSettings::telemetry, 0, 1);
            }
            addSwitch("splitview", "vpravo živá hloubka a mapa stínů, jako klávesa F8", links.splitView);
            addSwitch("fpscounter", "počet snímků za sekundu vlevo nahoře v obraze, pod otevřenou konzolí není vidět", links.fpsCounter);
            if (links.isFullscreen && links.setFullscreen)
            {
                addSwitch("fullscreen", "okno přes celou obrazovku, jako klávesa F11", links.isFullscreen, links.setFullscreen);
            }
            if (links.frameRates)
            {
                table.add({ .name = "show fps", .description = "rychlost kreslení a kroku logiky za poslední sekundu a čím se kreslí" },
                    [this](World&, const CommandArguments&, CommandOutput& out)
                    {
                        const Render::FrameRates rates = links.frameRates();
                        char text[160];
                        std::snprintf(text, sizeof(text), "%.0f snímků/s, snímek %.2f ms, 1%% Low %.0f, 0.1%% Low %.0f",
                                      rates.fps, rates.fps > 0.0 ? 1000.0 / rates.fps : 0.0, rates.low1, rates.low01);
                        out.print(rates.fps > 0.0 ? text : "ještě se nezměřilo, zkus to za sekundu");
                        const LogicTimes logic = links.logicTimes ? links.logicTimes() : LogicTimes{};
                        if (logic.longestMs > 0.0)
                        {
                            std::snprintf(text, sizeof(text), "krok logiky %.2f ms, nejdelší %.2f ms", logic.averageMs, logic.longestMs);
                            out.print(text);
                        }
                        if (links.describeBackend)
                        {
                            out.print(links.describeBackend());
                        }
                    });
            }
        }

        // Prepinac, ktery vykreslovani cte kazdy snimek; nullptr = neni.
        void addSwitch(std::string name, std::string description, std::atomic<bool>* value)
        {
            if (!value)
            {
                return;
            }
            const auto read = [value]()
            {
                return value->load();
            };
            const auto write = [value](bool on)
            {
                *value = on;
            };
            addSwitch(std::move(name), std::move(description), read, write);
        }

        void addSwitch(std::string name, std::string description, std::function<bool()> read, std::function<void(bool on)> write)
        {
            table.addSetting({
                .name = std::move(name),
                .parameters = "on | off | toggle",
                .description = std::move(description),
                .choices = { "on", "off", "toggle" },
                .partOfView = false,
            }, [read](World&) { return std::string(read() ? "on" : "off"); },
                [read, write](World&, const CommandArguments& arguments)
                {
                    bool on = read();
                    const bool valid = arguments.count() == 1 && arguments.flag(0, on);
                    if (valid)
                    {
                        write(on);
                    }
                    return valid;
                });
        }

        void addMeasuringCommands()
        {
            if (links.measure && links.measured)
            {
                table.add({
                    .name = "measure",
                    .parameters = "<sekundy>",
                    .description = "změří rychlost kreslení a kroku logiky za celý úsek, další příkazy počkají;"
                                   " třeba set backend d3d12 && wait 3 && measure 10",
                }, [this](World&, const CommandArguments& arguments, CommandOutput& out) { startMeasuring(arguments, out); });
            }
            if (links.frameRates)
            {
                table.add({ .name = "show frame", .description = "co se kreslí v jednom snímku: příkazy hry a trojúhelníky (ty se set trianglestats on)" },
                    [this](World&, const CommandArguments&, CommandOutput& out)
                    {
                        const Render::FrameRates rates = links.frameRates();
                        out.print("příkazů hry " + std::to_string(rates.drawCommands));
                        if (!rates.trianglesCounted)
                        {
                            out.print("trojúhelníky se nepočítají, zapne to set trianglestats on");
                            return;
                        }
                        out.print("trojúhelníků v záběru " + std::to_string(rates.triangles.trianglesDrawn) + " z "
                                  + std::to_string(rates.triangles.trianglesSubmitted) + " odeslaných");
                    });
            }
            if (links.nextLogLine)
            {
                table.add({ .name = "show log", .parameters = "[počet]", .description = "poslední varování a chyby, bez čísla 20" },
                    [this](World&, const CommandArguments& arguments, CommandOutput& out) { showLog(arguments, out); });
            }
        }

        void startMeasuring(const CommandArguments& arguments, CommandOutput& out)
        {
            constexpr float kShortest = 0.1f;
            constexpr float kLongest = 3600.0f;
            float seconds = 0.0f;
            if (arguments.count() != 1 || !arguments.number(0, seconds) || seconds < kShortest || seconds > kLongest)
            {
                char text[64];
                std::snprintf(text, sizeof(text), "čekám: <sekundy>, %g až %g", kShortest, kLongest);
                out.fail(text);
                return;
            }
            if (std::any_of(jobs.begin(), jobs.end(), [](const Job& job) { return job.measuring != 0; }))
            {
                out.fail("už se měří, počkej na výsledek");
                return;
            }
            ++lastMeasurement;
            running->measuring = lastMeasurement;
            running->measureLeft = seconds + kMeasurementDelay;
            links.measure(lastMeasurement, seconds);
        }

        // Preda vysledek uloze, ktera na nej ceka.
        void finishMeasurement(Job& job, float dt)
        {
            job.measureLeft -= dt;
            const Core::FrameMeasurementResult result = links.measured();
            if (result.id == job.measuring)
            {
                endMeasurement(job, measurementText(result), true);
            }
            else if (job.measureLeft < 0.0f)
            {
                endMeasurement(job, "měření nedoběhlo, kreslení stojí\n", false);
            }
        }

        void endMeasurement(Job& job, const std::string& text, bool succeeded)
        {
            job.measuring = 0;
            job.answer += text;
            job.lastFailed = !succeeded;
            job.failed = job.failed || !succeeded;
            window.print(text);
        }

        std::string measurementText(const Core::FrameMeasurementResult& result) const
        {
            CommandOutput out;
            char text[200];
            std::snprintf(text, sizeof(text), "%.1f s, %u snímků: %.1f snímků/s, snímek %.2f ms, nejdelší %.2f ms, 1%% Low %.0f, 0.1%% Low %.0f",
                          result.seconds, static_cast<unsigned>(result.frames), result.fps, 1000.0 / result.fps, result.longestMs,
                          result.low1, result.low01);
            out.print(text);
            const LogicTimes logic = links.measuredLogic ? links.measuredLogic() : LogicTimes{};
            if (logic.longestMs > 0.0)
            {
                std::snprintf(text, sizeof(text), "krok logiky %.2f ms, nejdelší %.2f ms", logic.averageMs, logic.longestMs);
                out.print(text);
            }
            if (links.describeBackend)
            {
                out.print(links.describeBackend());
            }
            if (links.render && (links.render->vsync || links.render->fpsLimit > 0.0))
            {
                out.print("rychlost může omezovat vsync nebo fpslimit; kolik zvládne karta, ukáže set vsync off a set fpslimit 0");
            }
            return out.text();
        }

        void collectLog()
        {
            constexpr size_t kMostLines = 200;
            std::string line;
            while (links.nextLogLine && links.nextLogLine(line))
            {
                log.push_back(std::move(line));
                if (log.size() > kMostLines)
                {
                    log.pop_front();
                }
            }
        }

        void showLog(const CommandArguments& arguments, CommandOutput& out) const
        {
            uint32_t wanted = 20;
            if (arguments.count() > 1 || (arguments.count() == 1 && !arguments.number(0, wanted)) || wanted == 0)
            {
                out.fail("čekám: [počet], aspoň 1");
                return;
            }
            const size_t shown = (std::min)(size_t(wanted), log.size());
            for (size_t i = log.size() - shown; i < log.size(); ++i)
            {
                out.print("  " + log[i]);
            }
            const uint32_t missed = links.missedLogLines ? links.missedLogLines() : 0;
            if (missed > 0)
            {
                out.print("dalších " + std::to_string(missed) + " se sem nevešlo, jsou v okně s hlášeními");
            }
            if (log.empty())
            {
                out.print("žádné varování ani chyba");
            }
        }

        // Nastaveni vykreslovani; zmena ho spusti znovu, stejna hodnota ne.
        template <typename Value>
        void addRenderSetting(std::string name, std::string description, Value Render::RenderSettings::* member,
                              double smallest, double largest)
        {
            constexpr bool isSwitch = std::same_as<Value, bool>;
            CommandInfo info{ .name = std::move(name), .description = std::move(description), .partOfView = false };
            if (isSwitch)
            {
                info.parameters = "on | off | toggle";
                info.choices = { "on", "off", "toggle" };
            }
            else
            {
                info.parameters = "<" + std::to_string(int(smallest)) + " až " + std::to_string(int(largest)) + ">";
            }
            table.addSetting(std::move(info),
                [this, member](World&)
                {
                    const Value value = links.render->*member;
                    std::ostringstream text;
                    if constexpr (std::same_as<Value, bool>)
                    {
                        text << (value ? "on" : "off");
                    }
                    else
                    {
                        text << value;
                    }
                    return text.str();
                },
                [this, member, smallest, largest](World&, const CommandArguments& arguments)
                {
                    Value wanted = links.render->*member;
                    bool valid = arguments.count() == 1;
                    if constexpr (std::same_as<Value, bool>)
                    {
                        valid = valid && arguments.flag(0, wanted);
                    }
                    else
                    {
                        valid = valid && arguments.number(0, wanted) && double(wanted) >= smallest && double(wanted) <= largest;
                    }
                    if (valid && wanted != links.render->*member)
                    {
                        links.render->*member = wanted;
                        links.changeRender();
                        waitForRendering();
                    }
                    return valid;
                });
        }

        bool changeBackend(const CommandArguments& arguments)
        {
            const std::string name(arguments.text(0));
            if (arguments.count() != 1 || std::find(links.backends.begin(), links.backends.end(), name) == links.backends.end())
            {
                return false;
            }
            const std::string problem = links.changeBackend(name);
            if (!problem.empty())
            {
                window.print(problem);
                running->answer += problem + "\n";
                running->rejected = true;
            }
            else if (links.backendChanges())
            {
                waitForRendering();
            }
            return true;
        }

        void importScene(const CommandArguments& arguments, CommandOutput& out)
        {
            if (arguments.count() != 1)
            {
                out.fail("čekám: <scéna>, nabídka se ukáže při psaní");
                return;
            }
            const std::string name(arguments.text(0));
            window.print("načítám " + name + ", obraz mezitím stojí");
            links.changeScene(name);
            waitForRendering();
        }

        void waitForRendering() noexcept
        {
            renderingChanges = true;
            running->changesRendering = true;
        }

        void help(const CommandArguments& arguments, CommandOutput& out) const
        {
            table.help(allWords(arguments), out);
            if (arguments.count() == 0)
            {
                out.print("Každé set má i show, které hodnotu vypíše. Víc příkazů na řádku odděluje &&.");
                out.print("Ctrl+V vloží ze schránky, Ctrl+C zkopíruje poslední odpověď, Ctrl se šipkou skočí o slovo.");
            }
        }

        static std::vector<std::string> allWords(const CommandArguments& arguments)
        {
            std::vector<std::string> words;
            for (size_t i = 0; i < arguments.count(); ++i)
            {
                words.emplace_back(arguments.text(i));
            }
            return words;
        }

        // Jmeno nastaveni smi mit vic slov ("cursor position"), i v uvozovkach.
        static std::string joined(const CommandArguments& arguments)
        {
            std::string name;
            for (const std::string& word : allWords(arguments))
            {
                name += (name.empty() ? "" : " ") + word;
            }
            return name;
        }

        void reset(World& world, const CommandArguments& arguments, CommandOutput& out)
        {
            const std::string wanted = joined(arguments);
            std::vector<std::string> lines;
            table.forEachSetting(world, [&](const std::string& name, const std::string& value, bool partOfView)
            {
                const auto same = [&name](const StartValue& start) { return start.name == name; };
                const auto start = std::find_if(startValues.begin(), startValues.end(), same);
                const bool chosen = wanted == name || (wanted == "all" && partOfView);
                if (chosen && start != startValues.end() && (start->value != value || wanted == name))
                {
                    lines.push_back("set " + name + " " + start->value);
                }
            });
            if (lines.empty() && wanted != "all")
            {
                out.fail("čekám jméno nastavení nebo all, nabídka se ukáže při psaní");
                return;
            }
            runFirst(lines);
        }

        void copy(World& world, const CommandArguments& arguments, CommandOutput& out)
        {
            const std::string wanted = joined(arguments);
            std::string text = wanted.empty() ? lastAnswer : std::string();
            table.forEachSetting(world, [&](const std::string& name, const std::string& value, bool)
            {
                if (name == wanted)
                {
                    text = "set " + name + " " + value;
                }
            });
            if (text.empty())
            {
                out.fail(wanted.empty() ? "není co kopírovat" : "takové nastavení není");
                return;
            }
            links.copyText(text);
            out.print("ve schránce: " + text);
        }

        static std::string viewFile(const std::string& name)
        {
            return "views/" + name + ".txt";
        }

        void saveView(World& world, const CommandArguments& arguments, CommandOutput& out)
        {
            const std::string name(arguments.text(0));
            if (arguments.count() != 1 || !ConsoleStorage::isFileName(name))
            {
                out.fail("jméno smí mít jen písmena bez diakritiky, číslice, pomlčku a podtržítko");
                return;
            }
            std::vector<std::string> lines;
            table.forEachSetting(world, [&lines](const std::string& setting, const std::string& value, bool partOfView)
            {
                if (partOfView)
                {
                    lines.push_back("set " + setting + " " + value);
                }
            });
            if (!storage.save(viewFile(name), lines))
            {
                out.fail("pohled nejde uložit");
                return;
            }
            table.setChoices("load view", storage.names("views"));
            out.print("uloženo, vrátí ho load view " + name);
        }

        void orderScreenshot(const CommandArguments& arguments, CommandOutput& out)
        {
            const std::string name(arguments.text(0));
            if (arguments.count() > 1 || (!name.empty() && !ConsoleStorage::isFileName(name)))
            {
                out.fail("jméno smí mít jen písmena bez diakritiky, číslice, pomlčku a podtržítko");
                return;
            }
            window.setOpen(false);
            shot = Shot::Delayed;
            shotName = name;
            shotDelay = kScreenshotDelay;
        }

        void advanceScreenshot(float dt)
        {
            constexpr float kLongestWriting = 20.0f;   // s; pak konzole prestane cekat
            shotDelay -= dt;
            if (shotDelay < -kLongestWriting)
            {
                window.print("snímek se pořád neuložil, příkazy na něj už nečekají");
                shot = Shot::None;
                return;
            }
            if (shot == Shot::Delayed && shotDelay <= 0.0f && links.requestScreenshot(shotName))
            {
                shot = Shot::Writing;
            }
            else if (shot == Shot::Writing && links.screenshotDone())
            {
                shot = Shot::None;
            }
        }

        // ---- zkratky ----

        bool bind(std::string name, std::string commands)
        {
            const Input::KeyMap key = Input::keyFromName(name);
            if (key == Input::KEY_UNKNOWN)
            {
                return false;
            }
            std::erase_if(bindings, [key](const Shortcut& one) { return Input::keyFromName(one.name) == key; });
            bindings.push_back({ .name = std::move(name), .commands = std::move(commands) });
            return true;
        }

        // Klavesu ze zkratky dostane i hra; at uzivatel vi, co jeste udela.
        void warnAboutGameKey(const std::string& name, CommandOutput& out) const
        {
            const Input::KeyMap wanted = Input::keyFromName(name);
            for (const CommandHintLine& described : table.describedKeys())
            {
                for (const std::string& word : splitCommandLine(described.text))
                {
                    if (Input::keyFromName(word) == wanted)
                    {
                        out.print("pozor, " + word + " má i jiný význam: " + described.description);
                    }
                }
            }
        }

        bool addAlias(const std::string& name, const std::string& commands)
        {
            const auto same = [&name](const Shortcut& one) { return one.name == name; };
            if (std::erase_if(aliases, same) > 0)
            {
                table.remove(name);
            }
            const bool oneWord = quotedWord(name) == name && !name.starts_with('#');
            if (!oneWord || table.isTaken(name))
            {
                return false;
            }
            table.add({ .name = name, .description = commands },
                [this, commands](World&, const CommandArguments&, CommandOutput&) { runFirst({ commands }); });
            aliases.push_back({ .name = name, .commands = commands });
            return true;
        }

        std::vector<std::string> shortcutLines() const
        {
            std::vector<std::string> lines;
            for (const Shortcut& alias : aliases)
            {
                lines.push_back("alias " + alias.name + " \"" + alias.commands + "\"");
            }
            for (const Shortcut& binding : bindings)
            {
                lines.push_back("bind " + binding.name + " \"" + binding.commands + "\"");
            }
            return lines;
        }

        void saveShortcuts(CommandOutput& out)
        {
            if (storage.enabled() && !storage.save(kShortcutFile, shortcutLines()))
            {
                out.print("platí, ale jen do konce programu: nejde to uložit");
            }
        }

        bool addShortcut(const std::vector<std::string>& words)
        {
            if (words.size() != 3)
            {
                return false;
            }
            if (words[0] == "bind")
            {
                return bind(words[1], words[2]);
            }
            return words[0] == "alias" && addAlias(words[1], words[2]);
        }

        void loadShortcuts()
        {
            for (const std::string& line : storage.load(kShortcutFile))
            {
                if (!addShortcut(splitCommandLine(line)))
                {
                    Core::Log::warning("konzole: zkratku nejde pouzit: %s", line.c_str());
                }
            }
        }

        void runBoundKeys(const Input::Keyboard& keys)
        {
            for (const Shortcut& binding : bindings)
            {
                if (keys.wasPressed(Input::keyFromName(binding.name)))
                {
                    window.print("> " + binding.commands);
                    submit(binding.commands);
                }
            }
        }

        void loadHistory()
        {
            constexpr size_t kLongest = 1000;   // radku v souboru; konzole jich pouzije min
            std::vector<std::string> lines = storage.load(kHistoryFile);
            if (lines.size() > kLongest)
            {
                lines.erase(lines.begin(), lines.end() - ptrdiff_t(kLongest / 2));
                storage.save(kHistoryFile, lines);
            }
            window.setHistory(std::move(lines));
        }

        // ---- ulohy ----

        static void append(std::deque<Command>& commands, std::string_view line)
        {
            if (line.starts_with('#'))
            {
                return;
            }
            bool first = true;
            for (std::string& text : splitCommands(line))
            {
                commands.push_back({ .text = std::move(text), .afterSuccess = !first });
                first = false;
            }
        }

        void submit(std::string_view line, std::optional<uint32_t> number = std::nullopt)
        {
            Job job;
            job.number = number;
            append(job.commands, line);
            jobs.push_back(std::move(job));
        }

        // Radky se provedou hned po prikazu, ktery prave bezi, pred zbytkem jeho ulohy.
        // stopOnFailure = prvni neuspech preskoci i dalsi radky.
        void runFirst(const std::vector<std::string>& lines, bool stopOnFailure = false)
        {
            std::deque<Command> commands;
            for (const std::string& line : lines)
            {
                append(commands, line);
            }
            for (Command& command : commands)
            {
                command.afterSuccess = command.afterSuccess || stopOnFailure;
            }
            running->commands.insert(running->commands.begin(), commands.begin(), commands.end());
        }

        bool isBlocked(const Job& job) const noexcept
        {
            return shot != Shot::None || renderingChanges || job.wait > 0.0f || job.measuring != 0;
        }

        void runNext(World& world, Job& job)
        {
            constexpr uint32_t kMostCommands = 2000;   // alias, ktery vola sam sebe
            const Command command = std::move(job.commands.front());
            job.commands.pop_front();
            if (command.afterSuccess && job.lastFailed)
            {
                return;
            }
            CommandOutput out;
            ++job.executed;
            if (job.executed > kMostCommands)
            {
                out.fail("příliš mnoho příkazů, nejspíš se volají dokola");
                job.commands.clear();
            }
            else
            {
                running = &job;
                table.run(world, command.text, out);
                running = nullptr;
            }
            const bool rejected = std::exchange(job.rejected, false);
            job.lastFailed = out.failed() || rejected;
            job.failed = job.failed || job.lastFailed;
            if (job.changesRendering)
            {
                job.whenChanged = out.text();
            }
            else if (!out.text().empty())
            {
                window.print(out.text());
                job.answer += out.text();
            }
        }

        void finish(const Job& job)
        {
            if (!job.answer.empty() && !job.number)
            {
                lastAnswer = job.answer.substr(0, job.answer.find_last_not_of('\n') + 1);
            }
            if (!job.number)
            {
                return;
            }
            const std::string number = std::to_string(*job.number);
            std::string whole;
            std::istringstream lines(job.answer);
            std::string line;
            while (std::getline(lines, line))
            {
                Core::Log::info("konzole: %s", line.c_str());
                whole += number + ": " + line + "\n";
            }
            if (job.failed)
            {
                Core::Log::warning("konzole: prikaz na radku %s se nepovedl", number.c_str());
            }
            if (links.answer)
            {
                links.answer(whole + number + (job.failed ? " failed\n" : " ok\n"));
            }
        }

        // Provede, co jde; nejvys par prikazu za krok, aby dlouhy soubor nezdrzel logiku.
        void runJobs(World& world, float dt)
        {
            constexpr int kCommandsPerStep = 16;
            int left = kCommandsPerStep;
            for (Job& job : jobs)
            {
                job.wait -= dt;
                if (job.measuring != 0)
                {
                    finishMeasurement(job, dt);
                }
            }
            runWaitingJobs(world, left);
            const auto fromOutside = [](const Job& job) { return job.number.has_value(); };
            while (links.nextLine && left > 0 && !quit && std::none_of(jobs.begin(), jobs.end(), fromOutside))
            {
                if (!takeOutsideLine())
                {
                    break;
                }
                --left;
                runWaitingJobs(world, left);
            }
        }

        void runWaitingJobs(World& world, int& left)
        {
            for (auto job = jobs.begin(); job != jobs.end();)
            {
                while (left > 0 && !quit && !isBlocked(*job) && !job->commands.empty())
                {
                    runNext(world, *job);
                    --left;
                }
                if (!job->commands.empty() || (isBlocked(*job) && !quit))
                {
                    ++job;
                    continue;
                }
                finish(*job);
                job = jobs.erase(job);
            }
        }

        bool takeOutsideLine()
        {
            CommandLine line;
            if (!links.nextLine(line))
            {
                return false;
            }
            window.print("> " + line.text);
            Core::Log::info("konzole> %s", line.text.c_str());
            if (!line.readable)
            {
                const std::string problem = "řádek není v UTF-8";
                window.print(problem);
                jobs.push_back({ .number = line.number, .answer = problem + "\n", .failed = true });
                return true;
            }
            submit(line.text, line.number);
            return true;
        }

        // ---- napoveda ----

        static std::vector<std::string> hintLines(const std::vector<CommandHintLine>& lines)
        {
            std::vector<std::string> written;
            for (const CommandHintLine& line : lines)
            {
                written.push_back(line.text + "\t" + line.description);
            }
            return written;
        }

        // Napoveda vedle vypisu; sede v radku je, co by pridal Tab.
        void updateHint(World& world)
        {
            if (!window.isOpen())
            {
                return;
            }
            const CommandHint hint = table.hint(world, window.input());
            const std::string& line = window.input();
            const std::string_view selected = window.selectedOption();
            const std::string completed = selected.empty() ? hint.completed : withLastWord(line, selected);
            ConsoleHint shown;
            shown.facts = hintLines(hint.facts);
            shown.options = hintLines(hint.options);
            if (completed.starts_with(line))
            {
                shown.completion = completed.substr(line.size());
            }
            window.setHint(std::move(shown));
        }

        // Co po konzoli chce okenko (Console::step).
        struct Actions
        {
            GameConsole& console;
            World& world;

            void submit(const std::string& line)
            {
                console.storage.save(kHistoryFile, { line }, true);
                console.submit(line);
            }

            std::string complete(const std::string& line)
            {
                return console.table.hint(world, line).completed;
            }

            std::string choose(const std::string& line, std::string_view option)
            {
                return withLastWord(line, option);
            }

            void copy()
            {
                if (console.links.copyText && !console.lastAnswer.empty())
                {
                    console.links.copyText(console.lastAnswer);
                }
            }
        };

    public:

        // views = kudy se obsah konzole dostane k vykreslovani; GameConsole je
        // jejich jediny zapisovatel a musi ji prezit.
        GameConsole(Render::ConsoleViewBuffer& views, Input::KeyMap toggleKey, ConsoleLinks wantedLinks = {})
            : views(views)
            , window(toggleKey)
            , links(std::move(wantedLinks))
            , storage(links.folder)
        {
            addOwnCommands();
            loadHistory();
            window.print("Příkazy vypíše show help. "
                         "Šipka dolů vybírá z nabídky a Enter zvolí, Tab doplní, šipka nahoru vrací napsané, "
                         "PageUp a PageDown posouvají výpis, Esc zavře.");
        }

        GameConsole(const GameConsole&) = delete;
        GameConsole& operator=(const GameConsole&) = delete;

        // Hra se vymenila: zapomene jeji prikazy a vychozi hodnoty. Zkratky, vypis,
        // historie a rozdelane radky zustanou. Potom zase commands a begin.
        void forgetGame()
        {
            table = {};
            startValues.clear();
            addOwnCommands();
        }

        // Nabidka prikazu import.
        void offerScenes(std::vector<std::string> names)
        {
            table.setChoices("import", std::move(names));
        }

        // Sem hra prida sve prikazy (pred begin).
        CommandTable<World>& commands() noexcept
        {
            return table;
        }

        // Jednou za hru, az pridala prikazy a world ma pocatecni stav: zapamatuje
        // si vychozi hodnoty (reset). Poprve nacte ulozene zkratky, po vymene hry
        // vrati ty, ktere platily.
        void begin(World& world)
        {
            std::vector<std::string> names;
            table.forEachSetting(world, [&](const std::string& name, const std::string& value, bool partOfView)
            {
                startValues.push_back({ .name = name, .value = value, .partOfView = partOfView });
                names.push_back(name);
            });
            table.setChoices("copy", names);
            names.insert(names.begin(), "all");
            table.setChoices("reset", names);
            if (!std::exchange(shortcutsLoaded, true))
            {
                loadShortcuts();
                return;
            }
            for (const Shortcut& alias : std::exchange(aliases, {}))
            {
                if (!addAlias(alias.name, alias.commands))
                {
                    Core::Log::warning("konzole: alias %s tu nejde pouzit, jmeno uz patri prikazu", alias.name.c_str());
                }
            }
        }

        const Console& console() const noexcept
        {
            return window;
        }

        // Jeden krok, po zmrazeni vstupu a pred krokem hry. Otevrena konzole
        // vstup hre zataji.
        void step(World& world, Input::InputState& input, float dt)
        {
            if (!window.isOpen())
            {
                runBoundKeys(input.keyboard);
            }
            constexpr uint32_t kPageRows = 10;   // nez se panel poprve nakresli
            Actions actions{ .console = *this, .world = world };
            window.step(input, actions,
                        links.feedback ? links.feedback->mostScrolled.load() : 0,
                        links.feedback ? links.feedback->pageRows.load() : kPageRows);
            if (shot != Shot::None)
            {
                advanceScreenshot(dt);
            }
            collectLog();
            runJobs(world, dt);
            if (window.isOpen() != openBefore)
            {
                openBefore = window.isOpen();
                if (links.openChanged)
                {
                    links.openChanged(openBefore);
                }
            }
            updateHint(world);
            publish();
        }

        // Preda obsah vykreslovani, kdyz se zmenil.
        void publish() noexcept
        {
            if (window.takeView(views.get_write_buffer()))
            {
                views.publish();
            }
        }

        // Vykreslovani zacina znovu a obsah konzole jeste nevidelo.
        void renderingRestarted() noexcept
        {
            window.markChanged();
            publish();
        }

        // Pozadovana zmena vykreslovani skoncila; message pro uzivatele.
        void renderingChanged(bool succeeded, std::string_view message)
        {
            renderingChanges = false;
            for (Job& job : jobs)
            {
                if (job.measuring != 0)
                {
                    endMeasurement(job, "měření přerušila změna vykreslování\n", false);
                }
                if (std::exchange(job.changesRendering, false))
                {
                    if (succeeded)
                    {
                        window.print(job.whenChanged);
                        job.answer += job.whenChanged;
                    }
                    job.answer += std::string(message) + "\n";
                    job.failed = job.failed || !succeeded;
                    job.lastFailed = !succeeded;
                }
            }
            window.print(message);
        }

        // Nekdo napsal quit.
        bool quitRequested() const noexcept
        {
            return quit;
        }
    };

}
