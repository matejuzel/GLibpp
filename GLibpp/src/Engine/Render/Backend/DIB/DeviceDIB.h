#pragma once

#include "Color.h"
#include "DepthToGray.h"
#include "DeviceBase.h"
#include "DeviceTargetDIB.h"
#include "GeometryPipelineDIB.h"
#include "PresenterGDI.h"
#include "ResidencyDIB.h"

#include <bit>
#include <cstdint>
#include <cstring>     // memcpy (targetCopyColor)
#include <emmintrin.h> // SSE2 (clear)
#include <stdexcept>
#include <string>

namespace GLibpp::Render {

    // forward - kvuli pouziti friend
    template<typename D, typename T> class DeviceBase;

    // forward
    class DeviceDIB;
    class DeviceTargetDIB;

    // alias - schovame pred svetem - pouze pro interni zjednoduseni
    namespace internal {
        using DeviceDIBBase = DeviceBase<DeviceDIB, DeviceTargetDIB>;
    };

    // Backend na procesoru. Sam jen spojuje sve casti - prelozi handly na
    // targety a data a preda je dal:
    //  - ResidencyDIB        co je v pameti (targety, meshe, textury)
    //  - GeometryPipelineDIB  vrcholy, orez a trojuhelniky (vybarvi RasterizerDIB)
    //  - PresenterGDI         hotovy obraz do okna
    // Vlastni ma to, co pracuje s celymi targety: clear a kopie pro zachyceni.
    class DeviceDIB : public internal::DeviceDIBBase
    {
        template<typename D, typename T>
        friend class DeviceBase;   // Base má přístup do private Derived ...Impl(), ktere nemaji byt videt zvenci

    private:

        using Base = internal::DeviceDIBBase;

        ResidencyDIB residency;
        GeometryPipelineDIB geometry;
        PresenterGDI presenter;

        // pocitadla od posledniho frameStatsTake
        FrameStats frameStats;

        // Hloubka se cisti na nejvzdalenejsi hodnotu. Po perspektivnim deleni je
        // NDC z v [-1, 1] (GL konvence, -1 = near rovina), takze far = +1
        // a depth test je "mensi vyhrava" (viz RasterizerDIB).
        static constexpr float kDepthFar = 1.0f;

    public:

        // jmeno backendu do titulku okna - jediny zpusob, jak z beziciho
        // programu poznat, ktery backend opravdu bezi (volba pri startu,
        // Host::runWithBackend; musi souhlasit s Host::backendName)
        static constexpr const char* kBackendName = "DIB";

        // Zarizeni pro okno, ktere ho musi prezit; zadne targety jeste nema
        // (vytvari je FramePipeline pres targetCreate). Okno nemusi byt
        // postavene (build) - present pak nema kam kreslit a nic neudela;
        // testy tak kresli obrazky bez aplikace. Ve hostiteli ho vytvari
        // render vlakno; nic neoveruje a neselze.
        DeviceDIB(Platform::WindowWin32& window)
            : Base(window), presenter(window)
        {
        }

    private:

        // Barevny target, do ktereho se kresli; nullptr = neplatny handle nebo
        // hloubkovy target navazany jako framebuffer (Chyba-17) - kresleni se preskoci.
        Target* colorTarget(TargetHandle h) noexcept
        {
            Target* t = residency.target(h);
            return t && t->isColorUsable() ? t : nullptr;
        }

        // Hloubka k barevnemu targetu; nullptr = nenavazana nebo nesedi
        // rozmer - kresli se bez testu v poradi prikazu.
        Target* depthTargetFor(const Target& color, TargetHandle h) noexcept
        {
            Target* d = residency.target(h);
            return d && d->isDepthUsable() && d->pixelCount() == color.pixelCount()
                && d->descriptor.width == color.descriptor.width ? d : nullptr;
        }

        // Bez noexcept: konstruktor targetu hazi (nulovy rozmer, dosla pamet,
        // DIB sekce). Pri startu vyjimka projde ven, za behu ji chyti
        // DeviceBase::targetResize (nebo captureTargetResize).
        TargetHandle targetCreateImpl(const RenderTargetDescriptor& descriptor)
        {
            return residency.targetCreate(descriptor);
        }

        TargetHandle targetResizeImpl(TargetHandle h, uint32_t width, uint32_t height)
        {
            return residency.targetResize(h, width, height);
        }

        Target& targetGetImpl(TargetHandle h)
        {
            Target* t = residency.target(h);
            if (!t) throw std::runtime_error("Invalid TargetHandle: " + std::to_string(h.index) + ", " + std::to_string(h.generation));
            return *t;
        }

        bool targetIsValidImpl(TargetHandle h) const noexcept { return residency.target(h) != nullptr; }

