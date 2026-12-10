// Testy GLibpp - konzolovy runner, x64 only (viz CLAUDE.md).
// Testuje SKUTECNE hlavicky enginu, ne kopie algoritmu.

#include "TestRunner.h"

#include <cstring>

int main(int argc, char** argv)
{
    using namespace GLibppTests;

    // --update-references: prijmout zmenene referencni obrazky (ReferenceImage.h)
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--update-references") == 0) {
            g_updateReferences = true;
        }
        else {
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
    runMeshFactoryTests();
    runDeviceTests();
    runFramePipelineTests();
    runHostTests();
    runWheelTests();
    runLogTests();

    std::printf("\n%d kontrol, %d selhalo\n", g_checks, g_failed);
    std::printf("%s\n", g_failed == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");

    if (g_updateReferences) {
        // i kdyz se nic nezmenilo: beh, ktery smi prepisovat reference, se
        // nesmi dat zamenit s uspesnym behem testu
        std::printf("spusteno s --update-references: beh konci chybou zamerne, spust testy znovu bez prepinace\n");
        return 1;
    }

    return g_failed == 0 ? 0 : 1;
}
