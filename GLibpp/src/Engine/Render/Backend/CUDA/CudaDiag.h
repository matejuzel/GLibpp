#pragma once

// Diagnostika CUDA prostredi - deklarace je cl-friendly (zadne CUDA hlavicky),
// definice zije v CudaDiag.cu a linkuje se jen kdyz build bezi s toolkitem
// (GLIB_HAS_CUDA) - volajici kod musi byt pod #if defined(GLIB_HAS_CUDA).
namespace GLibpp::Render {

    // Vypise na stdout verzi driveru/runtime, pocet zarizeni a jejich
    // jmeno + compute capability; chyby prevadi na srozumitelny cesky text.
    // Vraci true, kdyz je k dispozici alespon jedno pouzitelne CUDA zarizeni.
    bool cudaPrintDiagnostics();

}
