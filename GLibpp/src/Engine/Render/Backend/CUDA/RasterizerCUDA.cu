// CUDA kernely backendu + launchery. Jedina nvcc TU rasterizace - nikdy sem
// neincludovat windows.h ani DIB hlavicky (immintrin.h); sdilene shader hlavicky
// prijdou s milnikem fills (GLIB_HD anotace).

#include "RasterizerCUDA.h"

#include <cuda_runtime.h>
#include <device_launch_parameters.h>

namespace GLibpp::Render {

    namespace {

        // grid-stride vypln 32bitovym vzorem (protejsek clearFill z DIB backendu)
        __global__ void kFill32(uint32_t* dst, size_t count, uint32_t pattern)
        {
            const size_t stride = size_t(gridDim.x) * blockDim.x;
            for (size_t i = size_t(blockIdx.x) * blockDim.x + threadIdx.x; i < count; i += stride)
                dst[i] = pattern;
        }

    }

    void cudaLaunchFill32(cudaStream_t stream, uint32_t* dst, size_t count, uint32_t pattern) noexcept
    {
        if (!dst || count == 0) return;
        constexpr int kBlock = 256;
        const int grid = int((count + kBlock - 1) / kBlock) > 4096 ? 4096 : int((count + kBlock - 1) / kBlock);
        kFill32<<<grid, kBlock, 0, stream>>>(dst, count, pattern);
    }

}
