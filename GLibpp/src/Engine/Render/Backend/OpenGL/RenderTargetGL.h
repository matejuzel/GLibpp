#pragma once

#include "RenderTargetBase.h"
#include "GLApi.h"
#include "RenderTargetDescriptor.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace GLibpp::Render
{

    // Target v pameti GPU: textura a framebuffer object, ve kterem je jedina.
    // Podle popisu (isDepthFormat) barva RGBA8, nebo hloubka ve floatu.
    // Rozmer nemeni - pri zmene ho backend postavi znovu (StableRegistry::reset).
    // Konstruktor hazi pri nulovem nebo prilis velkem rozmeru a nedostatku
    // pameti a nic po sobe nenecha. Vznika, pouziva se i zanika s aktivnim
    // kontextem, jehoz tabulka funkci (api) ho musi prezit. Chybu, ktera na
    // kontextu zbyla odjinud, musi volajici vyzvednout predem - jinak by se
    // pricetla tomuhle targetu.
    class RenderTargetGL : public RenderTargetBase
    {
        const GLApi& api;

    public:

        uint32_t texture = 0;
        uint32_t framebuffer = 0;

        // hotovy obraz barvy s vic vzorky (resolve); jinak 0
        uint32_t resolvedTexture = 0;
        uint32_t resolvedFramebuffer = 0;

        // Kopie barvy pro povrchy, ktere zkresluji obraz za sebou (Material::distortion).
        // Zaklada ji a plni backend, az kdyz takovy povrch kresli.
        std::unique_ptr<RenderTargetGL> behind;
        bool behindFailed = false;   // kopie nejde vytvorit; zkusi se az s novym targetem

        // barva okna: sem se snimek cte z GPU (0xAARRGGBB); jinak prazdne
        std::vector<uint32_t> readback;

        RenderTargetGL(const GLApi& api, const RenderTargetDescriptor& descriptor)
            : RenderTargetBase(descriptor), api(api)
        {
            constexpr uint32_t kMax = uint32_t(std::numeric_limits<int32_t>::max());
            if (descriptor.width < 1 || descriptor.height < 1 || descriptor.width > kMax || descriptor.height > kMax)
            {
                fail("neplatny rozmer");
            }

            try
            {
                create();
            }
            catch (...)
            {
                release();
                throw;
            }
        }

        ~RenderTargetGL()
        {
            release();
        }

        RenderTargetGL(const RenderTargetGL&) = delete;
        RenderTargetGL& operator=(const RenderTargetGL&) = delete;

        bool isDepth() const noexcept
        {
            return isDepthFormat(descriptor.format);
        }

        // textura pro sampling; do okna se neposila
        bool isShaderResource() const noexcept
        {
            return descriptor.usage == TextureUsage::ShaderResource;
        }

        bool isMultisampled() const noexcept
        {
            return descriptor.samples > 1;
        }

        // Slouci vzorky do framebufferu tehoz rozmeru a druhu s jednim vzorkem;
        // z hloubky vezme jeden ze vzorku.
        void resolveTo(uint32_t to) const noexcept
        {
            const int32_t w = int32_t(descriptor.width), h = int32_t(descriptor.height);
            api.BlitNamedFramebuffer(framebuffer, to, 0, 0, w, h, 0, 0, w, h, isDepth() ? gl::kDepthBufferBit : gl::kColorBufferBit, gl::kNearest);
        }

        // Nejvetsi mocnina dvou do wanted, kterou ovladac umi pro barvu i
        // hloubku; aspon 1.
        static uint32_t supportedSamples(const GLApi& api, uint32_t wanted) noexcept
        {
            if (wanted <= 1)
            {
                return 1;
            }
            int64_t color = 1, depth = 1;
            api.GetInteger64v(gl::kMaxColorTextureSamples, &color);
            api.GetInteger64v(gl::kMaxDepthTextureSamples, &depth);
            uint32_t count = 16;
            while (count > 1 && (count > wanted || int64_t(count) > color || int64_t(count) > depth))
            {
                count /= 2;
            }
            return count;
        }

    private:

        void create()
        {
            const int32_t width = int32_t(descriptor.width), height = int32_t(descriptor.height);
            const bool depth = isDepth();

            const uint32_t format = depth ? gl::kDepthComponent32F : gl::kRgba8;
            api.CreateTextures(isMultisampled() ? gl::kTexture2DMultisample : gl::kTexture2D, 1, &texture);
            if (isMultisampled())
            {
                api.TextureStorage2DMultisample(texture, int32_t(descriptor.samples), format, width, height, 1);
                // ovladac smi dat vic, nez se zadalo; shader musi znat skutecny pocet
                int32_t samples = 0;
                api.GetTextureLevelParameteriv(texture, 0, gl::kTextureSamples, &samples);
                if (samples > 1)
                {
                    descriptor.samples = uint32_t(samples);
                }
            }
            else
            {
                api.TextureStorage2D(texture, 1, format, width, height);
            }
            // vzorkuje se jen uroven 0, linearne jako na DIB; vychozi filtr by bral nejblizsi texel
            if (!depth && isShaderResource())
            {
                api.TextureParameteri(texture, gl::kTextureMinFilter, int32_t(gl::kLinear));
            }

            api.CreateFramebuffers(1, &framebuffer);
            api.NamedFramebufferTexture(framebuffer, depth ? gl::kDepthAttachment : gl::kColorAttachment0, texture, 0);
            const uint32_t buffer = depth ? gl::kNone : gl::kColorAttachment0;
            api.NamedFramebufferDrawBuffer(framebuffer, buffer);
            api.NamedFramebufferReadBuffer(framebuffer, buffer);

            if (isMultisampled() && !depth)
            {
                api.CreateTextures(gl::kTexture2D, 1, &resolvedTexture);
                api.TextureStorage2D(resolvedTexture, 1, format, width, height);
                api.CreateFramebuffers(1, &resolvedFramebuffer);
                api.NamedFramebufferTexture(resolvedFramebuffer, gl::kColorAttachment0, resolvedTexture, 0);
                api.NamedFramebufferDrawBuffer(resolvedFramebuffer, buffer);
                api.NamedFramebufferReadBuffer(resolvedFramebuffer, buffer);
            }

            if (const uint32_t error = api.takeError(); error != gl::kNoError)
            {
                fail(error == gl::kOutOfMemory ? "nedostatek pameti" : "ovladac ho odmitl", error);
            }
            if (const uint32_t status = api.CheckNamedFramebufferStatus(framebuffer, gl::kFramebuffer); status != gl::kFramebufferComplete)
            {
                fail("framebuffer neni uplny", status);
            }

            if (!depth && !isShaderResource())
            {
                readback.resize(size_t(descriptor.width) * descriptor.height);
            }
        }

        void release() noexcept
        {
            if (resolvedFramebuffer)
            {
                api.DeleteFramebuffers(1, &resolvedFramebuffer);
            }
            if (resolvedTexture)
            {
                api.DeleteTextures(1, &resolvedTexture);
            }
            if (framebuffer)
            {
                api.DeleteFramebuffers(1, &framebuffer);
            }
            if (texture)
            {
                api.DeleteTextures(1, &texture);
            }
        }

        [[noreturn]] void fail(const char* reason, uint32_t code = 0) const
        {
            char text[128];
            std::snprintf(text, sizeof(text), "OpenGL: target %u x %u nejde vytvorit: %s (0x%04X)",
                          static_cast<unsigned>(descriptor.width), static_cast<unsigned>(descriptor.height), reason,
                          static_cast<unsigned>(code));
            throw std::runtime_error(text);
        }
    };

}
