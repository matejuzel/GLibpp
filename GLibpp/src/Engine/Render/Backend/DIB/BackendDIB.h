#pragma once

#include "BackendDefaults.h"
#include "Color.h"
#include "DepthToGray.h"
#include "RenderTargetDIB.h"
#include "GeometryPipelineDIB.h"
#include "OverlayDIB.h"
#include "ResidencyDIB.h"

#include <bit>
#include <cstdint>
#include <cstring>     // memcpy (targetCopyColor)
#include <emmintrin.h> // SSE2 (clear)
#include <stdexcept>
#include <string>

namespace GLibpp::Render
{

    // Backend na procesoru. Sam jen spojuje sve casti - prelozi handly na
    // targety a data a preda je dal:
    //  - ResidencyDIB        co je v pameti (targety, meshe, textury)
    //  - GeometryPipelineDIB  vrcholy, orez a trojuhelniky (vybarvi RasterizerDIB)
    // Vlastni ma to, co pracuje s celymi targety: clear a kopie pro zachyceni.
    class BackendDIB : public BackendDefaults
    {
    public:

        using Target = RenderTargetDIB;

        // do titulku okna; musi souhlasit s Host::backendName
        static constexpr const char* kBackendName = "DIB";

    private:

        ResidencyDIB residency;
        GeometryPipelineDIB geometry;

        // pocitadla od posledniho frameStatsTake
        FrameStats frameStats;
        bool frameStatsOn = false;

        // Hloubka se cisti na nejvzdalenejsi hodnotu. Po perspektivnim deleni je
        // NDC z v [-1, 1] (GL konvence, -1 = near rovina), takze far = +1
        // a depth test je "mensi vyhrava" (viz RasterizerDIB).
        static constexpr float kDepthFar = 1.0f;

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

