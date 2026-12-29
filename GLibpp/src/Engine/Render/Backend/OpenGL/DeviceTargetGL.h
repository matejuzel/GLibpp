#pragma once

#include "DeviceTargetBase.h"
#include "GLApi.h"
#include "RenderTargetDescriptor.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace GLibpp::Render {

    // Target v pameti GPU: textura a framebuffer object, ve kterem je jedina.
    // Podle popisu (isDepthFormat) barva RGBA8, nebo hloubka ve floatu.
    // Rozmer nemeni - pri zmene ho zarizeni postavi znovu (StableRegistry::reset).
    // Konstruktor hazi pri nulovem nebo prilis velkem rozmeru a nedostatku
    // pameti a nic po sobe nenecha. Vznika, pouziva se i zanika s aktivnim
    // kontextem, jehoz tabulka funkci (api) ho musi prezit. Chybu, ktera na
    // kontextu zbyla odjinud, musi volajici vyzvednout predem - jinak by se
    // pricetla tomuhle targetu.
    class DeviceTargetGL : public DeviceTargetBase<DeviceTargetGL>
    {
        const GLApi& api;

    public:

        uint32_t texture = 0;
        uint32_t framebuffer = 0;

        // barva okna: sem se snimek cte z GPU (0xAARRGGBB); jinak prazdne
        std::vector<uint32_t> readback;

        DeviceTargetGL(const GLApi& api, const RenderTargetDescriptor& descriptor)
            : DeviceTargetBase(descriptor), api(api)
        {
            constexpr uint32_t kMax = uint32_t(std::numeric_limits<int32_t>::max());
            if (descriptor.width < 1 || descriptor.height < 1 || descriptor.width > kMax || descriptor.height > kMax)
                fail("neplatny rozmer");

            try {
                create();
            }
            catch (...) {
                release();
                throw;
            }
        }

        ~DeviceTargetGL() { release(); }

        DeviceTargetGL(const DeviceTargetGL&) = delete;
        DeviceTargetGL& operator=(const DeviceTargetGL&) = delete;

        bool isDepth() const noexcept { return isDepthFormat(descriptor.format); }

        // textura pro sampling; do okna se neposila
        bool isShaderResource() const noexcept { return descriptor.usage == TextureUsage::ShaderResource; }

    private:

        void create()
        {
            const int32_t width = int32_t(descriptor.width), height = int32_t(descriptor.height);
            const bool depth = isDepth();

            api.CreateTextures(gl::kTexture2D, 1, &texture);
            api.TextureStorage2D(texture, 1, depth ? gl::kDepthComponent32F : gl::kRgba8, width, height);
            // vzorkuje se jen uroven 0, linearne jako na DIB; vychozi filtr by bral nejblizsi texel
            if (!depth && isShaderResource()) api.TextureParameteri(texture, gl::kTextureMinFilter, int32_t(gl::kLinear));

            api.CreateFramebuffers(1, &framebuffer);
            api.NamedFramebufferTexture(framebuffer, depth ? gl::kDepthAttachment : gl::kColorAttachment0, texture, 0);
            const uint32_t buffer = depth ? gl::kNone : gl::kColorAttachment0;
            api.NamedFramebufferDrawBuffer(framebuffer, buffer);
            api.NamedFramebufferReadBuffer(framebuffer, buffer);

            if (const uint32_t error = api.takeError(); error != gl::kNoError)
                fail(error == gl::kOutOfMemory ? "nedostatek pameti" : "ovladac ho odmitl", error);
            if (const uint32_t status = api.CheckNamedFramebufferStatus(framebuffer, gl::kFramebuffer); status != gl::kFramebufferComplete)
                fail("framebuffer neni uplny", status);

            if (!depth && !isShaderResource()) readback.resize(size_t(descriptor.width) * descriptor.height);
        }

        void release() noexcept
        {
            if (framebuffer) api.DeleteFramebuffers(1, &framebuffer);
            if (texture) api.DeleteTextures(1, &texture);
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
