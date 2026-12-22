#pragma once

// GLIB_HD - anotace funkci sdilenych mezi CPU (cl) a GPU (nvcc device kod).
// Pod nvcc se rozviji na __host__ __device__ inline, pod cl na plain inline,
// takze pro hostitelsky preklad (vcetne testu) jsou anotovane funkce beze zmeny
// a zustava jeden zdroj pravdy pro shader/samplovaci matematiku.
#if defined(__CUDACC__)
#define GLIB_HD __host__ __device__ inline
#else
#define GLIB_HD inline
#endif
