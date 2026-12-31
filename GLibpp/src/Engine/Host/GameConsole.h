#pragma once

#include "Commands.h"
#include "Console.h"
#include "ConsoleView.h"
#include "InputState.h"
#include "Log.h"

#include <cstddef>
#include <functional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace GLibpp::Host
{

    // Cim konzole saha do hostitele; prazdna funkce = nejde to. Vola je vlakno logiky.
    struct ConsoleLinks
    {
        // dalsi radek prikazu zvenku; false = zadny neceka
        std::function<bool(std::string& line)> nextLine;

        // pozada o snimek obrazu (prazdne jmeno = podle casu); false = ted to nejde, zkusit znovu
        std::function<bool(const std::string& name)> requestScreenshot;

        // je posledni snimek na disku?
        std::function<bool()> screenshotDone;

        // Vymena backendu za behu (Engine-33): co jde vybrat, co bezi, a pozadavek
        // na vymenu po tomto kroku; vrati prazdny text, nebo proc to nejde.
        std::vector<std::string> backends;
        std::function<std::string()> currentBackend;
        std::function<std::string(const std::string& name)> changeBackend;
    };

    // Konzole hry nad stavem World: spojuje okenko (Console) s prikazy hry
    // (CommandTable) a pridava vlastni prikazy show help, save screenshot,
    // clear, quit a wait. Radky zvenku (ConsoleLinks::nextLine) provadi po rade a
    // odpovedi navic hlasi do Core::Log; save screenshot a wait dalsi z nich pozdrzi.
    // Cela patri vlaknu logiky.
    template <typename World>
    class GameConsole
    {
        Render::ConsoleViewBuffer& views;
        Console window;
        CommandTable<World> table;
        ConsoleLinks links;
        bool quit = false;

        // Snimek ma ukazat stav po predchozich prikazech, a ten se kresli az o par kroku pozdeji.
        static constexpr float kScreenshotDelay = 0.25f;   // s
        enum class Shot { None, Delayed, Writing };
        Shot shot = Shot::None;
        std::string shotName;
        float shotDelay = 0.0f;
        float wait = 0.0f;      // s, prikaz wait

        void addOwnCommands()
        {
            table.describeCategory("set", "změní nastavení");
            table.describeCategory("show", "vypíše hodnotu nebo nápovědu");
            table.describeCategory("save", "uloží do souboru");
            table.add({ .name = "show help", .parameters = "[příkaz]", .description = "seznam příkazů" },
                [this](World&, const CommandArguments& arguments, CommandOutput& out) { help(arguments, out); });
            if (links.requestScreenshot)
            {
                table.add({
                    .name = "save screenshot",
                    .parameters = "[jméno]",
                    .description = "zavře konzoli a uloží obraz, hloubku a mapu stínů jako PNG",
                }, [this](World&, const CommandArguments& arguments, CommandOutput& out) { orderScreenshot(arguments, out); });
            }
            if (links.nextLine)
            {
                table.add({ .name = "wait", .parameters = "sekundy", .description = "pozdrží další příkazy ze souboru" },
                    [this](World&, const CommandArguments& arguments, CommandOutput& out)
                    {
                        if (!arguments.number(0, wait))
                        {
                            out.print("čekám: sekundy");
                        }
                    });
            }
            if (links.changeBackend)
            {
                addBackendCommands();
            }
            table.add({ .name = "clear", .description = "smaže výpis konzole" },
                [this](World&, const CommandArguments&, CommandOutput&) { window.clear(); });
            table.add({ .name = "quit", .description = "ukončí program" },
                [this](World&, const CommandArguments&, CommandOutput&) { quit = true; });
        }

        void addBackendCommands()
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
            table.add({
                .name = "set backend",
                .parameters = names,
                .description = "přepne vykreslování za běhu, hra zůstane, jak je",
                .choices = links.backends,
            }, [this, names](World&, const CommandArguments& arguments, CommandOutput& out)
            {
                if (arguments.count() != 1)
                {
                    out.print("čekám: " + names);
                    return;
                }
                const std::string name(arguments.text(0));
                const std::string problem = links.changeBackend(name);
                out.print(problem.empty() ? "přepínám vykreslování na " + name : problem);
            });
            table.add({ .name = "show backend", .description = "čím se kreslí" },
                [this](World&, const CommandArguments&, CommandOutput& out)
                {
                    out.print("backend = " + links.currentBackend());
                });
        }

        void help(const CommandArguments& arguments, CommandOutput& out) const
        {
            std::vector<std::string> beginning;
            for (size_t i = 0; i < arguments.count(); ++i)
            {
                beginning.emplace_back(arguments.text(i));
            }
            table.help(beginning, out);
            if (beginning.empty())
            {
                out.print("Současnou hodnotu každého set vypíše show, třeba set speed 5 a show speed.");
            }
        }

        // Napoveda vedle vypisu, radek = "text TAB popis".
        void updateHint(World& world)
        {
            if (!window.isOpen())
            {
                return;
            }
            const CommandHint hint = table.hint(world, window.input());
            std::string lines;
            for (const CommandHintLine& line : hint.lines)
            {
                lines += line.text + "\t" + line.description + "\n";
            }
            const bool adds = hint.completed.size() > window.input().size() && hint.completed.starts_with(window.input());
            window.setHint(std::move(lines), adds ? hint.completed.substr(window.input().size()) : std::string());
        }

        void orderScreenshot(const CommandArguments& arguments, CommandOutput& out)
        {
            const std::string name(arguments.text(0));
            for (const char c : name)
            {
                const bool letterOrDigit = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
                if (!letterOrDigit && c != '-' && c != '_')
                {
                    out.print("jméno smí mít jen písmena bez diakritiky, číslice, pomlčku a podtržítko");
                    return;
                }
            }
            if (shot != Shot::None)
            {
                out.print("předchozí snímek se ještě ukládá");
                return;
            }
            window.setOpen(false);
            shot = Shot::Delayed;
            shotName = name;
            shotDelay = kScreenshotDelay;
        }

        void advanceScreenshot(float dt)
        {
            shotDelay -= dt;
            if (shot == Shot::Delayed && shotDelay <= 0.0f && links.requestScreenshot(shotName))
            {
                shot = Shot::Writing;
            }
            else if (shot == Shot::Writing && links.screenshotDone())
            {
                shot = Shot::None;
            }
        }

        // Prikazy zvenku. Nejvys par za krok, aby dlouhy soubor nezdrzel logiku.
        void runOutsideLines(World& world, float dt)
        {
            constexpr int kLinesPerStep = 16;
            wait -= dt;
            std::string line;
            for (int i = 0; i < kLinesPerStep; ++i)
            {
                if (quit || shot != Shot::None || wait > 0.0f || !links.nextLine(line))
                {
                    break;
                }
                wait = 0.0f;
                window.print("> " + line);
                Core::Log::info("konzole> %s", line.c_str());
                const std::string answer = execute(world, line);
                std::istringstream answerLines(answer);
                std::string answerLine;
                while (std::getline(answerLines, answerLine))
                {
                    Core::Log::info("konzole: %s", answerLine.c_str());
                }
            }
        }

    public:

        // views = kudy se obsah konzole dostane k vykreslovani; GameConsole je
        // jejich jediny zapisovatel a musi ji prezit.
        GameConsole(Render::ConsoleViewBuffer& views, Input::KeyMap toggleKey, ConsoleLinks links = {})
            : views(views)
            , window(toggleKey)
            , links(std::move(links))
        {
            addOwnCommands();
            window.print("Příkazy vypíše show help. Tab doplní, šipky nahoru a dolů vracejí napsané, PageUp a PageDown posouvají výpis, Esc zavře.");
        }

        GameConsole(const GameConsole&) = delete;
        GameConsole& operator=(const GameConsole&) = delete;

        // Sem hra prida sve prikazy (jen pri startu).
        CommandTable<World>& commands() noexcept
        {
            return table;
        }

        const Console& console() const noexcept
        {
            return window;
        }

        // Provede radek, jako by ho nekdo napsal; odpoved jde do vypisu a vrati se.
        std::string execute(World& world, std::string_view line)
        {
            CommandOutput out;
            table.run(world, line, out);
            if (!out.text().empty())
            {
                window.print(out.text());
            }
            return out.text();
        }

        // Jeden krok, po zmrazeni vstupu a pred krokem hry. Otevrena konzole
        // vstup hre zataji.
        void step(World& world, Input::InputState& input, float dt)
        {
            window.step(input,
                [&](std::string_view line) { execute(world, line); },
                [&](std::string_view line) { return table.hint(world, line).completed; });
            if (shot != Shot::None)
            {
                advanceScreenshot(dt);
            }
            if (links.nextLine)
            {
                runOutsideLines(world, dt);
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

        // Zprava hostitele do vypisu.
        void print(std::string_view text)
        {
            window.print(text);
        }

        // Nekdo napsal quit.
        bool quitRequested() const noexcept
        {
            return quit;
        }
    };

}
