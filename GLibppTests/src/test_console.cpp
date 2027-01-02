// Konzole hry (Funkce-77, Funkce-100): mereni useku, hlaseni, napoveda a
// pocitadlo snimku. Bez okna; mereni dostava vymyslene casy a hostitele
// zastupuji funkce v ConsoleLinks.

#define NOMINMAX          // jinak makra min/max z windows.h rozbiji std::min/std::max
#include <windows.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <deque>
#include <string>
#include <utility>
#include <vector>

#include "ConsoleLog.h"
#include "ConsoleView.h"
#include "FpsCounter.h"
#include "FrameMeasurement.h"
#include "GameConsole.h"
#include "GuardedBackendDIB.h"
#include "InputState.h"
#include "ResourceManager.h"

#include "TestRunner.h"

namespace
{

    namespace Assets = GLibpp::Assets;
    namespace Core = GLibpp::Core;
    namespace Host = GLibpp::Host;
    namespace Input = GLibpp::Input;
    namespace Render = GLibpp::Render;
    using GLibppTests::check;

    struct World
    {
        float detail = 0.5f;
        bool light = true;
    };

    // Konzole, ktera cte prikazy z lines a odpovedi pise do answers.
    struct Rig
    {
        World world;
        Input::InputState input;
        Render::ConsoleViewBuffer views;
        std::deque<std::string> lines;
        std::string answers;
        uint32_t lineNumber = 0;
        uint32_t measuredId = 0;
        double measuredSeconds = 0.0;
        Core::FrameMeasurementResult result;
        Host::ConsoleLog log;
        std::atomic<bool> fpsCounter{ false };
        bool fullscreen = false;
        int fullscreenChanges = 0;
        std::string scene;   // co chtel import
        Host::GameConsole<World> console;

        Rig() : console(views, Input::KEY_F1, links())
        {
            console.commands().addVariable("detail", "podrobnost",
                [](World& state) -> float& { return state.detail; }, 0.05f, 1.0f);
            console.commands().addVariable("light", "svetlo", [](World& state) -> bool& { return state.light; });
            console.begin(world);
        }

        Host::ConsoleLinks links()
        {
            Host::ConsoleLinks wanted;
            wanted.nextLine = [this](Host::CommandLine& line)
            {
                if (lines.empty())
                {
                    return false;
                }
                line.text = lines.front();
                line.number = ++lineNumber;
                line.readable = true;
                lines.pop_front();
                return true;
            };
            wanted.answer = [this](std::string text) { answers += text; };
            wanted.measure = [this](uint32_t id, double seconds)
            {
                measuredId = id;
                measuredSeconds = seconds;
            };
            wanted.measured = [this]() { return result; };
            wanted.nextLogLine = [this](std::string& line) { return log.next(line); };
            wanted.missedLogLines = [this]() { return log.missed(); };
            wanted.fpsCounter = &fpsCounter;
            wanted.changeScene = [this](const std::string& name) { scene = name; };
            wanted.isFullscreen = [this]() { return fullscreen; };
            wanted.setFullscreen = [this](bool wantedState)
            {
                fullscreen = wantedState;
                ++fullscreenChanges;
            };
            return wanted;
        }

        // Provede prikazy a vrati, co na ne konzole odpovedela.
        std::string run(std::vector<std::string> commands, int steps = 4)
        {
            answers.clear();
            for (std::string& command : commands)
            {
                lines.push_back(std::move(command));
            }
            for (int i = 0; i < steps; ++i)
            {
                console.step(world, input, 0.02f);
            }
            return answers;
        }
    };

    bool contains(const std::string& text, const std::string& part)
    {
        return text.find(part) != std::string::npos;
    }

    bool isNear(double value, double expected, double tolerance)
    {
        return std::abs(value - expected) <= tolerance;
    }

