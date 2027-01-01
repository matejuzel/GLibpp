#pragma once

#include "BackendDefaults.h"
#include "RenderTargetGL.h"
#include "GeometryPipelineGL.h"
#include "GLApi.h"
#include "HandleMap.h"
#include "Log.h"
#include "MeshDrawItem.h"
#include "MeshGL.h"
#include "TextureGL.h"
#include "TriangleCounterGL.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <stdexcept>
#include <optional>
#include <string>
#include <utility>

namespace GLibpp::Render
{

    // Backend na OpenGL 4.6 (backlog Funkce-4). Kresli do textur na GPU, ne do
    // okna; hotovy snimek precte do pameti a ukaze ho tentyz prezenter jako u
    // ostatnich backendu. Cteni ceka na GPU - kopii odstrani az primy
    // prezenter (Present-2).
    //
    // Umi totez co DIB; odchylky popisuje docs/backendy/opengl.html. Volba auto
    // ho zatim nevybira (Host::chooseBackend, Funkce-4).
    //
    // Streamovane textury nahrava render vlakno mezi snimky (vychozi nahravac).
    //
    // GlContext (GLContext) vznika prvni a zanika posledni, na render vlakne;
    // backend sam Windows nezna.
    template <GLContext GlContext>
    class BackendGL : public BackendDefaults
    {
        static constexpr float kDepthFar = 1.0f;   // stejne jako DIB: NDC z, mensi vyhrava

    public:

        // jmeno do titulku okna (musi souhlasit s Host::backendName)
        static constexpr const char* kBackendName = "OpenGL";
        static constexpr BackendFeatures kFeatures = []()
        {
            BackendFeatures features = kAllBackendFeatures;
            features.parallax = false;
            features.displacement = false;
            return features;
        }();

        using Target = RenderTargetGL;

        // Vytvori kontext. Kdyz OpenGL 4.6 na stroji nejde, vyhodi std::runtime_error.
        BackendGL()
            : api(GLApi::load(&GlContext::proc)), geometry(api), counter(api)
        {
            api.GetInteger64v(gl::kMaxShaderStorageBlockSize, &maxBufferBytes);

            const auto text = [this](uint32_t name)
            {
                const unsigned char* s = api.GetString(name);
                return s ? reinterpret_cast<const char*>(s) : "?";
            };
            Core::Log::info("OpenGL: %s, verze %s", text(gl::kRenderer), text(gl::kVersion));
        }

        BackendGL(const BackendGL&) = delete;
        BackendGL& operator=(const BackendGL&) = delete;

    private:

        // poradi clenu = poradi vzniku; vse na GPU zanika driv nez kontext
        GlContext context;
        GLApi api;
        GeometryPipelineGL geometry;
        TriangleCounterGL counter;
        TargetRegistry<RenderTargetGL> targets;
        Core::HandleMap<std::unique_ptr<MeshGL>, Geometry::MeshData> meshes;

        // Prave jedno z obojiho: image se jen vzorkuje, do target (dynamicka
        // textura) se i kresli a zachytava.
        struct Texture
        {
            std::unique_ptr<TextureGL> image;
            TargetHandle target = TARGET_INVALID;
        };
        Core::HandleMap<Texture, Assets::TextureData> textures;
        int64_t maxBufferBytes = 0;
        bool frameStatsOn = false;

        // chyba kresleni vyzvednuta uprostred snimku; ohlasi ji finishFrame
        uint32_t drawError = gl::kNoError;
        bool frameFailing = false;   // probiha rada nepovedenych snimku (hlasi se jen jeji zacatek)

        const Target* behindOf = nullptr;   // target, jehoz kopie (Target::behind) je cerstva

        Target* target(TargetHandle h) noexcept
        {
            return targets.isValid(h) ? &targets.get(h) : nullptr;
        }

        // Pred vznikem targetu, ktery si chyby cte sam: co zbylo z kresleni, se
        // mu nesmi pricist, ale ani ztratit.
        void keepDrawError() noexcept
        {
            const uint32_t error = api.takeError();
            if (drawError == gl::kNoError)
            {
                drawError = error;
            }
        }

        Target* colorTarget(TargetHandle h) noexcept
        {
            Target* t = target(h);
            return t && !t->isDepth() ? t : nullptr;
        }

        const Target* shadowMap(TargetHandle h) noexcept
        {
            const Target* t = target(h);
            return t && t->isDepth() && t->isShaderResource() ? t : nullptr;
        }

