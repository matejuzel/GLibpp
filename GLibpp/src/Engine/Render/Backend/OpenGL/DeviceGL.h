#pragma once

#include "DeviceBase.h"
#include "DeviceTargetGL.h"
#include "GLApi.h"
#include "Log.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

namespace GLibpp::Render {

    // Backend na OpenGL 4.6 (backlog Funkce-4). Kresli do textur na GPU, ne do
    // okna; hotovy snimek precte do pameti a ukaze ho tentyz prezenter jako u
    // ostatnich backendu. Cteni ceka na GPU - kopii odstrani az primy
    // prezenter (Present-2).
    //
    // ROZPRACOVANE: umi targety, clear a vydani snimku. Meshe, osy, textury ani
    // zachyceni zatim nekresli (tise preskoci), v okne je tedy jen barva
    // pozadi. Proto ho volba auto nevybira (Host::chooseBackend).
    //
    // Context (GLContext) vznika prvni a zanika posledni, na render vlakne;
    // backend sam Windows nezna.
    template <GLContext Context>
    class DeviceGL : public DeviceBase<DeviceGL<Context>, DeviceTargetGL>
    {
        using Base = DeviceBase<DeviceGL<Context>, DeviceTargetGL>;
        template<typename D, typename T>
        friend class DeviceBase;

        static constexpr float kDepthFar = 1.0f;   // stejne jako DIB: NDC z, mensi vyhrava

    public:

        // jmeno do titulku okna (musi souhlasit s Host::backendName)
        static constexpr const char* kBackendName = "OpenGL";

        using typename Base::Target;
        using typename Base::TargetHandle;
        using DrawContext = typename Base::Context;
        using Base::TARGET_INVALID;

        // Vytvori kontext. Kdyz OpenGL 4.6 na stroji nejde, vyhodi std::runtime_error.
        DeviceGL()
            : api(GLApi::load(&Context::proc))
        {
            api.Disable(gl::kDither);   // vychozi je zapnute; barva ma vyjit presne

            const auto text = [this](uint32_t name) {
                const unsigned char* s = api.GetString(name);
                return s ? reinterpret_cast<const char*>(s) : "?";
            };
            Core::Log::info("OpenGL: %s, verze %s", text(gl::kRenderer), text(gl::kVersion));
            Core::Log::warning("OpenGL: backend je rozpracovany, zatim ukaze jen barvu pozadi");
        }

        DeviceGL(const DeviceGL&) = delete;
        DeviceGL& operator=(const DeviceGL&) = delete;

    private:

        // poradi clenu = poradi vzniku; targety zanikaji driv nez kontext
        Context context;
        GLApi api;
        typename Base::TargetRegistry targets;

        // chyba kresleni vyzvednuta uprostred snimku; ohlasi ji finishFrame
        uint32_t drawError = gl::kNoError;
        bool frameFailing = false;   // probiha rada nepovedenych snimku (hlasi se jen jeji zacatek)

        Target* target(TargetHandle h) noexcept { return targets.isValid(h) ? &targets.get(h) : nullptr; }

        // Pred vznikem targetu, ktery si chyby cte sam: co zbylo z kresleni, se
        // mu nesmi pricist, ale ani ztratit.
        void keepDrawError() noexcept
        {
            const uint32_t error = api.takeError();
            if (drawError == gl::kNoError) drawError = error;
        }

        TargetHandle targetCreateImpl(const RenderTargetDescriptor& descriptor)
        {
            keepDrawError();
            return targets.add(api, descriptor);
        }

        // novy target vznikne driv, nez stary zanikne; vyjimka necha stary byt
        TargetHandle targetResizeImpl(TargetHandle h, uint32_t width, uint32_t height)
        {
            if (!targets.isValid(h) || width == 0 || height == 0) return TARGET_INVALID;
            RenderTargetDescriptor descriptor = targets.get(h).descriptor;
            descriptor.width = width;
            descriptor.height = height;
            keepDrawError();
            targets.reset(h, api, descriptor);
            return h;
        }

        Target& targetGetImpl(TargetHandle h)
        {
            if (!targets.isValid(h)) throw std::runtime_error("Invalid TargetHandle: " + std::to_string(h.index) + ", " + std::to_string(h.generation));
            return targets.get(h);
        }

        bool targetIsValidImpl(TargetHandle h) const noexcept { return targets.isValid(h); }

        DrawContext createContextImpl() noexcept { return DrawContext{}; }

        // dalsi etapy Funkce-4
        void drawMeshImpl(const DrawContext&, Assets::MeshHandle, const Mtx4&, const Core::Color&, bool) noexcept {}
        void drawAxisImpl(const DrawContext&, const Mtx4&) noexcept {}

        // Streamovany obsah se zatim nekresli: prevezme se a hned preda k uvolneni.
        // Neuspech by streaming bral jako chvilkovy a tutez texturu by nacital
        // porad znovu. textureResident dal rika ne, takze plati nahradni.
        bool textureStreamImpl(Assets::TextureHandle, PreparedTexture&& texture, PreparedTexture* retired) noexcept
        {
            if (retired) *retired = std::move(texture);
            return true;
        }

        void clearImpl(const DrawContext& ctx) noexcept
        {
            if (const Target* depth = target(ctx.depthbufferHandle); depth && depth->isDepth())
                api.ClearNamedFramebufferfv(depth->framebuffer, gl::kDepth, 0, &kDepthFar);

            if (const Target* color = target(ctx.framebufferHandle); color && !color->isDepth())
            {
                const Core::Color& c = ctx.clearColor;
                const float value[4] = { float(c.r) / 255.0f, float(c.g) / 255.0f, float(c.b) / 255.0f, float(c.a) / 255.0f };
                api.ClearNamedFramebufferfv(color->framebuffer, gl::kColor, 0, value);
            }
        }

        // Precte snimek z GPU (ceka na nej). Kdyz se to nepovede, vrati prazdny
        // obraz - na obrazovce zustane predchozi - a ohlasi prvni neuspech rady.
        // Radky jsou v poradi textury: orientaci (radek 0 nahore) zaridi az
        // kreslici stav geometrie; jednobarevny obraz ji nema.
        PresentImage finishFrameImpl(TargetHandle h) noexcept
        {
            Target* color = target(h);
            if (!color || color->readback.empty()) return {};
            const RenderTargetDescriptor& d = color->descriptor;

            api.BindFramebuffer(gl::kReadFramebuffer, color->framebuffer);
            const size_t bytes = color->readback.size() * sizeof(uint32_t);
            api.ReadnPixels(0, 0, int32_t(d.width), int32_t(d.height), gl::kBgra, gl::kUnsignedInt8888Rev,
                            bytes > size_t(std::numeric_limits<int32_t>::max()) ? std::numeric_limits<int32_t>::max() : int32_t(bytes),
                            color->readback.data());

            // jedine cteni chyb za snimek: zachyti i chyby kresleni pred nim
            keepDrawError();
            if (const uint32_t error = std::exchange(drawError, gl::kNoError); error != gl::kNoError) [[unlikely]]
            {
                if (!frameFailing)
                    Core::Log::error("OpenGL: snimek selhal, chyba 0x%04X%s (dalsi se nehlasi, dokud se snimek nepovede)",
                                     static_cast<unsigned>(error), error == gl::kContextLost ? " - ztraceny kontext" : "");
                frameFailing = true;
                return {};
            }
            frameFailing = false;
            return { color->readback.data(), d.width, d.height };
        }
    };

}
