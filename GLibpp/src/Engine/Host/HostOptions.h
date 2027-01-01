#pragma once

#include "BackendChoice.h"
#include "HostSettings.h"
#include "PresenterChoice.h"

#include <cstddef>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace GLibpp::Host
{

    // Argumenty prikazove radky po jednom prepinaci (Engine-40). Hodnota je dalsi
    // argument, nebo je za rovnitkem: "--backend dib" i "--backend=dib". Chyba na
    // prikazove radce je chyba pri startu: std::runtime_error, ktery ji popise.
    //
    //   while (arguments.next())
    //   {
    //       if (Host::applyHostOption(arguments, settings))
    //       {
    //           continue;
    //       }
    //       if (arguments.name() == "--ball-count")
    //       {
    //           count = arguments.number(1, 600);
    //           continue;
    //       }
    //       arguments.unknown("--ball-count");
    //   }
    class Arguments
    {
    public:

        // Bez jmena programu, v UTF-8.
        explicit Arguments(std::vector<std::string> withoutProgram)
            : items(std::move(withoutProgram))
        {
        }

        // Dalsi prepinac; false = zadny neni. Hodnota za rovnitkem, kterou si u
        // predchoziho nikdo nevzal, je chyba ("--triangle-stats=1").
        bool next()
        {
            if (attached)
            {
                throw std::runtime_error("prepinac " + current + " hodnotu nebere");
            }
            if (following >= items.size())
            {
                return false;
            }
            current = items[following];
            ++following;
            const size_t equals = current.find('=');
            if (current.starts_with("--") && equals != std::string::npos)
            {
                attached = current.substr(equals + 1);
                current.resize(equals);
            }
            return true;
        }

        const std::string& name() const noexcept
        {
            return current;
        }

        // Hodnota prepinace; kdyz chybi, je to chyba. Kazde volani bere dalsi.
        std::string value()
        {
            if (attached)
            {
                std::string text = std::move(*attached);
                attached.reset();
                return text;
            }
            if (following >= items.size())
            {
                throw std::runtime_error("prepinac " + current + " potrebuje hodnotu");
            }
            const std::string& text = items[following];
            ++following;
            return text;
        }

        // Nepovinna hodnota: nic, kdyz dalsi argument zacina pomlckou nebo neni.
        std::optional<std::string> optionalValue()
        {
            const bool nothingFollows = following >= items.size() || items[following].starts_with('-');
            if (!attached && nothingFollows)
            {
                return std::nullopt;
            }
            return value();
        }

        // Hodnota jako cislo od lowest do highest vcetne (desetinna tecka);
        // meaning = co cislo znamena, do hlaseni o chybe.
        template <typename Number>
        Number number(Number lowest, Number highest, std::string_view meaning = {})
        {
            const std::string text = value();
            std::istringstream in(text);
            Number parsed{};
            const bool isNumber = (in >> parsed) && in.eof();
            if (!isNumber || !(parsed >= lowest && parsed <= highest))
            {
                std::ostringstream message;
                message << current << ": '" << text << "' neni cislo od " << lowest << " do " << highest;
                if (!meaning.empty())
                {
                    message << " (" << meaning << ")";
                }
                throw std::runtime_error(message.str());
            }
            return parsed;
        }

        // Prepinac nikdo nezna: chyba s vyctem toho, co zna aplikace (known,
        // smi byt prazdne) a hostitel.
        [[noreturn]] void unknown(std::string_view known = {}) const;

    private:

        std::vector<std::string> items;
        size_t following = 0;                  // prvni jeste neprecteny argument
        std::string current;
        std::optional<std::string> attached;   // hodnota za rovnitkem, dokud si ji nikdo nevezme
    };

    // Prepinace, ktere patri hostiteli a ktere proto kazdy klient cte stejne.
    inline constexpr std::string_view kHostOptionsHelp =
        "--backend auto|dib|cuda|opengl|d3d12, --present auto|gdi|d3d11|d3d12, "
        "--triangle-stats, --telemetry [soubor.csv], --unlimited-fps, --split-view, --show-fps";

    inline void Arguments::unknown(std::string_view known) const
    {
        std::string message = "neznamy prepinac: " + current + " (znam ";
        if (!known.empty())
        {
            message += std::string(known) + ", ";
        }
        throw std::runtime_error(message + std::string(kHostOptionsHelp) + ")");
    }

    // Prepinac, na kterem arguments prave stoji: true = patri hostiteli a je
    // zapsany do settings; false = nepatri a nic se nezmenilo.
    //
    //   --backend, --present     Settings::backend, presenter
    //   --triangle-stats                  pocet trojuhelniku v titulku okna
    //   --telemetry [soubor]    souhrn 1x za sekundu a zaseky do vypisu, volitelne CSV
    //   --unlimited-fps              mereni: snimky bez vazby na obrazovku a bez stropu
    //   --split-view                rozdeleny pohled od zacatku (F8)
    //   --gpu-diagnostics           zaznam pro hledani zaseknuti karty (Direct3D 12), zpomaluje
    //   --fullscreen                okno pres celou obrazovku od zacatku (F11)
    //   --show-fps                    pocet snimku za sekundu vlevo nahore v obraze
    //
    // Neplatna hodnota: std::runtime_error s povolenymi hodnotami.
    inline bool applyHostOption(Arguments& arguments, Settings& settings)
    {
        const std::string& name = arguments.name();
        if (name == "--backend")
        {
            const std::string text = arguments.value();
            const std::optional<BackendRequest> parsed = parseBackendRequest(text);
            if (!parsed)
            {
                throw std::runtime_error("--backend: '" + text + "' neni auto, dib, cuda, opengl ani d3d12");
            }
            settings.backend = *parsed;
            return true;
        }
        if (name == "--present")
        {
            const std::string text = arguments.value();
            const std::optional<PresenterRequest> parsed = parsePresenterRequest(text);
            if (!parsed)
            {
                throw std::runtime_error("--present: '" + text + "' neni auto, gdi, d3d11 ani d3d12");
            }
            settings.presenter = *parsed;
            return true;
        }
        if (name == "--triangle-stats")
        {
            settings.render.triangleStats = true;
            return true;
        }
        if (name == "--telemetry")
        {
            settings.render.telemetry = true;
            if (const std::optional<std::string> file = arguments.optionalValue())
            {
                settings.render.telemetryCsv = *file;
            }
            return true;
        }
        if (name == "--unlimited-fps")
        {
            settings.render.vsync = false;
            settings.render.fpsLimit = 0.0;
            return true;
        }
        if (name == "--split-view")
        {
            settings.splitView = true;
            return true;
        }
        if (name == "--gpu-diagnostics")
        {
            settings.gpuDiagnostics = true;
            return true;
        }
        if (name == "--fullscreen")
        {
            settings.fullscreen = true;
            return true;
        }
        if (name == "--show-fps")
        {
            settings.fpsCounter = true;
            return true;
        }
        return false;
    }

}
