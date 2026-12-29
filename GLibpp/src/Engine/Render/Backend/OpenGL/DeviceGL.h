#pragma once

#include "DeviceBase.h"
#include "DeviceTargetGL.h"
#include "GeometryPipelineGL.h"
#include "GLApi.h"
#include "HandleMap.h"
#include "Log.h"
#include "MeshDrawItem.h"
#include "MeshGL.h"
#include "TextureGL.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace GLibpp::Render {

    // Backend na OpenGL 4.6 (backlog Funkce-4). Kresli do textur na GPU, ne do
    // okna; hotovy snimek precte do pameti a ukaze ho tentyz prezenter jako u
    // ostatnich backendu. Cteni ceka na GPU - kopii odstrani az primy
    // prezenter (Present-2).
    //
    // ROZPRACOVANE: kresli vse z materialu (textury, osvetleni, mlhu) i osy.
    // Neumi zachyceni a kresleni do textury, streamovane textury (plati za ne
    // nahradni), zmenu meshe za behu a statistiku trojuhelniku. Proto ho volba auto nevybira (Host::chooseBackend).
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
            : api(GLApi::load(&Context::proc)), geometry(api)
        {
            api.GetInteger64v(gl::kMaxShaderStorageBlockSize, &maxBufferBytes);

            const auto text = [this](uint32_t name) {
                const unsigned char* s = api.GetString(name);
                return s ? reinterpret_cast<const char*>(s) : "?";
            };
            Core::Log::info("OpenGL: %s, verze %s", text(gl::kRenderer), text(gl::kVersion));
            Core::Log::warning("OpenGL: backend je rozpracovany, zatim bez zachyceni obrazu, kresleni do textury a streamovanych textur");
        }

        DeviceGL(const DeviceGL&) = delete;
        DeviceGL& operator=(const DeviceGL&) = delete;

    private:

        // poradi clenu = poradi vzniku; vse na GPU zanika driv nez kontext
        Context context;
        GLApi api;
        GeometryPipelineGL geometry;
        typename Base::TargetRegistry targets;
        Core::HandleMap<std::unique_ptr<MeshGL>, Geometry::MeshData> meshes;
        Core::HandleMap<std::unique_ptr<TextureGL>, Assets::TextureData> textures;
        int64_t maxBufferBytes = 0;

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
            geometry.forgetTargets();
            return h;
        }

        Target& targetGetImpl(TargetHandle h)
        {
            if (!targets.isValid(h)) throw std::runtime_error("Invalid TargetHandle: " + std::to_string(h.index) + ", " + std::to_string(h.generation));
            return targets.get(h);
        }

        bool targetIsValidImpl(TargetHandle h) const noexcept { return targets.isValid(h); }

        DrawContext createContextImpl() noexcept { return DrawContext{}; }

        Target* colorTarget(TargetHandle h) noexcept
        {
            Target* t = target(h);
            return t && !t->isDepth() ? t : nullptr;
        }

        // hloubka jineho rozmeru nez barva se nepripoji (jako DIB)
        const Target* depthTargetFor(const Target& color, TargetHandle h) noexcept
        {
            const Target* d = target(h);
            return d && d->isDepth() && d->descriptor.width == color.descriptor.width
                && d->descriptor.height == color.descriptor.height ? d : nullptr;
        }

        // jen pri startu; vyjimka projde ven
        void meshRegisterImpl(Assets::MeshHandle h, const Geometry::MeshData& mesh)
        {
            keepDrawError();
            auto uploaded = std::make_unique<MeshGL>(api, mesh, maxBufferBytes);
            meshes.put(h) = std::move(uploaded);
        }

        // jen pri startu; vyjimka projde ven
        void textureRegisterImpl(Assets::TextureHandle h, const Assets::TextureData& texture)
        {
            if (!texture.isValid()) return;
            keepDrawError();
            auto uploaded = std::make_unique<TextureGL>(api, texture);
            textures.put(h) = std::move(uploaded);
        }

        bool textureResidentImpl(Assets::TextureHandle h) const noexcept { return textures.find(h) != nullptr; }

        void drawMeshImpl(const DrawContext& ctx, Assets::MeshHandle h, const Mtx4& transform, const Core::Color& tint, bool wired) noexcept
        {
            const MeshDrawItem item{ transform, tint };
            drawMeshBatchImpl(ctx, h, &item, 1, wired);
        }

        void drawMeshBatchImpl(const DrawContext& ctx, Assets::MeshHandle h, const MeshDrawItem* items, uint32_t count, bool wired) noexcept
        {
            const std::unique_ptr<MeshGL>* mesh = meshes.find(h);
            const Target* color = colorTarget(ctx.framebufferHandle);
            if (!mesh || !color) return;
            const std::unique_ptr<TextureGL>* texture = textures.find(ctx.texture);
            geometry.drawMesh(ctx, *color, depthTargetFor(*color, ctx.depthbufferHandle), **mesh,
                              texture ? texture->get() : nullptr, items, count, wired);
        }

        void drawAxisImpl(const DrawContext& ctx, const Mtx4& transform) noexcept
        {
            if (const Target* color = colorTarget(ctx.framebufferHandle)) geometry.drawAxis(ctx, *color, transform);
        }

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

            if (const Target* color = colorTarget(ctx.framebufferHandle))
            {
                const Core::Color& c = ctx.clearColor;
                const float value[4] = { float(c.r) / 255.0f, float(c.g) / 255.0f, float(c.b) / 255.0f, float(c.a) / 255.0f };
                api.ClearNamedFramebufferfv(color->framebuffer, gl::kColor, 0, value);
            }
        }

        // Precte snimek z GPU (ceka na nej). Kdyz se to nepovede, vrati prazdny
        // obraz - na obrazovce zustane predchozi - a ohlasi prvni neuspech rady.
        // Radek 0 textury je nahore (GeometryPipelineGL), nic se neprevraci.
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
