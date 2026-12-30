// Diagnostika CUDA prostředí — první .cu soubor v repu, slouží zároveň jako kanárek:
//  - české znaky v komentářích ověřují průchod UTF-8 s BOM přes nvcc (-Xcompiler /utf-8),
//  - include Mtx4.h ověřuje, že nvcc zvládne host-kompilaci C++20 hlavičky enginu.
#include <cuda_runtime.h>
#include <cstdio>

#include "Mtx4.h"
#include "CudaDiag.h"

namespace GLibpp::Render
{

    namespace
    {

        // Převod chybového kódu na český text — mapujeme jen stavy, které reálně
        // rozlišujeme (chybějící/starý driver, žádné zařízení); zbytek řeší runtime.
        const char* cudaErrorCz(cudaError_t err)
        {
            switch (err)
            {
            case cudaErrorInsufficientDriver: return "nainstalovany NVIDIA driver je starsi nez CUDA runtime - aktualizuj driver";
            case cudaErrorNoDevice:           return "v systemu neni zadne CUDA zarizeni";
            case cudaErrorInitializationError:return "inicializace CUDA runtime selhala";
            default:                          return cudaGetErrorString(err);
            }
        }

    }

    bool cudaPrintDiagnostics()
    {
        // kanárek C++20 host-kompilace: konstrukce engine typu uvnitř .cu
        const Mtx4 identita = Mtx4::Identity();
        (void)identita;

        int driverVersion = 0;
        int runtimeVersion = 0;
        cudaDriverGetVersion(&driverVersion);
        cudaRuntimeGetVersion(&runtimeVersion);
        std::printf("CUDA runtime: %d.%d, driver podporuje: %d.%d\n",
            runtimeVersion / 1000, (runtimeVersion % 100) / 10,
            driverVersion / 1000, (driverVersion % 100) / 10);

        int deviceCount = 0;
        const cudaError_t err = cudaGetDeviceCount(&deviceCount);
        if (err != cudaSuccess)
        {
            std::printf("CUDA nedostupna: %s\n", cudaErrorCz(err));
            return false;
        }
        if (deviceCount == 0)
        {
            std::printf("CUDA nedostupna: %s\n", cudaErrorCz(cudaErrorNoDevice));
            return false;
        }

        for (int i = 0; i < deviceCount; ++i)
        {
            cudaDeviceProp prop{};
            if (cudaGetDeviceProperties(&prop, i) == cudaSuccess)
            {
                std::printf("CUDA zarizeni %d: %s (compute capability %d.%d, %.1f GB)\n",
                    i, prop.name, prop.major, prop.minor,
                    double(prop.totalGlobalMem) / (1024.0 * 1024.0 * 1024.0));
            }
        }
        return true;
    }

}
