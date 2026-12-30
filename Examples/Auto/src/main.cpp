#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "App.h"
#include "CommandLineWin32.h"
#include "FatalErrorWin32.h"

#include <string>
#include <vector>

#if defined(GLIB_HAS_CUDA)
#include "CudaDiag.h"
#endif

//#pragma comment(lib, "User32.lib")

int main()
{

    try
    {
        // runtime konfigurace spusteni (backend, rozliseni, monitor, world
        // scale, ...). Kdyz soubor neexistuje, vytvori se s defaulty - viz
        // AppConfig.h. Prikazova radka (--backend, --present) ma prednost.
        AppConfig config = AppConfig::loadOrCreate();
        // argumenty v UTF-8 jako vsechny retezce enginu (argv by byl v ANSI)
        std::vector<std::string> args = GLibpp::Platform::commandLineArgumentsUtf8();
        if (!args.empty())
        {
            args.erase(args.begin());   // jmeno programu
        }
        config.applyArguments(args);   // --backend, --present
        config.requireValidChoices();

#if defined(GLIB_HAS_CUDA)
        // smoke test CUDA prostredi - jen vypis; ktery backend pobezi, vybira
        // Host::runWithBackend
        if (config.cudaDiagnostics)
        {
            GLibpp::Render::cudaPrintDiagnostics();
        }
#endif
        App app;
        app.initialize(config);
        app.run();
    }
    catch (const std::exception& error)
    {
        return GLibpp::Platform::reportFatalError(error.what(), "Auto");
    }
    catch (...)
    {
        return GLibpp::Platform::reportFatalError("neznama chyba (vyjimka, ktera neni std::exception)", "Auto");
    }

    return 0;
}