        // Obraz nakresleny v color pro povrch, ktery ho zkresli (Material::distortion).
        // Kopie plati, dokud se do obrazu nekresli nic jineho (behindOf). nullptr = nejde
        // vytvorit, povrch se nenakresli.
        const Target* pictureBehind(Target& color) noexcept
        {
            if (behindOf == &color)
            {
                return color.behind.get();
            }
            if (!color.behind && !color.behindFailed)
            {
                RenderTargetDescriptor descriptor = color.descriptor;
                descriptor.samples = 1;
                descriptor.usage = TextureUsage::ShaderResource;
                try
                {
                    keepDrawError();
                    color.behind = std::make_unique<Target>(api, descriptor);
                }
                catch (const std::exception& error)
                {
                    color.behindFailed = true;
                    Core::Log::error("OpenGL: kopie obrazu pro zkresleni nejde vytvorit, povrchy se nekresli: %s", error.what());
                }
            }
            if (!color.behind)
            {
                return nullptr;
            }
            copyColor(color, *color.behind);
            behindOf = &color;
            return color.behind.get();
        }

        // Kopie barvy na karte; to ma jeden vzorek a rozmer from.
        void copyColor(const Target& from, const Target& to) noexcept
        {
            if (from.isMultisampled())
            {
                from.resolveTo(to.framebuffer);
                return;
            }
            api.CopyImageSubData(from.texture, gl::kTexture2D, 0, 0, 0, 0, to.texture, gl::kTexture2D, 0, 0, 0, 0,
                                 int32_t(from.descriptor.width), int32_t(from.descriptor.height), 1);
        }

        // hloubka jineho rozmeru nebo poctu vzorku nez barva se nepripoji (jako DIB)
        const Target* depthTargetFor(const Target& color, TargetHandle h) noexcept
        {
            const Target* d = target(h);
            return d && d->isDepth() && d->descriptor.width == color.descriptor.width
                && d->descriptor.height == color.descriptor.height && d->descriptor.samples == color.descriptor.samples ? d : nullptr;
        }

        TargetHandle createTextureTarget(const Assets::TextureData& texture)
        {
            checkTextureSizeGL(api, texture.width, texture.height);
            const TargetHandle h = targets.add(api, RenderTargetDescriptor::Texture(texture.width, texture.height));
            uploadPixelsGL(api, targets.get(h).texture, texture);
            if (const uint32_t error = api.takeError(); error != gl::kNoError)
            {
                targets.remove(h);
                throw std::runtime_error("OpenGL: obsah textury " + std::to_string(texture.width) + " x " + std::to_string(texture.height)
                    + " nejde nahrat, chyba " + std::to_string(error));
            }
            return h;
        }

        // cislo textury ke vzorkovani, 0 = zadna
        uint32_t sampledTexture(Assets::TextureHandle h) noexcept
        {
            const Texture* texture = textures.find(h);
            if (!texture)
            {
                return 0;
            }
            if (texture->image)
            {
                return texture->image->texture;
            }
            const Target* t = target(texture->target);
            return t ? t->texture : 0;
        }

    public:

        TargetHandle targetCreate(const RenderTargetDescriptor& wanted)
        {
            keepDrawError();
            RenderTargetDescriptor descriptor = wanted;
            descriptor.samples = descriptor.usage == TextureUsage::ShaderResource ? 1 : Target::supportedSamples(api, wanted.samples);
            return targets.add(api, descriptor);
        }

        void pointLightsReserve(uint32_t capacity)
        {
            geometry.reserveLights(capacity);
        }

        void pointLightSet(uint32_t index, const PointLightData& light) noexcept
        {
            geometry.setLight(index, light);
        }

        TargetHandle shadowMapCreate(uint32_t width, uint32_t height)
        {
            return targetCreate(RenderTargetDescriptor::ShadowMap32F(width, height));
        }

        void shadowMapBegin(TargetHandle h, bool clear) noexcept
        {
            if (const Target* map = shadowMap(h); map && clear)
            {
                api.ClearNamedFramebufferfv(map->framebuffer, gl::kDepth, 0, &kDepthFar);
            }
        }

        void shadowMapClear(TargetHandle h, const Viewport& area) noexcept
        {
            if (const Target* map = shadowMap(h))
            {
                // Ne glClearNamedFramebufferfv s nuzkami: ovladac AMD je u nej
                // nedodrzi a smaze celou mapu (zmereno 2026-12-31).
                api.ClearTexSubImage(map->texture, 0, int32_t(area.x), int32_t(area.y), 0,
                                     int32_t(area.width), int32_t(area.height), 1,
                                     gl::kDepthComponent, gl::kFloat, &kDepthFar);
            }
        }