    void testMeasurement()
    {
        Core::FrameMeasurement measurement;
        check(!measurement.isRunning(), "mereni: bez pozadavku nebezi");

        // 1000 snimku: 980 po 5 ms a 20 po 20 ms = 5,3 s
        measurement.start(7, 5.3 - 1e-6, 100.0);
        double now = 100.0;
        uint32_t added = 0;
        bool finished = false;
        while (!finished && added < 2000)
        {
            const bool slow = added % 50 == 49;
            now += slow ? 0.020 : 0.005;
            ++added;
            finished = measurement.add(now);
        }
        const Core::FrameMeasurementResult& result = measurement.result();
        check(finished && added == 1000 && !measurement.isRunning() && result.id == 7 && result.frames == 1000,
            "mereni: skonci, az usek uplyne, a zapocita vsechny snimky");
        check(isNear(result.fps, 1000.0 / 5.3, 0.01) && isNear(result.seconds, 5.3, 1e-6) && isNear(result.longestMs, 20.0, 1e-6),
            "mereni: prumer a nejdelsi snimek jsou za cely usek");
        check(isNear(result.low1, 50.0, 0.2) && isNear(result.low01, 50.0, 0.2), "mereni: 1% a 0,1% Low odpovidaji pomalym snimkum");

        measurement.start(8, 0.5, now);
        finished = measurement.add(now + 1.0);
        check(finished && measurement.result().id == 8 && measurement.result().frames == 1 && isNear(measurement.result().low1, 1.0, 1e-6),
            "mereni: nove zacina od nuly a snimek delsi nez nejvyssi sloupec se pocita presne");
    }

    void testMeasureCommand()
    {
        Rig rig;
        std::string answer = rig.run({ "measure 10 && set light off", "set detail 1" });
        check(answer.empty() && rig.measuredId == 1 && rig.measuredSeconds == 10.0 && rig.world.light && rig.world.detail == 0.5f,
            "measure: pozada o mereni a dalsi prikazy pockaji");

        rig.result = { .id = 99, .frames = 1, .seconds = 1.0, .fps = 1.0, .low1 = 1.0, .low01 = 1.0, .longestMs = 1.0 };
        check(rig.run({}).empty() && rig.world.light, "measure: cizi vysledek neprijme");

        rig.result = { .id = 1, .frames = 2000, .seconds = 10.0, .fps = 200.0, .low1 = 180.0, .low01 = 150.0, .longestMs = 9.0 };
        answer = rig.run({});
        check(contains(answer, "200.0 snímků/s") && contains(answer, "1% Low 180") && contains(answer, "1 ok"), "measure: odpoved nese namerena cisla");
        check(!rig.world.light && rig.world.detail == 1.0f, "measure: po vysledku pokracuji dalsi prikazy");

        rig.run({ "measure 10 && set light on" });
        rig.console.renderingChanged(true, "");
        answer = rig.run({});
        check(contains(answer, "přerušila") && contains(answer, "failed") && !rig.world.light,
            "measure: zmena vykreslovani mereni ukonci jako neuspech");

        rig.run({ "measure 1" });
        answer = rig.run({}, 320);   // 6,4 s bez vysledku
        check(contains(answer, "nedoběhlo") && contains(answer, "failed"), "measure: bez vysledku neceka navzdy");
        check(contains(rig.run({ "measure" }), "failed") && contains(rig.run({ "measure 3601" }), "failed"), "measure: bez platneho casu neuspeje");
    }

    void testLogicTimes()
    {
        Host::LogicTimeWindow window;
        window.add(0.0, 0.5);          // pred merenim
        window.startMeasuring(1.0);
        window.add(10.0, 10.002);
        window.add(10.5, 10.506);
        window.add(11.0, 11.9);        // usek uz skoncil
        const Host::LogicTimes times = window.measured();
        check(isNear(times.averageMs, 4.0, 1e-6) && isNear(times.longestMs, 6.0, 1e-6), "measure: kroky logiky jen ze zadaneho useku");
        window.startMeasuring(1.0);
        check(window.measured().longestMs == 0.0, "measure: dalsi usek logiky zacina od nuly");
    }