        // vypln souvisleho pole 32bitovym vzorem (barva i hloubka - hloubka
        // posila bitovou reprezentaci floatu); SSE2 ma kazdy procesor x64
        static void clearFill(uint32_t* dst, size_t size, uint32_t pattern) noexcept
        {
            const __m128i fill = _mm_set1_epi32(static_cast<int>(pattern));

            size_t i = 0;
            for (; i + 4 <= size; i += 4)
            {
                _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i), fill);
            }
            for (; i < size; ++i)
            {
                dst[i] = pattern;
            }
        }

    public:

        // Bez noexcept: konstruktor targetu hazi (nulovy rozmer, dosla pamet).
        // Pri startu vyjimka projde ven, za behu ji chyti
        // GuardedBackend::targetResize (nebo captureTargetResize).
        TargetHandle targetCreate(const RenderTargetDescriptor& descriptor)
        {
            RenderTargetDescriptor single = descriptor;
            single.samples = 1;   // vyhlazovani hran neumi
            return residency.targetCreate(single);
        }

        TargetHandle targetResize(TargetHandle h, uint32_t width, uint32_t height)
        {
            return residency.targetResize(h, width, height);
        }

        Target& targetGet(TargetHandle h)
        {
            Target* t = residency.target(h);
            if (!t)
            {
                throw std::runtime_error("Invalid TargetHandle: " + std::to_string(h.index) + ", " + std::to_string(h.generation));
            }
            return *t;
        }

        bool targetIsValid(TargetHandle h) const noexcept
        {
            return residency.target(h) != nullptr;
        }

        // Bez noexcept: geometry si nechava zalozni rust pracovnich poli
        // (jinak je pripravi meshRegister) - vyjimku chyti GuardedBackend::drawMesh / drawMeshBatch.
        void drawMesh(const DrawingState& drawingState, Assets::MeshHandle h, const Mtx4& transform, const Core::Color& color, bool wiredFlag)
        {
            MeshView mesh;
            if (!residency.meshView(h, mesh))
            {
                return;
            }
            Target* target = colorTarget(drawingState.framebufferHandle);
            if (!target)
            {
                return;
            }

            const auto counts = geometry.drawMesh(drawingState, *target, depthTargetFor(*target, drawingState.depthbufferHandle),
                                                  mesh, residency.textureView(drawingState.texture), transform, color, wiredFlag);
            if (frameStatsOn)
            {
                frameStats.trianglesSubmitted += counts.submitted;
                frameStats.trianglesDrawn += counts.drawn;
            }
        }

        void drawAxis(const DrawingState& drawingState, const Mtx4& transform)
        {
            if (Target* target = colorTarget(drawingState.framebufferHandle))
            {
                geometry.drawAxis(drawingState, *target, transform);
            }
        }

        void clear(const DrawingState& drawingState) noexcept
        {
            // Hloubka (kdyz je navazana) jede pres tentyz SIMD fill jako barva:
            // je to jen vypln 32bitovym vzorem, takze se posila bitova
            // reprezentace floatu. V Debugu je to podstatne - std::fill_n nad pul
            // milionem floatu je tam skalarni smycka a stalo to ~10 FPS na 1% Low.
            Target* depth = residency.target(drawingState.depthbufferHandle);
            if (depth && depth->isDepthUsable())
            {
                clearFill(reinterpret_cast<uint32_t*>(depth->depthbuffer.data()),
                    depth->depthbuffer.size(), std::bit_cast<uint32_t>(kDepthFar));
            }

            if (Target* color = colorTarget(drawingState.framebufferHandle))
            {
                clearFill(color->framebuffer, color->pixelCount(), drawingState.clearColor.toRGBA());
            }
        }

        // kresli se synchronne, obraz snimku je hned hotovy
        PresentImage finishFrame(TargetHandle h) noexcept
        {
            const Target* target = colorTarget(h);
            if (!target || target->isShaderResource())
            {
                return {};
            }
            return { target->framebuffer, target->descriptor.width, target->descriptor.height };
        }

        // nahrani dat - vola se na zacatku smycky vykreslovani (pri startu;
        // kdyz dojde pamet, vyjimka projde ven)
        void meshRegister(Assets::MeshHandle h, const Geometry::MeshData& mesh)
        {
            geometry.reserveVertices(mesh.positions.size());   // prvni kresleni velkeho meshe pak uprostred behu nealokuje
            residency.meshAdd(h, mesh);
        }

        void textureRegister(Assets::TextureHandle h, const Assets::TextureData& texture)
        {
            residency.textureAdd(h, texture);
        }

        void meshUpdate(Assets::MeshHandle h, const Geometry::MeshData& mesh) noexcept
        {
            residency.meshUpdate(h, mesh);
        }

        // streamovane textury (Streaming-12); vyjimku chyti obal v GuardedBackend
        bool textureStream(Assets::TextureHandle h, PreparedTexture&& texture, PreparedTexture* retired)
        {
            return residency.textureStream(h, std::move(texture), retired);
        }

        void textureReserve(Assets::TextureHandle h)
        {
            residency.textureReserve(h);
        }

        void textureEvict(Assets::TextureHandle h, PreparedTexture* retired = nullptr) noexcept
        {
            residency.textureEvict(h, retired);
        }

        bool textureResident(Assets::TextureHandle h) const noexcept
        {
            return residency.textureResident(h);
        }

        // render-to-texture: vraceny target jde navazat prikazem SetFramebuffer
        TargetHandle textureTargetGet(Assets::TextureHandle h) noexcept
        {
            return residency.textureTarget(h);
        }

        // kopie barvy target -> target (konec framu: framebuffer -> capture
        // textura, panel ji sampluje pristi frame); soulad rozmeru po resize
        // okna zajistuje prehrani commandu CopyColor (DrawListSubmit.h),
        // mismatch se tise preskoci
        void targetCopyColor(TargetHandle src_h, TargetHandle dst_h) noexcept
        {
            const Target* src = colorTarget(src_h);
            Target* dst = colorTarget(dst_h);
            if (!src || !dst)
            {
                return;
            }
            if (src->descriptor.width != dst->descriptor.width
                || src->descriptor.height != dst->descriptor.height)
            {
                return;
            }

            std::memcpy(dst->framebuffer, src->framebuffer, src->pixelCount() * sizeof(uint32_t));
        }

        // vizualizace hloubky: NDC z -> odstin sede (DepthToGray.h)
        void targetCopyDepthGray(TargetHandle src_h, TargetHandle dst_h) noexcept
        {
            Target* dst = colorTarget(dst_h);
            if (!dst)
            {
                return;
            }
            const Target* src = depthTargetFor(*dst, src_h);
            if (!src)
            {
                return;
            }

            convertDepthToGray(src->depthbuffer.data(), dst->framebuffer, src->pixelCount());
        }

        static constexpr BackendFeatures kFeatures{ .overlay = true };

        void drawQuads(const DrawingState& drawingState, const OverlayQuad* quads, uint32_t count) noexcept
        {
            Target* const color = colorTarget(drawingState.framebufferHandle);
            const bool hasImage = drawingState.texture != Assets::TEXTURE_HANDLE_INVALID;
            const TextureView image = hasImage ? residency.textureView(drawingState.texture) : TextureView{};
            if (!color || (hasImage && !image.pixels) || image.pixels == color->framebuffer)
            {
                return;
            }
            OverlayDIB::draw(*color, drawingState.getViewport(), image, quads, count);
        }

        bool depthPanels() const noexcept
        {
            return true;
        }

        // mapu stinu nema; z hloubky bere nejblizsi pixel
        void drawDepthPanel(TargetHandle color_h, TargetHandle depth_h, const DepthPanel& panel) noexcept
        {
            Target* const color = colorTarget(color_h);
            const Target* const depth = color ? depthTargetFor(*color, depth_h) : nullptr;
            if (!depth || panel.shadowMap)
            {
                return;
            }
            const uint32_t width = color->descriptor.width;
            const uint32_t right = std::min(panel.area.x + panel.area.width, width);
            const uint32_t bottom = std::min(panel.area.y + panel.area.height, color->descriptor.height);
            const Viewport& image = panel.image;
            const DistanceGray gray(panel.range);
            for (uint32_t y = panel.area.y; y < bottom; ++y)
            {
                for (uint32_t x = panel.area.x; x < right; ++x)
                {
                    uint32_t level = 0;
                    if (x - image.x < image.width && y - image.y < image.height)   // bez znamenka: mensi nez image.x vyjde obrovske
                    {
                        const uint32_t sourceX = panel.source.x + (2 * (x - image.x) + 1) * panel.source.width / (2 * image.width);
                        const uint32_t sourceY = panel.source.y + (2 * (y - image.y) + 1) * panel.source.height / (2 * image.height);
                        const float z = depth->depthbuffer[size_t(sourceY) * width + sourceX];
                        level = uint32_t(gray(z * 0.5f + 0.5f) * 255.0f + 0.5f);
                    }
                    color->framebuffer[size_t(y) * width + x] = 0xFF000000u | level << 16 | level << 8 | level;
                }
            }
        }

        bool targetRead(TargetHandle h, TargetCopy& out)
        {
            const Target* const t = residency.target(h);
            if (!t)
            {
                return false;
            }
            out.width = t->descriptor.width;
            out.height = t->descriptor.height;
            if (t->isDepthUsable())
            {
                out.depth.reserve(t->depthbuffer.size());
                for (const float z : t->depthbuffer)   // NDC z -1..1
                {
                    out.depth.push_back(z * 0.5f + 0.5f);
                }
                return true;
            }
            if (!colorTarget(h))
            {
                return false;
            }
            out.color.assign(t->framebuffer, t->framebuffer + t->pixelCount());
            return true;
        }

        void drawMeshBatch(const DrawingState& drawingState, Assets::MeshHandle h, const MeshDrawItem* items, uint32_t count, bool wiredFlag)
        {
            drawMeshesOneByOne(*this, drawingState, h, items, count, wiredFlag);
        }

        DrawingState createDrawingState() noexcept
        {
            return DrawingState{};
        }

        FrameStats frameStatsTake() noexcept
        {
            const FrameStats taken = frameStats;
            frameStats = {};
            return taken;
        }

        void frameStatsEnable(bool on) noexcept
        {
            frameStatsOn = on;
            frameStats = FrameStats{};
        }

    };

}
