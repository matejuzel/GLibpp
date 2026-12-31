#include "App.h"
#include "HostMain.h"

#if defined(GLIB_HAS_CUDA)
#include "CudaDiag.h"
#endif

int main()
{
    return GLibpp::Host::runMain("Auto", [](GLibpp::Host::Arguments& arguments)
    {
        // runtime konfigurace spusteni (backend, rozliseni, monitor, world
        // scale, ...). Kdyz soubor neexistuje, vytvori se s defaulty - viz
        // AppConfig.h. Prikazova radka ma prednost.
        AppConfig config = AppConfig::loadOrCreate();
        config.applyArguments(arguments);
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
    });
}