    void testLog()
    {
        Rig rig;
        rig.log.add(Core::LogLevel::Info, "bezna zprava");
        for (int i = 1; i <= 30; ++i)
        {
            rig.log.add(i % 2 == 0 ? Core::LogLevel::Warning : Core::LogLevel::Error, "problem " + std::to_string(i) + ".");
        }
        const std::string answer = rig.run({ "show log" });
        check(contains(answer, "problem 30.") && contains(answer, "problem 11.") && !contains(answer, "problem 10."), "show log: poslednich dvacet");
        check(contains(rig.run({ "show log 0" }), "failed"), "show log: nula radku neni platny pocet");
        check(!contains(rig.run({ "show log 100" }), "bezna zprava"), "show log: jen varovani a chyby");
        const std::string two = rig.run({ "show log 2" });
        check(contains(two, "problem 29.") && !contains(two, "problem 28."), "show log: kolik si clovek rekne");

        for (int i = 0; i < 1000; ++i)
        {
            rig.log.add(Core::LogLevel::Error, "zaplava");
        }
        check(rig.log.missed() > 0 && contains(rig.run({ "show log 1" }), "se sem nevešlo"), "show log: prizna, co se neveslo");
    }

    void testHelpAndValues()
    {
        Rig rig;
        const std::string wanted = rig.run({ "show help" }).substr(3);
        check(contains(wanted, "measure <sekundy>") && contains(rig.run({ "help" }), "measure <sekundy>") && contains(rig.run({ "?" }), "measure <sekundy>"),
            "napoveda: help a ? delaji totez co show help");
        check(!contains(wanted, "  help "), "napoveda: help se sam nevypisuje");
        check(contains(rig.run({ "help detail" }), "set detail <0.05 až 1>"), "napoveda: meze desetinneho cisla jsou ciste");
        check(contains(rig.run({ "help light" }), "set light on | off | toggle"), "napoveda: prepinac ukazuje i toggle");

        rig.run({ "set fpscounter on" });
        const bool on = rig.fpsCounter;
        rig.run({ "set fpscounter toggle" });
        check(on && !rig.fpsCounter, "fpscounter: prikaz prepina pocitadlo");

        rig.run({ "set fullscreen on" });
        const bool whole = rig.fullscreen;
        rig.run({ "set fullscreen toggle" });
        check(whole && !rig.fullscreen && rig.fullscreenChanges == 2, "cela obrazovka: prikaz zapne a prepne zpatky");
        rig.run({ "set fullscreen mozna" });
        check(rig.fullscreenChanges == 2, "cela obrazovka: neplatna hodnota okno nemeni");
    }

    // Nastaveni v nabidce rekne svou hodnotu driv, nez ho hrac vybere.
    void testValuesInOptions()
    {
        struct World
        {
            float range = 600.0f;
            std::string mode = "rock";
        };
        World world;
        Host::CommandTable<World> commands;
        commands.addVariable("terrain range", "dosah", [](World& w) -> float& { return w.range; }, 0.0, 3000.0);
        commands.addSetting({ .name = "terrain mode", .parameters = "rock | none", .description = "povrch", .choices = { "rock", "none" } },
            [](World& w) { return w.mode; },
            [](World& w, const Host::CommandArguments& arguments) { w.mode = arguments.text(0); return true; });
        commands.add({ .name = "terrain rebuild", .description = "znovu" },
            [](World&, const Host::CommandArguments&, Host::CommandOutput&) {});
        const auto describedAs = [&](const char* line, const char* option)
        {
            for (const Host::CommandHintLine& found : commands.hint(world, line).options)
            {
                if (found.text == option)
                {
                    return found.description;
                }
            }
            return std::string("(chybi)");
        };
        const std::string before = describedAs("set terrain ", "range");
        world.range = 250.0f;
        const std::string after = describedAs("set terrain ra", "range");
        check(before.find("600") != std::string::npos && after.find("250") != std::string::npos
              && after.find("600") == std::string::npos && after.find("dosah") != std::string::npos,
              "nabidka: u nastaveni je soucasna hodnota i popis (" + before + " | " + after + ")");
        check(describedAs("terrain ", "rebuild") == "znovu", "nabidka: prikaz bez hodnoty ma jen popis");
        check(!describedAs("set terrain mode ", "rock").empty() && describedAs("set terrain mode ", "none").empty(),
              "nabidka: z vyctu hodnot je oznacena ta nastavena");
    }

