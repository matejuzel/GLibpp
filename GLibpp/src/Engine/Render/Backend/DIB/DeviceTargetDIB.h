#pragma once

#include "DeviceTargetBase.h"
#include "RenderTargetDescriptor.h"
#include "DibSection.h"

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace GLibpp::Render {

    class DeviceDIB; // forward
    class DeviceTargetDIB; // forward

    namespace internal {
        using RenderTargetDIBBase = DeviceTargetBase<DeviceDIB>;
    };

    // Obraz, do ktereho se kresli nebo ze ktereho se cte. Jeden typ (a jeden
    // handle) pro tri podoby podle popisu:
    //  - barva okna: DIB sekce, kterou presenter prenese do okna
    //  - textura (TextureUsage::ShaderResource): pole pixelu bez GDI; da se
    //    vzorkovat i do ni kreslit
    //  - hloubka (isDepthFormat): pole floatu bez GDI, barvu nema
    // Konstruktor hazi pri nulovem rozmeru, nedostatku pameti a kdyz Windows
    // odmitnou obraz pro GDI (DibSection). Pouziva ho jen render vlakno.
    class DeviceTargetDIB : public internal::RenderTargetDIBBase
    {
    private:
        using Self = DeviceTargetDIB;
        using Base = internal::RenderTargetDIBBase;

    public:

        // Pixely barvy (0xAARRGGBB, radky shora dolu): ukazuji do DIB sekce, nebo
        // do texelStorage; hloubkovy target ma nullptr.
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

            // depth target: jen alokace pole, zadna DIB sekce
            if (isDepthFormat(descriptor.format)) {
                depthbuffer.assign(pixelCount(), 0.0f);
                return;
            }

            // textura (ShaderResource): texely v pameti, zadna DIB sekce;
            // pixely nahraje backend pri textureRegister (upload walk)
            if (descriptor.usage == TextureUsage::ShaderResource) {
                texelStorage.assign(pixelCount(), 0u);
                framebuffer = texelStorage.data();
                return;
            }

            section.emplace(descriptor.width, descriptor.height);
            framebuffer = section->pixels();
        }

        // framebuffer ukazuje do vlastni pameti objektu
        DeviceTargetDIB(const DeviceTargetDIB&) = delete;
        DeviceTargetDIB& operator=(const DeviceTargetDIB&) = delete;

        // DC s obrazem pro GDI (presenter); hloubka a textura ho nemaji (nullptr)
        HDC getDC() const noexcept { return section ? section->dc() : nullptr; }

        size_t pixelCount() const noexcept { return size_t(descriptor.width) * descriptor.height; }

        // hloubkovy target (bez DIB sekce) vs barevny - rozhoduje format v descriptoru
        bool isDepth() const noexcept { return isDepthFormat(descriptor.format); }

        // true az kdyz je target skutecne pouzitelny jako depth buffer daneho rozliseni
        bool isDepthUsable() const noexcept { return isDepth() && depthbuffer.size() == pixelCount(); }

        // da se do targetu kreslit barva? Hloubkovy target pole barev nema
        // (framebuffer je nullptr), okno i textura ano
        bool isColorUsable() const noexcept { return framebuffer != nullptr; }

        // textura pro sampling (ShaderResource) - nema DIB sekci ani DC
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

        std::optional<DibSection> section;     // obraz okna
        std::vector<uint32_t> texelStorage;    // textura - pamet bez GDI

    };

}
