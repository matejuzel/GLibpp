#pragma once

#include "HostBackends.h"
#include "HostOptions.h"
#include "HostPlatformWin32.h"

#include <exception>
#include <string>
#include <utility>

namespace GLibpp::Host
{

    // Telo main() klienta (Engine-40): preda run argumenty prikazove radky a jeho
    // vyjimku ohlasi na chybovy vystup a v okne se zpravou "<appName> - chyba".
    // Vraci navratovy kod procesu: 0, po chybe 1. Vola se jednou, z main.
    //
    //   int main()
    //   {
    //       return Host::runMain("Fontana", [](Host::Arguments& arguments)
    //       {
    //           Game game;
    //           Host::Settings settings;
    //           ...
    //           Host::runWithBackend(game, settings);
    //       });
    //   }
    template <typename Run>
    int runMain(const std::string& appName, Run&& run)
    {
        try
        {
            Arguments arguments(HostPlatformWin32::commandLineArguments());
            std::forward<Run>(run)(arguments);
            return 0;
        }
        catch (const std::exception& error)
        {
            return HostPlatformWin32::reportFatalError(error.what(), appName);
        }
        catch (...)
        {
            return HostPlatformWin32::reportFatalError("neznama chyba (vyjimka, ktera neni std::exception)", appName);
        }
    }

}