    void testImport()
    {
        Rig rig;
        check(rig.run({ "import" }).find("failed") != std::string::npos && rig.scene.empty(), "import: bez jmena sceny nic nezada");
        rig.run({ "alias tma \"set light off\"", "bind F2 tma" });
        check(rig.run({ "import nova && set detail 0.1", "set detail 0.2" }).empty() && rig.scene == "nova" && rig.world.detail != 0.1f,
            "import: zada scenu a dalsi prikazy i radky cekaji na vysledek");

        // hostitel nacetl jinou hru: jine prikazy i vychozi hodnoty
        rig.world = World{ .detail = 0.7f };
        rig.console.forgetGame();
        rig.console.commands().addVariable("detail", "podrobnost", [](World& state) -> float& { return state.detail; }, 0.05f, 1.0f);
        rig.console.commands().addVariable("tone", "jina hra", [](World& state) -> bool& { return state.light; });
        rig.console.offerScenes({ "nova", "stara" });
        rig.console.begin(rig.world);
        rig.console.renderingChanged(true, "hotovo");
        const std::string answers = rig.run({}, 8);
        check(answers.find(" ok") != std::string::npos, "import: cekajici radky pokracuji v nove hre");
        check(rig.world.detail == 0.2f, "import: prikazy za vymenou meni stav nove hry");
        rig.run({ "reset detail" });
        check(rig.world.detail == 0.7f, "import: reset vraci vychozi hodnotu nove hry");
        check(rig.run({ "set light off" }).find("failed") != std::string::npos, "import: prikaz stare hry uz neni");
        check(rig.run({ "show help tma" }).find("tma") != std::string::npos, "import: alias vymenu prezije");
    }

    void testFpsCounter()
    {
        Assets::ResourceManager resources;
        Assets::FontData data;
        data.atlas = Assets::TextureData{ .width = 1, .height = 1, .pixels = { 0xFFFFFFFFu } };
        data.lineHeight = 10.0f;
        for (char32_t character = U' '; character <= U'z'; ++character)
        {
            const float width = character == U' ' ? 0.0f : 6.0f;
            data.glyphs.push_back({ .character = character, .width = width, .height = 8.0f, .advance = 7.0f, .u1 = 1.0f, .v1 = 1.0f });
        }
        const Assets::Font* const font = resources.fontRegister(std::move(data));
        check(font != nullptr, "fpscounter: pismo pro test");
        if (!font)
        {
            return;
        }

        struct Recorder
        {
            size_t calls = 0;
            size_t quads = 0;
            float right = 0.0f;
            float bottom = 0.0f;

            Render::DrawingState createDrawingState() const
            {
                return {};
            }

            void drawQuads(const Render::DrawingState&, const Render::OverlayQuad* drawn, uint32_t count)
            {
                ++calls;
                quads += count;
                for (uint32_t i = 0; i < count; ++i)
                {
                    right = (std::max)(right, drawn[i].right);
                    bottom = (std::max)(bottom, drawn[i].bottom);
                }
            }
        };
        Render::FpsCounter counter(*font);
        Recorder recorder;
        counter.draw(recorder, {}, Render::Viewport{ 0, 0, 640, 480 }, 199.7);
        check(recorder.calls == 2 && recorder.quads == 1 + 6, "fpscounter: podklad a text \"200 FPS\"");
        check(recorder.right < 100.0f && recorder.bottom < 50.0f, "fpscounter: lezi v levem hornim rohu");
        counter.draw(recorder, {}, Render::Viewport{ 0, 0, 640, 480 }, 60.0);
        check(recorder.quads == 7 + 1 + 5, "fpscounter: dalsi snimek zacina znovu");
    }

}

void GLibppTests::runConsoleTests()
{
    section("Konzole hry");
    testMeasurement();
    testMeasureCommand();
    testLogicTimes();
    testLog();
    testHelpAndValues();
    testValuesInOptions();
    testFpsCounter();
    testImport();
}
