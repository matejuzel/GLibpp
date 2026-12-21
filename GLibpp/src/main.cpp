#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "App.h"
#include "CommandLineWin32.h"

#include <iostream>
#include <string>
#include <vector>

#if defined(GLIB_HAS_CUDA)
#include "CudaDiag.h"
#endif

//#pragma comment(lib, "User32.lib")

// Fatalni chyba (vyjimka z Host::run nebo z pripravy pred nim): na chybovy
// vystup a do okna se zpravou - konzole spustena z Pruzkumnika se pri konci
// hned zavre a samotny vypis by nikdo nevidel. Engine zadne UI nema, okno
// je vec aplikace (CLAUDE.md, "Errors and reporting"). Okno je modalni:
// program skonci az po jeho zavreni (i pri spusteni skriptem).
static int reportFatal(const char* what)
{
    std::cerr << "chyba: " << what << std::endl;

    // text vyjimky je UTF-8; neni-li (napr. std::system_error s textem
    // Windows v ANSI kodove strance), prevede se z ANSI
    auto widen = [what](UINT codePage, DWORD flags) {
        const int length = MultiByteToWideChar(codePage, flags, what, -1, nullptr, 0);
        std::wstring wide(length > 0 ? static_cast<size_t>(length) : 1, L'\0');
        if (length > 0) MultiByteToWideChar(codePage, flags, what, -1, wide.data(), length);
        wide.resize(wcslen(wide.c_str()));
        return wide;
    };
    std::wstring text = widen(CP_UTF8, MB_ERR_INVALID_CHARS);
    if (text.empty() && what[0] != '\0') text = widen(CP_ACP, 0);
    MessageBoxW(nullptr, text.c_str(), L"GLibpp - chyba", MB_OK | MB_ICONERROR);
    return 1;
}

int main()
{

    try
    {
        // runtime konfigurace spusteni (backend, rozliseni, monitor, world
        // scale, ...). Kdyz soubor neexistuje, vytvori se s defaulty - viz
        // AppConfig.h. Prikazova radka (--backend) ma prednost.
        AppConfig config = AppConfig::loadOrCreate();
        // argumenty v UTF-8 jako vsechny retezce enginu (argv by byl v ANSI)
        const std::vector<std::string> args = GLibpp::Platform::commandLineArgumentsUtf8();
        config.applyArguments(std::vector<std::string>(args.size() > 1 ? args.begin() + 1 : args.end(), args.end()));   // --backend
        config.requireValidBackend();

#if defined(GLIB_HAS_CUDA)
        // smoke test CUDA prostredi - jen vypis; ktery backend pobezi, vybira
        // Host::runWithBackend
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
        return reportFatal(error.what());
    }
    catch (...)
    {
        return reportFatal("neznama chyba (vyjimka, ktera neni std::exception)");
    }

    return 0;
}


