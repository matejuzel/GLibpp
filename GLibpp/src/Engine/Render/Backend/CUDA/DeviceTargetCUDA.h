#pragma once

// Render target CUDA backendu - tri vzajemne vylucne rezidence podle deskriptoru
// (stejne cleneni jako DeviceTargetDIB):
//   DepthAttachment -> d_depth (float na GPU; plain float, konvence DIB: clear +1.0f, mensi vyhrava)
//   ShaderResource  -> d_pixels (texely na GPU; zapisovatelny jako framebuffer -> render-to-texture)
//   ColorAttachment -> d_pixels + pinned host mirror h_present + BITMAPINFO pro present
// Selhani alokace nastavi broken (tichy skip, DIB filozofie) - vyjimku hazi jen
// nevalidni rozmer, stejne jako DIB ctor.

#include "RenderTargetDescriptor.h"
#include "DeviceTargetBase.h"
#include "CudaUtil.h"

#include <cuda_runtime_api.h>
#include <stdexcept>
#include <string>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace GLibpp::Render {

    class DeviceCUDA;

    class DeviceTargetCUDA : public DeviceTargetBase<DeviceCUDA>
    {
    public:

        // barva/texely na GPU (ColorAttachment + ShaderResource), ARGB 0xAARRGGBB, radky shora
        uint32_t* d_pixels = nullptr;

        // hloubka na GPU (jen DepthAttachment)
        float* d_depth = nullptr;

        // dva pinned host mirrory pro present (jen ColorAttachment), stridane po
        // snimcich: do jednoho jde kopie snimku N, z druheho se kresli snimek
        // N-1 (presentImpl - soubeh CPU a GPU). cudaMemcpyAsync D2H potrebuje
        // pinned pamet, aby byl prenos skutecne asynchronni a rychly.
        uint32_t* h_present[2] = { nullptr, nullptr };

        // hlavicka pro SetDIBitsToDevice (top-down = zaporna vyska, 32bpp)
        BITMAPINFO bmi{};

        // alokace selhala -> target se pri kresleni/presentu tise preskakuje
        bool broken = false;

        DeviceTargetCUDA(const RenderTargetDescriptor& desc)
            : DeviceTargetBase<DeviceCUDA>(desc)
        {
            if (desc.width < 1 || desc.height < 1)
                throw std::runtime_error("DeviceTargetCUDA: nevalidni rozmer "
                    + std::to_string(desc.width) + "x" + std::to_string(desc.height));

            const size_t count = pixelCount();

            if (isDepthFormat(desc.format)) {
                void* p = nullptr;
                if (!cudaCheck(cudaMalloc(&p, count * sizeof(float)), "target cudaMalloc depth")) { broken = true; return; }
                d_depth = static_cast<float*>(p);
                return;
            }

            // barva i ShaderResource: pixely na GPU
            void* p = nullptr;
            if (!cudaCheck(cudaMalloc(&p, count * sizeof(uint32_t)), "target cudaMalloc color")) { broken = true; return; }
            d_pixels = static_cast<uint32_t*>(p);

            if (desc.usage == TextureUsage::ShaderResource) return;

            // ColorAttachment: pinned host mirror + BITMAPINFO pro present
            for (uint32_t*& mirror : h_present) {
                void* hp = nullptr;
                if (!cudaCheck(cudaMallocHost(&hp, count * sizeof(uint32_t)), "target cudaMallocHost present")) { broken = true; return; }
                mirror = static_cast<uint32_t*>(hp);
            }

            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = LONG(desc.width);
            bmi.bmiHeader.biHeight = -LONG(desc.height); // zaporna = radky shora (top-down)
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
        }

        ~DeviceTargetCUDA()
        {
            // volajici (targetResize/dtor DeviceCUDA) garantuje idle stream pred destrukci;
            // cudaFree ma navic implicitni synchronizaci jako zachrannou sit
            if (d_pixels) cudaFree(d_pixels);
            if (d_depth) cudaFree(d_depth);
            for (uint32_t* mirror : h_present) if (mirror) cudaFreeHost(mirror);
        }

        DeviceTargetCUDA(const DeviceTargetCUDA&) = delete;
        DeviceTargetCUDA& operator=(const DeviceTargetCUDA&) = delete;
        DeviceTargetCUDA(DeviceTargetCUDA&&) = delete;
        DeviceTargetCUDA& operator=(DeviceTargetCUDA&&) = delete;

        size_t pixelCount() const noexcept { return size_t(descriptor.width) * descriptor.height; }

        bool isDepth() const noexcept { return isDepthFormat(descriptor.format); }

        bool isDepthUsable() const noexcept { return isDepth() && d_depth != nullptr && !broken; }

        bool isShaderResource() const noexcept { return descriptor.usage == TextureUsage::ShaderResource; }
    };

}
