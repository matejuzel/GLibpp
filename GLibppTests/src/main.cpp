// Testy GLibpp - konzolovy runner, x64 only (viz CLAUDE.md).
// Testuje SKUTECNE hlavicky enginu, ne kopie algoritmu.

#include "TestRunner.h"

#define NOMINMAX
#include <windows.h>

#include <crtdbg.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <iterator>
#include <sstream>
#include <string>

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

    struct Group
    {
        const char* name;   // pro --only
        void (*run)();
    };

    constexpr Group kGroups[] = {
        { "rasterizer", &GLibppTests::runRasterizerTests },
        { "shader", &GLibppTests::runShaderTests },
        { "texture", &GLibppTests::runTextureTests },
        { "clipping", &GLibppTests::runClippingTests },
        { "config", &GLibppTests::runConfigTests },
        { "math", &GLibppTests::runMathTests },
        { "datastruct", &GLibppTests::runDataStructTests },
        { "interpolation", &GLibppTests::runInterpolationTests },
        { "drawlist", &GLibppTests::runDrawListTests },
        { "origin", &GLibppTests::runOriginTests },
        { "demogame", &GLibppTests::runDemoGameTests },
        { "car", &GLibppTests::runCarTests },
        { "collision", &GLibppTests::runCollisionTests },
        { "tasks", &GLibppTests::runTaskTests },
        { "meshfactory", &GLibppTests::runMeshFactoryTests },
        { "objloader", &GLibppTests::runObjLoaderTests },
        { "glmesh", &GLibppTests::runGlmeshTests },
        { "assetloader", &GLibppTests::runAssetLoaderTests },
        { "streaming", &GLibppTests::runStreamingTests },
        { "telemetry", &GLibppTests::runTelemetryTests },
        { "backend", &GLibppTests::runBackendTests },
        { "framepipeline", &GLibppTests::runFramePipelineTests },
        { "growingstate", &GLibppTests::runGrowingStateTests },
        { "simulationstate", &GLibppTests::runSimulationStateTests },
        { "staticset", &GLibppTests::runStaticSetTests },
        { "shadow", &GLibppTests::runShadowTests },
        { "screenshot", &GLibppTests::runScreenshotTests },
        { "vertexshader", &GLibppTests::runVertexShaderTests },
        { "fog", &GLibppTests::runFogTests },
        { "overlay", &GLibppTests::runOverlayTests },
        { "console", &GLibppTests::runConsoleTests },
        { "renderer", &GLibppTests::runRendererTests },
        { "host", &GLibppTests::runHostTests },
        { "hostrun", &GLibppTests::runHostRunTests },
        { "wheel", &GLibppTests::runWheelTests },
        { "log", &GLibppTests::runLogTests },
        { "backendfailure", &GLibppTests::runBackendFailureTests },
        { "opengl.base", &GLibppTests::runOpenGLTests },
        { "opengl.scenes", &GLibppTests::runOpenGLSceneTests },
        { "opengl.light", &GLibppTests::runOpenGLLightTests },
        { "d3d12.base", &GLibppTests::runD3D12Tests },
        { "d3d12.scenes", &GLibppTests::runD3D12SceneTests },
        { "d3d12.light", &GLibppTests::runD3D12LightTests },
        { "d3d12.cardscenes", &GLibppTests::runD3D12CardSceneTests },
        { "d3d12.cardlight", &GLibppTests::runD3D12CardLightTests },
        { "contract", &GLibppTests::runContractTests },
    };

    // Je jmeno skupiny v seznamu oddelenem carkami? Prazdny seznam = vsechny.
    // Skupina delena teckou se vybere i celkem: "d3d12" = vsechny "d3d12.neco".
    bool selected(const std::string& list, const std::string& name)
    {
        const std::string whole = name.substr(0, name.find('.'));
        const std::string padded = "," + list + ",";
        return list.empty()
            || padded.find("," + name + ",") != std::string::npos
            || padded.find("," + whole + ",") != std::string::npos;
    }

    // Prvni jmeno ze seznamu, ktere zadna skupina nema; prazdne = vsechna jsou znama.
    std::string unknownName(const std::string& list)
    {
        std::istringstream in(list);
        std::string name;
        while (std::getline(in, name, ','))
        {
            const bool known = std::any_of(std::begin(kGroups), std::end(kGroups), [&](const Group& g) { return !name.empty() && selected(name, g.name); });
            if (!known)
            {
                return name.empty() ? "(prazdne jmeno)" : name;
            }
        }
        return {};
    }

}

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);   // pri padu je videt, u ceho to bylo
    using namespace GLibppTests;

    reportCrashesToConsole();

    // --only math,shadow: jen vybrane skupiny (kGroups)
    std::string only;

    // --update-references: prijmout zmenene referencni obrazky (ReferenceImage.h)
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--update-references") == 0)
        {
            g_updateReferences = true;
        }
        else if (std::strcmp(argv[i], "--only") == 0 && i + 1 < argc)
        {
            only = argv[++i];
            const std::string unknown = unknownName(only);
            if (only.empty() || !unknown.empty())
            {
                std::printf("--only nezna skupinu '%s'; jsou to:", unknown.c_str());
                for (const Group& group : kGroups)
                {
                    std::printf(" %s", group.name);
                }
                std::printf("\n");
                return 2;
            }
        }
        else
        {
            std::printf("neznamy prepinac: %s (znam --only <skupiny> a --update-references)\n", argv[i]);
            return 2;
        }
    }

    std::printf("GLibpp testy\n");

    for (const Group& group : kGroups)
    {
        if (selected(only, group.name))
        {
            group.run();
        }
    }

    std::printf("\n%d kontrol, %d selhalo\n", g_checks, g_failed);
    if (!only.empty())
    {
        std::printf("jen skupiny: %s\n", only.c_str());
    }
    std::printf("%s\n", g_failed == 0 ? (only.empty() ? "ALL TESTS PASSED" : "SELECTED TESTS PASSED") : "SOME TESTS FAILED");

    if (g_updateReferences)
    {
        // i kdyz se nic nezmenilo: beh, ktery smi prepisovat reference, se
        // nesmi dat zamenit s uspesnym behem testu
        std::printf("spusteno s --update-references: beh konci chybou zamerne, spust testy znovu bez prepinace\n");
        return 1;
    }

    return g_failed == 0 ? 0 : 1;
}