        void shadowMapEnd(TargetHandle) noexcept {}   // cist se smi hned, poradi drzi ovladac

        // novy target vznikne driv, nez stary zanikne; vyjimka necha stary byt
        TargetHandle targetResize(TargetHandle h, uint32_t width, uint32_t height)
        {
            if (!targets.isValid(h) || width == 0 || height == 0)
            {
                return TARGET_INVALID;
            }
            RenderTargetDescriptor descriptor = targets.get(h).descriptor;
            descriptor.width = width;
            descriptor.height = height;
            keepDrawError();
            behindOf = nullptr;
            targets.reset(h, api, descriptor);
            geometry.forgetTargets();
            return h;
        }

        Target& targetGet(TargetHandle h)
        {
            if (!targets.isValid(h))
            {
                throw std::runtime_error("Invalid TargetHandle: " + std::to_string(h.index) + ", " + std::to_string(h.generation));
            }
            return targets.get(h);
        }

        bool targetIsValid(TargetHandle h) const noexcept
        {
            return targets.isValid(h);
        }

        DrawingState createDrawingState() noexcept
        {
            return DrawingState{};
        }

        // jen pri startu; vyjimka projde ven
        void meshRegister(Assets::MeshHandle h, const Geometry::MeshData& mesh)
        {
            keepDrawError();
            auto uploaded = std::make_unique<MeshGL>(api, mesh, maxBufferBytes);
            meshes.put(h) = std::move(uploaded);
        }

        // pocet vrcholu se menit nesmi (MeshGL::update)
        void meshUpdate(Assets::MeshHandle h, const Geometry::MeshData& mesh) noexcept
        {
            if (const std::unique_ptr<MeshGL>* stored = meshes.find(h))
            {
                (*stored)->update(mesh);
            }
        }

        // jen pri startu; vyjimka projde ven
        void vertexShaderRegister(const Assets::VertexProgram& shader)
        {
            geometry.prepare(shader);
            counter.prepare(shader);
        }

        // jen pri startu; vyjimka projde ven a puvodni obsah necha byt
        void textureRegister(Assets::TextureHandle h, const Assets::TextureData& texture)
        {
            if (!texture.isValid())
            {
                return;
            }
            textures.reserve(h);
            keepDrawError();
            Texture fresh;
            if (texture.dynamic)
            {
                fresh.target = createTextureTarget(texture);
            }
            else
            {
                fresh.image = std::make_unique<TextureGL>(api, texture);
            }
            textureEvict(h, nullptr);
            textures.put(h) = std::move(fresh);
        }

        void textureReserve(Assets::TextureHandle h)
        {
            textures.reserve(h);
        }

        // Nahraje obsah mista. Stary uvolni predem, aby v pameti karty nebyly oba;
        // kdyz pak novy nevyjde, vyjimku chyti obal a misto zustane prazdne.
        // Pixely po nahrani preda k uvolneni jinam (retired).
        bool textureStream(Assets::TextureHandle h, PreparedTexture&& texture, PreparedTexture* retired)
        {
            if (!texture.data.isValid())
            {
                return false;
            }
            textures.reserve(h);
            textureEvict(h, nullptr);
            keepDrawError();
            auto image = std::make_unique<TextureGL>(api, texture.data);
            textures.put(h).image = std::move(image);
            if (retired)
            {
                *retired = std::move(texture);
            }
            return true;
        }

        // Obsah je na GPU, k uvolneni jinde neni nic. Rozpracovane kresleni
        // si texturu podrzi ovladac.
        void textureEvict(Assets::TextureHandle h, PreparedTexture*) noexcept
        {
            Texture* texture = textures.find(h);
            if (!texture)
            {
                return;
            }
            texture->image.reset();
            if (const TargetHandle t = std::exchange(texture->target, TARGET_INVALID); targets.isValid(t))
            {
                behindOf = nullptr;
                targets.remove(t);
                geometry.forgetTargets();
            }
            textures.erase(h);
        }

        bool textureResident(Assets::TextureHandle h) const noexcept
        {
            return textures.find(h) != nullptr;
        }

        // Jen dynamicka textura; do staticke se nekresli (vzorkuji se jeji zmensene urovne).
        TargetHandle textureTargetGet(Assets::TextureHandle h) noexcept
        {
            const Texture* texture = textures.find(h);
            return texture ? texture->target : TARGET_INVALID;
        }

