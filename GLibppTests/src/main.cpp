// Testy GLibpp - konzolovy runner, x64 only (viz CLAUDE.md).
// Testuje SKUTECNE hlavicky enginu, ne kopie algoritmu.

#include "TestRunner.h"

#define NOMINMAX
#include <windows.h>

#include <crtdbg.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>

namespace
{

    // Pad testu (assert, abort, vyjimka z noexcept funkce) ma skoncit textem
    // na stderr a nenulovym kodem, ne oknem "Debug Error" na plose: mutace.ps1
    // pousti zamerne chyby, ktere program shodi, a okno by cekalo na cloveka.
    void reportCrashesToConsole()
    {
        _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
        for ([[maybe_unused]] int type : { _CRT_WARN, _CRT_ERROR, _CRT_ASSERT })
        {
            _CrtSetReportMode(type, _CRTDBG_MODE_FILE);
            _CrtSetReportFile(type, _CRTDBG_FILE_STDERR);
        }
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);

        std::set_terminate([]
        {
            std::fprintf(stderr, "\nPAD: std::terminate");
            if (const std::exception_ptr e = std::current_exception())
            {
                try
                {
                    std::rethrow_exception(e);
                }
                catch (const std::exception& ex)
                {
                    std::fprintf(stderr, " - neodchycena vyjimka: %s", ex.what());
                }
                catch (...)
                {
                    std::fprintf(stderr, " - neodchycena vyjimka neznameho typu");
                }
            }
            std::fprintf(stderr, "\n");
            std::fflush(stdout);
            std::_Exit(3);
        });
    }

}

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);   // pri padu je videt, u ceho to bylo
    using namespace GLibppTests;

    reportCrashesToConsole();

    // --update-references: prijmout zmenene referencni obrazky (ReferenceImage.h)
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--update-references") == 0)
        {
            g_updateReferences = true;
        }
        else
        {
            std::printf("neznamy prepinac: %s (znam jen --update-references)\n", argv[i]);
            return 2;
        }
    }

    std::printf("GLibpp testy\n");

    runRasterizerTests();
    runShaderTests();
    runTextureTests();
    runClippingTests();
    runConfigTests();
    runMathTests();
    runDataStructTests();
    runInterpolationTests();
    runDrawListTests();
    runDemoGameTests();
    runCarTests();
    runMeshFactoryTests();
    runObjLoaderTests();
    runGlmeshTests();
    runAssetLoaderTests();
    runStreamingTests();
    runTelemetryTests();
    runBackendTests();
    runFramePipelineTests();
    runGrowingStateTests();
    runSimulationStateTests();
    runStaticSetTests();
    runShadowTests();
    runScreenshotTests();
    runVertexShaderTests();
    runFogTests();
    runRendererTests();
    runHostTests();
    runHostRunTests();
    runWheelTests();
    runLogTests();
    runBackendFailureTests();
    runOpenGLTests();
    runD3D12Tests();
    runContractTests();

    std::printf("\n%d kontrol, %d selhalo\n", g_checks, g_failed);
    std::printf("%s\n", g_failed == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");

    if (g_updateReferences)
    {
        // i kdyz se nic nezmenilo: beh, ktery smi prepisovat reference, se
        // nesmi dat zamenit s uspesnym behem testu
        std::printf("spusteno s --update-references: beh konci chybou zamerne, spust testy znovu bez prepinace\n");
        return 1;
    }

    return g_failed == 0 ? 0 : 1;
}
