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
#if defined(GLIB_HAS_CUDA)
        // smoke test CUDA prostredi - jen vypis, backend se voli makrem v App.h
        GLibpp::Render::cudaPrintDiagnostics();
#endif
        App app;
		app.initialize(800, 600, L"\\\\.\\DISPLAY1");
        app.run();
    }
    catch (const std::exception& error)
    {
        std::cout << error.what() << std::endl;
        return 1;
    }

    return 0;
}


