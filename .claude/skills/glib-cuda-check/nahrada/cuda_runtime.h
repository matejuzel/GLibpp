#pragma once
// NAHRADA pro soubory .cu (viz cuda_runtime_api.h): klicova slova nvcc se
// smazou a kernel je obycejna funkce. Volani na GPU upravi check.ps1
// (z "kernel<<<...>>>(...)" zbude "kernel(...)").
#include "cuda_runtime_api.h"
#include <cmath>

#define __global__
#define __device__
#define __host__
#define __shared__ static
#define __forceinline__ inline
#ifndef __restrict__
#define __restrict__ __restrict
#endif

struct uint3 { unsigned int x, y, z; };
struct dim3 {
    unsigned int x, y, z;
    constexpr dim3(unsigned int x = 1, unsigned int y = 1, unsigned int z = 1) : x(x), y(y), z(z) {}
};
extern const uint3 threadIdx, blockIdx;
extern const dim3 blockDim, gridDim;

int __float2int_rn(float);
int __float2int_ru(float);
int __float2int_rd(float);
unsigned int __float_as_uint(float);
int __float_as_int(float);
float __fmaf_rn(float, float, float);
void __syncthreads();
unsigned int __ballot_sync(unsigned int, int);
int __popc(unsigned int);

template <typename T> T atomicAdd(T*, T);
template <typename T> T atomicMin(T*, T);
template <typename T> T atomicMax(T*, T);
template <typename F> cudaError_t cudaFuncGetAttributes(cudaFuncAttributes*, F*);

template <typename T> T min(T, T);
template <typename T> T max(T, T);
