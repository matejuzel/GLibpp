#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "App.h"

#if defined(GLIB_HAS_CUDA)
#include "CudaDiag.h"
#endif

//#pragma comment(lib, "User32.lib")

int main()
{

    try
    {
        // runtime konfigurace spusteni (rozliseni, monitor, world scale, ...).
        // Kdyz soubor neexistuje, vytvori se s defaulty - viz AppConfig.h.
        // Backend v configu neni, je to compile-time volba; jeho jmeno se do
        // souboru jen zapise jako komentar (stejny string jde do titulku okna).
        const AppConfig config = AppConfig::loadOrCreate(RenderDevice::kBackendName);

#if defined(GLIB_HAS_CUDA)
        // smoke test CUDA prostredi - jen vypis, backend se voli makrem v App.h
        if (config.cudaDiagnostics) {
            GLibpp::Render::cudaPrintDiagnostics();
        }
#endif
        App app;
        app.initialize(config);
        app.run();
    }
    catch (const std::exception& error)
    {
        std::cout << error.what() << std::endl;
        return 1;
    }

    return 0;
}