        void drawMesh(const DrawingState& drawingState, Assets::MeshHandle h, const Mtx4& transform, const Core::Color& tint, bool wired) noexcept
        {
            const MeshDrawItem item{ transform, tint };
            drawMeshBatch(drawingState, h, &item, 1, wired);
        }

        void drawMeshBatch(const DrawingState& drawingState, Assets::MeshHandle h, const MeshDrawItem* items, uint32_t count, bool wired) noexcept
        {
            const std::unique_ptr<MeshGL>* mesh = meshes.find(h);
            const bool shadowPass = drawingState.shadowPass;
            Target* color = shadowPass ? nullptr : colorTarget(drawingState.framebufferHandle);
            const Target* depth = shadowPass ? shadowMap(drawingState.depthbufferHandle)
                : color ? depthTargetFor(*color, drawingState.depthbufferHandle) : nullptr;
            if (!mesh || !(shadowPass ? depth : color))
            {
                return;
            }
            const Target* shadows = shadowPass ? nullptr : shadowMap(drawingState.shadows.map);
            const Target* pointShadows = shadowPass ? nullptr : shadowMap(drawingState.pointLights.map);
            const Target* behind = nullptr;
            if (drawingState.distorts(wired))
            {
                behind = Assets::usesNormalMap(drawingState.fragmentShader) && textures.find(drawingState.normalMap) ? pictureBehind(*color) : nullptr;
                if (!behind)
                {
                    return;
                }
            }
            else if (color)
            {
                behindOf = nullptr;
            }
            // cist texturu, do ktere se prave kresli, norma nedovoluje: bez textury
            const auto readable = [&](Assets::TextureHandle t)
            {
                const uint32_t texture = sampledTexture(t);
                return color && texture == color->texture ? 0 : texture;
            };
            geometry.drawMesh(drawingState, color, depth, **mesh,
                              readable(drawingState.texture), readable(drawingState.normalMap), shadows ? shadows->texture : 0, pointShadows ? pointShadows->texture : 0, behind ? behind->texture : 0, items, count, wired, frameStatsOn && !shadowPass ? &counter : nullptr);
        }

        void drawAxis(const DrawingState& drawingState, const Mtx4& transform) noexcept
        {
            if (const Target* color = colorTarget(drawingState.framebufferHandle))
            {
                behindOf = nullptr;
                geometry.drawAxis(drawingState, *color, transform);
            }
        }

        void drawQuads(const DrawingState& drawingState, const OverlayQuad* quads, uint32_t count) noexcept
        {
            const Target* const color = colorTarget(drawingState.framebufferHandle);
            const bool hasImage = drawingState.texture != Assets::TEXTURE_HANDLE_INVALID;
            const uint32_t texture = hasImage ? sampledTexture(drawingState.texture) : 0;
            if (!color || (hasImage && texture == 0) || texture == color->texture)
            {
                return;
            }
            behindOf = nullptr;
            geometry.drawQuads(*color, drawingState.getViewport(), texture, quads, count);
        }

        // kopie na GPU; jiny rozmer nebo druh targetu se preskoci
        void targetCopyColor(TargetHandle from, TargetHandle to) noexcept
        {
            const Target* source = colorTarget(from);
            const Target* destination = colorTarget(to);
            if (!source || !destination || source == destination)
            {
                return;
            }
            const RenderTargetDescriptor& d = source->descriptor;
            if (d.width != destination->descriptor.width || d.height != destination->descriptor.height)
            {
                return;
            }
            if (destination->isMultisampled())
            {
                return;   // zachycuje se jen do textur
            }
            behindOf = nullptr;
            copyColor(*source, *destination);
        }

        void targetCopyDepthGray(TargetHandle from, TargetHandle to) noexcept
        {
            const Target* color = colorTarget(to);
            const Target* depth = target(from);
            if (!color || !depth || !depth->isDepth() || depth->descriptor.width != color->descriptor.width
                || depth->descriptor.height != color->descriptor.height)
            {
                return;
            }
            behindOf = nullptr;
            geometry.drawDepthGray(*depth, *color);
        }

        bool depthPanels() const noexcept
        {
            return true;
        }

        void drawDepthPanel(TargetHandle color, TargetHandle depth, const DepthPanel& panel) noexcept
        {
            const Target* const c = colorTarget(color);
            const Target* const d = target(depth);
            if (!c || !d || !d->isDepth() || panel.shadowMap != (d->descriptor.usage == TextureUsage::ShaderResource)
                || (!panel.shadowMap && (d->descriptor.width != c->descriptor.width || d->descriptor.height != c->descriptor.height)))
            {
                return;
            }
            behindOf = nullptr;
            geometry.drawDepthPanel(*c, *d, panel);
        }

