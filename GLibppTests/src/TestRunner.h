#pragma once

#include <cstdio>
#include <string>

// Minimalisticky test runner - zadny framework, jen pocitadlo a vypis.
// Konvence: kazda sada je jedna funkce runXxxTests() volana z main.cpp,
// uvnitr se pouziva section() pro nadpis a check() pro jedno tvrzeni.
// Exit kod = 0 kdyz vsechno proslo (aby to slo zaradit do commit gate).

namespace GLibppTests
{

    inline int g_checks = 0;
    inline int g_failed = 0;

    // true = spusteno s --update-references: neshodujici se referencni obrazky
    // se prepisi novymi (viz ReferenceImage.h); beh pak vzdy konci chybou
    inline bool g_updateReferences = false;

    inline void section(const char* name)
    {
        std::printf("\n--- %s ---\n", name);
    }

    inline void check(bool ok, const std::string& what)
    {
        ++g_checks;
        if (!ok)
        {
            ++g_failed;
        }
        std::printf("%s  %s\n", ok ? "[ OK ]" : "[FAIL]", what.c_str());
    }

    // tolerance na float srovnani - matematika se pocita v float, ne v double
    inline bool nearlyEqual(float a, float b, float eps = 1e-4f)
    {
        const float d = a - b;
        return (d < 0.0f ? -d : d) <= eps;
    }

    // jednotlive sady (definice v prislusnych .cpp)
    void runRasterizerTests();
    void runMathTests();
    void runMeshFactoryTests();
    void runObjLoaderTests();
    void runGlmeshTests();
    void runAssetLoaderTests();
    void runStreamingTests();
    void runTelemetryTests();
    void runShaderTests();
    void runTextureTests();
    void runClippingTests();
    void runConfigTests();
    void runDataStructTests();
    void runInterpolationTests();
    void runDrawListTests();
    void runOriginTests();
    void runDemoGameTests();
    void runBackendTests();
    void runFramePipelineTests();
    void runGrowingStateTests();
    void runSimulationStateTests();
    void runStaticSetTests();
    void runShadowTests();
    void runScreenshotTests();
    void runVertexShaderTests();
    void runFogTests();
    void runOverlayTests();
    void runConsoleTests();
    void runRendererTests();
    void runHostTests();
    void runHostRunTests();
    void runWheelTests();
    void runLogTests();
    void runBackendFailureTests();
    void runOpenGLTests();
    void runOpenGLSceneTests();
    void runOpenGLLightTests();
    void runD3D12Tests();
    void runD3D12SceneTests();
    void runD3D12LightTests();
    void runD3D12CardSceneTests();
    void runD3D12CardLightTests();
    void runContractTests();
    void runCarTests();
    void runCollisionTests();
    void runTaskTests();

}
