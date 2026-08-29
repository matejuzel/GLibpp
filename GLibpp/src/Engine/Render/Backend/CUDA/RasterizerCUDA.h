#pragma once

// Fasada nad CUDA kernely - jedina hranice mezi cl a nvcc svetem.
// Tento header je cl-friendly: zadna kernel syntaxe, zadne windows.h,
// jen POD parametry a deklarace launcheru. Definice ziji v RasterizerCUDA.cu.

#include <cuda_runtime_api.h>
#include <cstdint>
#include <cstddef>

namespace GLibpp::Render {

    // vypln souvisleho device pole 32bitovym vzorem (clear barvy i hloubky -
    // hloubka posila bitovou reprezentaci floatu, stejne jako clearFill v DIB)
    void cudaLaunchFill32(cudaStream_t stream, uint32_t* dst, size_t count, uint32_t pattern) noexcept;

}
