#pragma once

// Pomocne nastroje CUDA backendu - cl-friendly (cuda_runtime_api.h je cisty C header,
// zadna kernel syntaxe). Chybova politika: volajici po neuspesnem cudaCheck nastavi
// svuj broken flag (deviceBroken / target.broken) a dalsi volani se tise preskakuji,
// takze log nespamuje kazdy frame.

#include <cuda_runtime_api.h>
#include <cstdio>
#include <cstdint>
#include <cstddef>

namespace GLibpp::Render
{

    // true = uspech; pri chybe vypise kontext + text chyby na stdout (log sink projektu)
    inline bool cudaCheck(cudaError_t err, const char* context) noexcept
    {
        if (err == cudaSuccess)
        {
            return true;
        }
        std::printf("CUDA chyba (%s): %s\n", context, cudaGetErrorString(err));
        return false;
    }

    // Vlastnik jednoho prostredku CUDA (pamet, stream, udalost): pri zaniku ho
    // zrusi funkci Release. Diky nemu po sobe uklidi i konstruktor, ktery
    // v pulce vyhodi vyjimku. Predava se jako obycejny ukazatel; rucne se
    // uvolnit nesmi, jen pres reset.
    template<typename Pointer, auto Release>
    class CudaOwned
    {
    public:
        CudaOwned() = default;
        CudaOwned(const CudaOwned&) = delete;
        CudaOwned& operator=(const CudaOwned&) = delete;

        ~CudaOwned()
        {
            reset();
        }

        // Prevezme prostredek; dosavadni zrusi.
        void reset(Pointer next = nullptr) noexcept
        {
            if (pointer)
            {
                (void)Release(pointer);
            }
            pointer = next;
        }

        operator Pointer() const noexcept
        {
            return pointer;
        }

    private:
        Pointer pointer = nullptr;
    };

    template<typename T>
    using CudaDeviceMemory = CudaOwned<T*, &cudaFree>;       // z cudaMalloc

    template<typename T>
    using CudaPinnedMemory = CudaOwned<T*, &cudaFreeHost>;   // z cudaMallocHost

    using CudaStream = CudaOwned<cudaStream_t, &cudaStreamDestroy>;
    using CudaEvent = CudaOwned<cudaEvent_t, &cudaEventDestroy>;

    // Pri zaniku vrati karte pamet, kterou drzi vychozi pool a nikdo ji
    // nepouziva (prah uvolneni nastavuje BackendCUDA): po vymene backendu za
    // behu by ji jinak proces drzel az do konce. Patri pred cleny, ktere pamet
    // z poolu uvolnuji, aby zanikl az po nich. Dalsi vykreslovani s CUDA si pak
    // o pamet rekne znovu, takze jeho prvni snimky mohou byt delsi.
    class CudaPoolTrim
    {
    public:
        CudaPoolTrim() = default;
        CudaPoolTrim(const CudaPoolTrim&) = delete;
        CudaPoolTrim& operator=(const CudaPoolTrim&) = delete;

        ~CudaPoolTrim()
        {
            cudaMemPool_t pool = nullptr;
            if (cudaDeviceGetDefaultMemPool(&pool, 0) == cudaSuccess)
            {
                (void)cudaMemPoolTrimTo(pool, 0);
            }
        }
    };

    // RAII device buffer - roste geometricky, nikdy se nezmensuje (stejna strategie
    // jako scratch buffery DIB backendu); obsah se pri growth NEZACHOVAVA (scratch)
    template<typename T>
    class CudaBuffer
    {
    public:
        CudaBuffer() = default;
        CudaBuffer(const CudaBuffer&) = delete;
        CudaBuffer& operator=(const CudaBuffer&) = delete;

        ~CudaBuffer()
        {
            release();
        }

        // zajisti kapacitu alespon count prvku; false = alokace selhala
        bool ensure(size_t count) noexcept
        {
            if (count <= capacity)
            {
                return true;
            }
            size_t newCapacity = capacity ? capacity : 64;
            while (newCapacity < count)
            {
                newCapacity *= 2;
            }

            release();
            void* p = nullptr;
            if (!cudaCheck(cudaMalloc(&p, newCapacity * sizeof(T)), "CudaBuffer::ensure"))
            {
                ptr = nullptr;
                capacity = 0;
                return false;
            }
            ptr = static_cast<T*>(p);
            capacity = newCapacity;
            return true;
        }

        // Jako ensure, ale razene streamem (cudaFreeAsync / cudaMallocAsync na
        // `stream`): stara pamet se uvolni az po vsem, co je na streamu
        // zarazene pred tim, a nic necekana cele zarizeni - cudaFree by cekal
        // i na praci jinych streamu (napr. nahravani velke textury). Buffer
        // pouzivany timto zpusobem se jinak nez pres ensureOnStream nemeni.
        bool ensureOnStream(size_t count, cudaStream_t stream) noexcept
        {
            if (count <= capacity)
            {
                return true;
            }
            size_t newCapacity = capacity ? capacity : 64;
            while (newCapacity < count)
            {
                newCapacity *= 2;
            }

            if (ptr)
            {
                cudaFreeAsync(ptr, stream);
                ptr = nullptr;
                capacity = 0;
            }
            void* p = nullptr;
            if (!cudaCheck(cudaMallocAsync(&p, newCapacity * sizeof(T), stream), "CudaBuffer::ensureOnStream"))
            {
                return false;
            }
            ptr = static_cast<T*>(p);
            capacity = newCapacity;
            return true;
        }

        // Pred volanim nesmi pamet nikdo na GPU pouzivat: u pameti z
        // cudaMallocAsync cudaFree na nic neceka (dokumentace CUDA, Stream
        // Ordered Memory Allocator), jen u te z cudaMalloc ano.
        void release() noexcept
        {
            if (ptr)
            {
                cudaFree(ptr);
                ptr = nullptr;
                capacity = 0;
            }
        }

        T* data() noexcept
        {
            return ptr;
        }

        const T* data() const noexcept
        {
            return ptr;
        }

        size_t size() const noexcept
        {
            return capacity;
        }

    private:
        T* ptr = nullptr;
        size_t capacity = 0;
    };

}
