#pragma once

#include "DeviceTargetBase.h"
#include "RenderTargetDescriptor.h"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace GLibpp::Render {

    class DeviceDIB; // forward
    class DeviceTargetDIB; // forward

    namespace internal {
        using RenderTargetDIBBase = DeviceTargetBase<DeviceDIB>;
    };

    // Obraz, do ktereho se kresli nebo ze ktereho se cte - obycejna pamet, o okne
    // ani GDI nic nevi. Jeden typ (a jeden handle) pro dve podoby podle popisu:
    //  - barva (okno i textura, TextureUsage::ShaderResource): pole pixelu;
    //    da se do nej kreslit i z nej vzorkovat
    //  - hloubka (isDepthFormat): pole floatu, barvu nema
    // Konstruktor hazi pri nulovem rozmeru a nedostatku pameti. Pouziva ho jen
    // render vlakno.
    class DeviceTargetDIB : public internal::RenderTargetDIBBase
    {
    private:
        using Self = DeviceTargetDIB;
        using Base = internal::RenderTargetDIBBase;

    public:

        // pixely barvy (0xAARRGGBB, radky shora dolu); hloubkovy target ma nullptr
        uint32_t* framebuffer = nullptr;

        // hloubky (NDC z), jen hloubkovy target; jinak prazdne
        std::vector<float> depthbuffer;

        DeviceTargetDIB(const RenderTargetDescriptor& descriptor)
            : Base(descriptor)
        {

            if (descriptor.width < 1 || descriptor.height < 1) {
                throw std::runtime_error(
                    "Invalid RenderTarget dimensions: [" +
                    std::to_string(descriptor.width) + "x" +
                    std::to_string(descriptor.height) + "]"
                );
            }

            if (isDepthFormat(descriptor.format)) {
                depthbuffer.assign(pixelCount(), 0.0f);
                return;
            }

            pixels.assign(pixelCount(), 0u);
            framebuffer = pixels.data();
        }

        // framebuffer ukazuje do vlastni pameti objektu
        DeviceTargetDIB(const DeviceTargetDIB&) = delete;
        DeviceTargetDIB& operator=(const DeviceTargetDIB&) = delete;

        size_t pixelCount() const noexcept { return size_t(descriptor.width) * descriptor.height; }

        // hloubkovy target vs barevny - rozhoduje format v descriptoru
        bool isDepth() const noexcept { return isDepthFormat(descriptor.format); }

        // true az kdyz je target skutecne pouzitelny jako depth buffer daneho rozliseni
        bool isDepthUsable() const noexcept { return isDepth() && depthbuffer.size() == pixelCount(); }

        // da se do targetu kreslit barva? Hloubkovy target pole barev nema
        // (framebuffer je nullptr), okno i textura ano
        bool isColorUsable() const noexcept { return framebuffer != nullptr; }

        // textura pro sampling (ShaderResource); do okna se neposila
        bool isShaderResource() const noexcept { return descriptor.usage == TextureUsage::ShaderResource; }

        void inline putPixel(uint32_t x, uint32_t y, uint32_t color) noexcept
        {

            uint32_t width = descriptor.width;
            uint32_t height = descriptor.height;

            if (x >= width || y >= height)
                return;

            framebuffer[y * width + x] = color;
        }

    private:

        std::vector<uint32_t> pixels;   // pamet barvy, ukazuje do ni framebuffer

    };

}
