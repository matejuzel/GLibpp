#pragma once

#include "CudaUtil.h"
#include "PreparedTexture.h"
#include "TextureUpload.h"

#include <cuda_runtime_api.h>
#include <cstdint>
#include <utility>

namespace GLibpp::Render
{

    // Streamovana textura nahrana na GPU mimo render vlakno (Streaming-13,
    // kontrakt v TextureUpload.h): filtracni urovne (RIP) a jejich tabulka
    // offsetu v pameti karty a udalost, ktera se splni, az kopie dobehne.
    // Uroven 0 se zvlast nekopiruje - sampler jede z RIP a do streamovaneho
    // mista se nekresli ani nezachytava.
    //
    // Pamet je z alokatoru razeneho streamem (cudaMallocAsync), takze
    // alokace ani uvolneni nezastavi kartu. Dokud texturu nezapoji
    // BackendCUDA::textureAttach, uvolni ji tento objekt sam (konec behu,
    // selhani) - po dobehnuti kopie a se synchronizaci, to je jen vyjimecna cesta.
    struct StagedTextureCUDA
    {
        uint32_t* texels = nullptr;
        uint32_t* offsets = nullptr;
        uint32_t width = 0, height = 0;
        uint32_t levelsU = 1, levelsV = 1;
        cudaEvent_t done = nullptr;
        const char* failure = nullptr;   // staticky text (cudaGetErrorString nebo literal)

        StagedTextureCUDA() = default;
        StagedTextureCUDA(const StagedTextureCUDA&) = delete;
        StagedTextureCUDA& operator=(const StagedTextureCUDA&) = delete;

        StagedTextureCUDA(StagedTextureCUDA&& o) noexcept
        {
            swap(o);
        }

        StagedTextureCUDA& operator=(StagedTextureCUDA&& o) noexcept
        {
            if (this != &o)
            {
                release();
                swap(o);
            }
            return *this;
        }

        ~StagedTextureCUDA()
        {
            release();
        }

        // render vlakno, bez cekani
        StagedStatus status() noexcept
        {
            if (failure)
            {
                return StagedStatus::Failed;
            }
            if (!done || !texels)
            {
                failure = "prazdna nahrana textura";
                return StagedStatus::Failed;
            }
            const cudaError_t e = cudaEventQuery(done);
            if (e == cudaSuccess)
            {
                return StagedStatus::Ready;
            }
            if (e == cudaErrorNotReady)
            {
                return StagedStatus::Pending;
            }
            failure = cudaGetErrorString(e);
            return StagedStatus::Failed;
        }

        const char* error() const noexcept
        {
            return failure ? failure : "";
        }

        // Pamet prebira backend (po Ready): objekt ji pak neuvolni.
        void disown() noexcept
        {
            if (done)
            {
                cudaEventDestroy(done);
            }
            done = nullptr;
            texels = nullptr;
            offsets = nullptr;
        }

    private:
        void swap(StagedTextureCUDA& o) noexcept
        {
            std::swap(texels, o.texels);
            std::swap(offsets, o.offsets);
            std::swap(width, o.width);
            std::swap(height, o.height);
            std::swap(levelsU, o.levelsU);
            std::swap(levelsV, o.levelsV);
            std::swap(done, o.done);
            std::swap(failure, o.failure);
        }

        void release() noexcept
        {
            if (done)
            {
                cudaEventSynchronize(done);
                cudaEventDestroy(done);
            }
            if (texels)
            {
                cudaFree(texels);     // pamet z cudaMallocAsync: cudaFree na nic neceka, kopie ale skoncila (udalost vyse)
            }
            if (offsets)
            {
                cudaFree(offsets);
            }
            done = nullptr;
            texels = nullptr;
            offsets = nullptr;
        }
    };

    // Nahravac GuardedBackendCUDA (Streaming-13): vlastni neblokujici stream, na
    // kterem pracovni vlakno alokuje a kopiruje. Kopie z obycejne (ne pripnute)
    // pameti vrati rizeni, az je zdroj prekopirovany do mezipameti ovladace,
    // takze zdroj smi zaniknout hned; cekani na ni nese pracovni vlakno, ne
    // render. Kreslici stream backendu na nahravani neceka - render vlakno se
    // na konec kopie jen pta (StagedTextureCUDA::status).
    class TextureUploaderCUDA
    {
    public:
        TextureUploaderCUDA() noexcept
        {
            const cudaError_t e = cudaStreamCreateWithFlags(&stream, cudaStreamNonBlocking);
            if (e != cudaSuccess)
            {
                stream = nullptr;
                broken = cudaGetErrorString(e);
                return;
            }
        }

        ~TextureUploaderCUDA()
        {
            if (stream)
            {
                cudaStreamSynchronize(stream);
                cudaStreamDestroy(stream);
            }
        }

        TextureUploaderCUDA(const TextureUploaderCUDA&) = delete;
        TextureUploaderCUDA& operator=(const TextureUploaderCUDA&) = delete;

        // pracovni vlakno
        StagedTextureCUDA stage(PreparedTexture&& texture) noexcept
        {
            StagedTextureCUDA s;
            if (broken)
            {
                s.failure = broken;
                return s;
            }
            const RipLevels& rip = texture.levels;
            if (rip.empty())
            {
                s.failure = "textura bez filtracnich urovni";
                return s;
            }

            const size_t texelBytes = rip.texels.size() * sizeof(uint32_t);
            const size_t offsetBytes = rip.offsets.size() * sizeof(uint32_t);
            void* t = nullptr;
            void* o = nullptr;
            cudaError_t e = cudaMallocAsync(&t, texelBytes, stream);
            if (e == cudaSuccess)
            {
                s.texels = static_cast<uint32_t*>(t);
                e = cudaMallocAsync(&o, offsetBytes, stream);
            }
            if (e == cudaSuccess)
            {
                s.offsets = static_cast<uint32_t*>(o);
                e = cudaMemcpyAsync(t, rip.texels.data(), texelBytes, cudaMemcpyHostToDevice, stream);
            }
            if (e == cudaSuccess)
            {
                e = cudaMemcpyAsync(o, rip.offsets.data(), offsetBytes, cudaMemcpyHostToDevice, stream);
            }
            if (e == cudaSuccess)
            {
                e = cudaEventCreateWithFlags(&s.done, cudaEventDisableTiming);
            }
            if (e == cudaSuccess)
            {
                e = cudaEventRecord(s.done, stream);
            }
            if (e != cudaSuccess)
            {
                // kopie mohla odstartovat - pamet se smi uvolnit az po ni
                (void)cudaStreamSynchronize(stream);
                s.failure = cudaGetErrorString(e);
                return s;
            }

            s.width = texture.data.width;
            s.height = texture.data.height;
            s.levelsU = rip.levelsU;
            s.levelsV = rip.levelsV;
            return s;
        }

    private:
        CudaPoolTrim poolTrim;   // nahrane textury, ktere backend neprevzal, zanikly pred nahravacem
        cudaStream_t stream = nullptr;
        const char* broken = nullptr;
    };

}
