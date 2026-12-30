#pragma once

#include "RenderTargetBase.h"
#include "RenderTargetDescriptor.h"

#include <algorithm>
#include <cstdint>
#include <new>
#include <stdexcept>
#include <string>
#include <vector>

namespace GLibpp::Render
{

    // Obraz, do ktereho se kresli nebo ze ktereho se cte - obycejna pamet, o okne
    // ani GDI nic nevi. Jeden typ (a jeden handle) pro dve podoby podle popisu:
    //  - barva (okno i textura, TextureUsage::ShaderResource): pole pixelu;
    //    da se do nej kreslit i z nej vzorkovat
    //  - hloubka (isDepthFormat): pole floatu, barvu nema
    // Konstruktor hazi pri nulovem rozmeru a nedostatku pameti. Rozmer meni
    // resize - pamet si pritom drzi. Pouziva ho jen render vlakno.
    class RenderTargetDIB : public RenderTargetBase
    {
    private:
        using Self = RenderTargetDIB;

    public:

        // pixely barvy (0xAARRGGBB, radky shora dolu); hloubkovy target ma nullptr
        uint32_t* framebuffer = nullptr;

        // hloubky (NDC z), jen hloubkovy target; jinak prazdne
        std::vector<float> depthbuffer;

        RenderTargetDIB(const RenderTargetDescriptor& descriptor)
            : RenderTargetBase(descriptor)
        {
            resize(descriptor.width, descriptor.height);
        }

        // Zmeni rozmer; obsah se vynuluje. Pamet jen roste, a to s rezervou:
        // tazeni okraje okna (Chyba-30) tak alokuje jen obcas, zmenseni a
        // navrat k uz pouzitemu rozmeru vubec. Uvolni se az s targetem.
        // Hazi pri nulovem rozmeru a nedostatku pameti - target pak zustane,
        // jaky byl, vcetne obsahu. Vola ho jen ResidencyDIB::targetResize;
        // engine meni rozmer pres GuardedBackend::targetResize, ktere selhani hlasi.
        void resize(uint32_t width, uint32_t height)
        {
            if (width < 1 || height < 1)
            {
                throw std::runtime_error(
                    "Invalid RenderTarget dimensions: [" +
                    std::to_string(width) + "x" +
                    std::to_string(height) + "]"
                );
            }

            const size_t count = size_t(width) * height;
            if (isDepth())
            {
                refill(depthbuffer, count, 0.0f);
            }
            else
            {
                refill(pixels, count, 0u);
                framebuffer = pixels.data();
            }
            descriptor.width = width;
            descriptor.height = height;
        }

        // framebuffer ukazuje do vlastni pameti objektu
        RenderTargetDIB(const RenderTargetDIB&) = delete;
        RenderTargetDIB& operator=(const RenderTargetDIB&) = delete;

        size_t pixelCount() const noexcept
        {
            return size_t(descriptor.width) * descriptor.height;
        }

        // hloubkovy target vs barevny - rozhoduje format v descriptoru
        bool isDepth() const noexcept
        {
            return isDepthFormat(descriptor.format);
        }

        // true az kdyz je target skutecne pouzitelny jako depth buffer daneho rozliseni
        bool isDepthUsable() const noexcept
        {
            return isDepth() && depthbuffer.size() == pixelCount();
        }

        // da se do targetu kreslit barva? Hloubkovy target pole barev nema
        // (framebuffer je nullptr), okno i textura ano
        bool isColorUsable() const noexcept
        {
            return framebuffer != nullptr;
        }

        // textura pro sampling (ShaderResource); do okna se neposila
        bool isShaderResource() const noexcept
        {
            return descriptor.usage == TextureUsage::ShaderResource;
        }

        void inline putPixel(uint32_t x, uint32_t y, uint32_t color) noexcept
        {

            uint32_t width = descriptor.width;
            uint32_t height = descriptor.height;

            if (x >= width || y >= height)
            {
                return;
            }

            framebuffer[y * width + x] = color;
        }

    private:

        // count hodnot value; nova pamet vznikne driv, nez zanikne stara
        template<typename T>
        static void refill(std::vector<T>& data, size_t count, T value)
        {
            if (count > data.capacity())
            {
                std::vector<T> bigger;
                try
                {
                    bigger.reserve(std::max(count, data.capacity() + data.capacity() / 2));
                }
                catch (const std::bad_alloc&)
                {
                    bigger.reserve(count);
                }   // na rezervu pamet neni
                data.swap(bigger);
            }
            data.assign(count, value);   // do kapacity se vejde: nealokuje a nehazi
        }

        std::vector<uint32_t> pixels;   // pamet barvy, ukazuje do ni framebuffer

    };

}