        FrameStats frameStatsTake() noexcept
        {
            return frameStatsOn ? counter.take() : FrameStats{};
        }

        void frameStatsEnable(bool on) noexcept
        {
            frameStatsOn = on;
            counter.reset();
        }

        void clear(const DrawingState& drawingState) noexcept
        {
            if (const Target* depth = target(drawingState.depthbufferHandle); depth && depth->isDepth())
            {
                api.ClearNamedFramebufferfv(depth->framebuffer, gl::kDepth, 0, &kDepthFar);
            }

            if (const Target* color = colorTarget(drawingState.framebufferHandle))
            {
                behindOf = nullptr;
                const Core::Color& c = drawingState.clearColor;
                const float value[4] = { float(c.r) / 255.0f, float(c.g) / 255.0f, float(c.b) / 255.0f, float(c.a) / 255.0f };
                api.ClearNamedFramebufferfv(color->framebuffer, gl::kColor, 0, value);
            }
        }

        // Precte snimek z GPU (ceka na nej). Kdyz se to nepovede, vrati prazdny
        // obraz - na obrazovce zustane predchozi - a ohlasi prvni neuspech rady.
        // Radek 0 textury je nahore (GeometryPipelineGL), nic se neprevraci.
        PresentImage finishFrame(TargetHandle h) noexcept
        {
            behindOf = nullptr;
            Target* color = target(h);
            if (!color || color->readback.empty())
            {
                return {};
            }
            const RenderTargetDescriptor& d = color->descriptor;

            if (color->isMultisampled())
            {
                color->resolveTo(color->resolvedFramebuffer);
            }
            api.BindFramebuffer(gl::kReadFramebuffer, color->isMultisampled() ? color->resolvedFramebuffer : color->framebuffer);
            const size_t bytes = color->readback.size() * sizeof(uint32_t);
            api.ReadnPixels(0, 0, int32_t(d.width), int32_t(d.height), gl::kBgra, gl::kUnsignedInt8888Rev,
                            bytes > size_t(std::numeric_limits<int32_t>::max()) ? std::numeric_limits<int32_t>::max() : int32_t(bytes),
                            color->readback.data());

            // jedine cteni chyb za snimek: zachyti i chyby kresleni pred nim
            keepDrawError();
            if (const uint32_t error = std::exchange(drawError, gl::kNoError); error != gl::kNoError) [[unlikely]]
            {
                if (!frameFailing)
                {
                    Core::Log::error("OpenGL: snimek selhal, chyba 0x%04X%s (dalsi se nehlasi, dokud se snimek nepovede)",
                                     static_cast<unsigned>(error), error == gl::kContextLost ? " - ztraceny kontext" : "");
                }
                frameFailing = true;
                return {};
            }
            frameFailing = false;
            return { color->readback.data(), d.width, d.height };
        }

        bool targetRead(TargetHandle h, TargetCopy& out)
        {
            const Target* const t = target(h);
            if (!t)
            {
                return false;
            }
            const RenderTargetDescriptor& d = t->descriptor;
            const size_t count = size_t(d.width) * d.height;
            if (count > size_t(std::numeric_limits<int32_t>::max()) / 4)
            {
                return false;
            }
            keepDrawError();

            std::optional<Target> single;
            if (t->isMultisampled())
            {
                RenderTargetDescriptor one = d;
                one.samples = 1;
                single.emplace(api, one);
                t->resolveTo(single->framebuffer);
            }
            api.BindFramebuffer(gl::kReadFramebuffer, single ? single->framebuffer : t->framebuffer);
            void* pixels = nullptr;
            if (t->isDepth())
            {
                out.depth.resize(count);
                pixels = out.depth.data();
            }
            else
            {
                out.color.resize(count);
                pixels = out.color.data();
            }
            api.ReadnPixels(0, 0, int32_t(d.width), int32_t(d.height), t->isDepth() ? gl::kDepthComponent : gl::kBgra,
                            t->isDepth() ? gl::kFloat : gl::kUnsignedInt8888Rev, int32_t(count * 4), pixels);
            if (const uint32_t error = api.takeError(); error != gl::kNoError)
            {
                throw std::runtime_error("OpenGL: obsah targetu nejde precist, chyba " + std::to_string(error));
            }
            out.width = d.width;
            out.height = d.height;
            return true;
        }
    };

}