        // Bez noexcept: geometry zvetsuje pracovni pole a muze dojit
        // pamet - vyjimku chyti DeviceBase::drawMesh / drawMeshBatch.
        void drawMeshImpl(const Context& ctx, Assets::MeshHandle h, const Mtx4& transform, const Core::Color& color, bool wiredFlag)
        {
            MeshView mesh;
            if (!residency.meshView(h, mesh)) return;
            Target* target = colorTarget(ctx.framebufferHandle);
            if (!target) return;

            const auto counts = geometry.drawMesh(ctx, *target, depthTargetFor(*target, ctx.depthbufferHandle),
                                                  mesh, residency.textureView(ctx.texture), transform, color, wiredFlag);
            if (frameStatsOn)
            {
                frameStats.trianglesSubmitted += counts.submitted;
                frameStats.trianglesDrawn += counts.drawn;
            }
        }

        void drawAxisImpl(const Context& ctx, const Mtx4& transform)
        {
            if (Target* target = colorTarget(ctx.framebufferHandle)) geometry.drawAxis(ctx, *target, transform);
        }

        void clearImpl(const Context& ctx) noexcept
        {
            // Hloubka (kdyz je navazana) jede pres tentyz SIMD fill jako barva:
            // je to jen vypln 32bitovym vzorem, takze se posila bitova
            // reprezentace floatu. V Debugu je to podstatne - std::fill_n nad pul
            // milionem floatu je tam skalarni smycka a stalo to ~10 FPS na 1% Low.
            Target* depth = residency.target(ctx.depthbufferHandle);
            if (depth && depth->isDepthUsable())
                clearFill(reinterpret_cast<uint32_t*>(depth->depthbuffer.data()),
                    depth->depthbuffer.size(), std::bit_cast<uint32_t>(kDepthFar));

            if (Target* color = colorTarget(ctx.framebufferHandle))
                clearFill(color->framebuffer, color->pixelCount(), ctx.clearColor.toRGBA());
        }

        // vypln souvisleho pole 32bitovym vzorem (barva i hloubka - hloubka
        // posila bitovou reprezentaci floatu); SSE2 ma kazdy procesor x64
        static void clearFill(uint32_t* dst, size_t size, uint32_t pattern) noexcept
        {
            const __m128i fill = _mm_set1_epi32(static_cast<int>(pattern));

            size_t i = 0;
            for (; i + 4 <= size; i += 4) _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i), fill);
            for (; i < size; ++i) dst[i] = pattern;
        }

        void presentImpl(TargetHandle h) noexcept
        {
            if (const Target* target = residency.target(h)) presenter.present(*target);
        }

        // nahrani dat - vola se na zacatku smycky vykreslovani (pri startu;
        // kdyz dojde pamet, vyjimka projde ven)
        void meshRegisterImpl(Assets::MeshHandle h, const Geometry::MeshData& mesh) { residency.meshAdd(h, mesh); }
        void textureRegisterImpl(Assets::TextureHandle h, const Assets::TextureData& texture) { residency.textureAdd(h, texture); }

        void meshUpdateImpl(Assets::MeshHandle h, const Geometry::MeshData& mesh) noexcept { residency.meshUpdate(h, mesh); }

        // streamovane textury (Streaming-12); vyjimku chyti obal v DeviceBase
        bool textureStreamImpl(Assets::TextureHandle h, PreparedTexture&& texture, PreparedTexture* retired)
        {
            return residency.textureStream(h, std::move(texture), retired);
        }
        void textureReserveImpl(Assets::TextureHandle h) { residency.textureReserve(h); }
        void textureEvictImpl(Assets::TextureHandle h, PreparedTexture* retired = nullptr) noexcept { residency.textureEvict(h, retired); }
        bool textureResidentImpl(Assets::TextureHandle h) const noexcept { return residency.textureResident(h); }

        // render-to-texture: vraceny target jde navazat prikazem SetFramebuffer
        TargetHandle textureTargetGetImpl(Assets::TextureHandle h) noexcept { return residency.textureTarget(h); }

        // kopie barvy target -> target (konec framu: framebuffer -> capture
        // textura, panel ji sampluje pristi frame); soulad rozmeru po resize
        // okna zajistuje prehrani commandu CopyColor (DrawListSubmit.h),
        // mismatch se tise preskoci
        void targetCopyColorImpl(TargetHandle src_h, TargetHandle dst_h) noexcept
        {
            const Target* src = colorTarget(src_h);
            Target* dst = colorTarget(dst_h);
            if (!src || !dst) return;
            if (src->descriptor.width != dst->descriptor.width
                || src->descriptor.height != dst->descriptor.height) return;

            std::memcpy(dst->framebuffer, src->framebuffer, src->pixelCount() * sizeof(uint32_t));
        }

        // vizualizace hloubky: NDC z -> odstin sede (DepthToGray.h)
        void targetCopyDepthGrayImpl(TargetHandle src_h, TargetHandle dst_h) noexcept
        {
            Target* dst = colorTarget(dst_h);
            if (!dst) return;
            const Target* src = depthTargetFor(*dst, src_h);
            if (!src) return;

            convertDepthToGray(src->depthbuffer.data(), dst->framebuffer, src->pixelCount());
        }

        Context createContextImpl() noexcept { return Context{}; }

        FrameStats frameStatsTakeImpl() noexcept
        {
            const FrameStats taken = frameStats;
            frameStats = {};
            return taken;
        }

        void frameStatsResetImpl() noexcept { frameStats = FrameStats{}; }

    };

}
