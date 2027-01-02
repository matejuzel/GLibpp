#pragma once

#include "BackendDefaults.h"
#include "CommandQueueD3D12.h"
#include "D3D12Api.h"
#include "DeviceLossD3D12.h"
#include "FrameD3D12.h"
#include "GeometryPipelineD3D12.h"
#include "HandleMap.h"
#include "Log.h"
#include "MeshD3D12.h"
#include "MeshMemoryD3D12.h"
#include "MeshDrawItem.h"
#include "MipmapsD3D12.h"
#include "PreparedTexture.h"
#include "RenderTargetD3D12.h"
#include "ResourceViewsD3D12.h"
#include "TextureD3D12.h"
#include "TextureUploaderD3D12.h"
#include "MeshUploaderD3D12.h"
#include "TriangleCounterD3D12.h"
#include "UploadMemoryD3D12.h"

#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace GLibpp::Render
{

    // Backend na Direct3D 12 (backlog Funkce-5). Kresli do textur na karte, ne
    // do okna. Hotovy snimek bud necha na karte a ukaze ho PresenterD3D12
    // (Output = Card), nebo ho precte do pameti pro prezenter, ktery jinak
    // neumi (Memory). Oboji ceka, az karta snimek dokresli.
    //
    // Umi totez co DIB. Volba auto ho zatim nevybira (Host::chooseBackend).
    //
    // Context (D3D12Context) vznika prvni a zanika posledni.
    template <D3D12Context Context, FrameOutputD3D12 Output>
    class BackendD3D12 : public BackendDefaults
    {
    public:

        // jmeno do titulku okna (musi souhlasit s Host::backendName)
        static constexpr const char* kBackendName = "D3D12";
        static constexpr BackendFeatures kFeatures = kAllBackendFeatures;

        using Target = RenderTargetD3D12;
        using TextureUploader = TextureUploaderD3D12<Context>;
        using MeshUploader = MeshUploaderD3D12<Context>;

        // Pripoji se ke karte. Kdyz Direct3D 12 na stroji nejde, vyhodi std::runtime_error.
        BackendD3D12()
        {
            Core::Log::info("Direct3D 12: %s", context.adapterName());
        }

        BackendD3D12(const BackendD3D12&) = delete;
        BackendD3D12& operator=(const BackendD3D12&) = delete;

    private:

        // poradi clenu = poradi vzniku; vse na karte zanika driv nez spojeni s ni
        Context context;
        ResourceViewsD3D12 views{ context.device() };   // fronta drzi i mista v ni
        CommandQueueD3D12 commands{ context.device() };
        UploadMemoryD3D12 memory{ context.device() };
        static constexpr size_t kMeshBatchBytes = size_t(64) << 20;   // kolik pameti smi pri startu zabrat kopie meshu
        MeshMemoryD3D12 meshMemory{ context.device() };
        MipmapsD3D12 mipmaps{ context.device() };
        GeometryPipelineD3D12 geometry{ context.device(), memory, views };
        TriangleCounterD3D12 counter{ context.device() };
        TargetRegistry<RenderTargetD3D12> targets;
        static constexpr bool kReadable = Output == FrameOutputD3D12::Memory;
        FrameD3D12 finished;   // posledni vydany snimek (Card)
        Core::HandleMap<std::shared_ptr<MeshD3D12>, Geometry::MeshData> meshes;   // sdileny, aby ho slo bez alokace predat commands.keep

        // Prave jedno z obojiho: image se jen vzorkuje, do target (dynamicka
        // textura) se i kresli a zachytava.
        struct Texture
        {
            std::shared_ptr<TextureD3D12> image;
            TargetHandle target = TARGET_INVALID;
        };
        Core::HandleMap<Texture, Assets::TextureData> textures;
        bool frameStatsOn = false;
        bool meshUpdateReported = false;   // hlasi se jednou
        bool lost = false;           // karta je pryc; uz navzdy
        bool frameFailing = false;   // probiha rada nepovedenych snimku (hlasi se jen jeji zacatek)

        const Target* behindOf = nullptr;   // target, jehoz kopie (Target::behind) je cerstva

        Target* target(TargetHandle h) noexcept
        {
            return targets.isValid(h) ? &targets.get(h) : nullptr;
        }

        Target* colorTarget(TargetHandle h) noexcept
        {
            Target* const t = target(h);
            return t && !t->isDepth() ? t : nullptr;
        }

        const Target* shadowMap(TargetHandle h) noexcept
        {
            const Target* const t = target(h);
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
                    color.behind = std::make_unique<Target>(context.device(), views, descriptor, false);
                }
                catch (const std::exception& error)
                {
                    color.behindFailed = true;
                    Core::Log::error("Direct3D 12: kopie obrazu pro zkresleni nejde vytvorit, povrchy se nekresli: %s", error.what());
                }
            }
            if (!color.behind)
            {
                return nullptr;
            }
            copyColor(*commands.list(), color, *color.behind);
            behindOf = &color;
            return color.behind.get();
        }

        // Kopie barvy na karte; to ma jeden vzorek a rozmer from.
        static void copyColor(ID3D12GraphicsCommandList& list, const Target& from, const Target& to) noexcept
        {
            if (from.isMultisampled())
            {
                from.resolveTo(list, *to.texture.Get());
                return;
            }
            transitionD3D12(list, *from.texture.Get(), from.drawState(), D3D12_RESOURCE_STATE_COPY_SOURCE);
            transitionD3D12(list, *to.texture.Get(), to.drawState(), D3D12_RESOURCE_STATE_COPY_DEST);
            list.CopyResource(to.texture.Get(), from.texture.Get());
            transitionD3D12(list, *from.texture.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, from.drawState());
            transitionD3D12(list, *to.texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, to.drawState());
        }

        // hloubka jineho rozmeru nebo poctu vzorku se nepouzije (jako na DIB)
        const Target* depthTargetFor(const Target& color, TargetHandle h) noexcept
        {
            const Target* const t = target(h);
            return t && t->isDepth() && t->descriptor.width == color.descriptor.width && t->descriptor.height == color.descriptor.height
                && t->descriptor.samples == color.descriptor.samples ? t : nullptr;
        }

        // Po navratu karta nic nedela a data kresleni uz nikdo necte.
        HRESULT submitAndWait() noexcept
        {
            behindOf = nullptr;
            const HRESULT result = commands.submitAndWait();
            if (!commands.isIdle()) [[unlikely]]
            {
                return result;   // karta data mozna jeste cte
            }
            memory.reset();
            meshMemory.submitted();
            geometry.memoryReset();
            counter.finished();
            return result;
        }

        // Dokonci zapsane kopie meshu; hazi, kdyz je karta neprovede.
        void submitMeshes()
        {
            if (meshMemory.waitingBytes() > 0)
            {
                verifyD3D12(submitAndWait(), "meshe nejdou nahrat");
            }
        }

        // Dynamicka textura je target; naplni se daty a pocka na kartu.
        TargetHandle createTextureTarget(const Assets::TextureData& texture)
        {
            const TargetHandle h = targets.add(context.device(), views, RenderTargetDescriptor::Texture(texture.width, texture.height), kReadable);
            try
            {
                Target& t = targets.get(h);
                const std::string what = textureUploadText(texture);
                const TextureLevelPixels all{ texture.pixels.data(), texture.width, texture.height, 0 };
                const StagedPixelsD3D12 pixels(context.device(), t.texture->GetDesc(), all, what, texture.height);
                if (ID3D12GraphicsCommandList* const list = commands.list())
                {
                    transitionD3D12(*list, *t.texture.Get(), t.drawState(), D3D12_RESOURCE_STATE_COPY_DEST);
                    pixels.record(*list, *t.texture.Get());
                    transitionD3D12(*list, *t.texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, t.drawState());
                }
                verifyD3D12(submitAndWait(), what);
            }
            catch (...)
            {
                targets.remove(h);
                throw;
            }
            return h;
        }

    public:

        TargetHandle targetCreate(const RenderTargetDescriptor& wanted)
        {
            RenderTargetDescriptor descriptor = wanted;
            descriptor.samples = descriptor.usage == TextureUsage::ShaderResource ? 1 : Target::supportedSamples(context.device(), wanted.samples);
            geometry.prepareSamples(descriptor.samples);
            return targets.add(context.device(), views, descriptor, kReadable);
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
            ID3D12GraphicsCommandList* const list = commands.list();
            const Target* const map = shadowMap(h);
            if (!list || !map)
            {
                return;
            }
            transitionD3D12(*list, *map->texture.Get(), map->drawState(), D3D12_RESOURCE_STATE_DEPTH_WRITE);
            if (clear)
            {
                list->ClearDepthStencilView(map->view, D3D12_CLEAR_FLAG_DEPTH, Target::kDepthFar, 0, 0, nullptr);
            }
        }

        void shadowMapClear(TargetHandle h, const Viewport& area) noexcept
        {
            ID3D12GraphicsCommandList* const list = commands.list();
            const Target* const map = shadowMap(h);
            if (list && map)
            {
                const D3D12_RECT part{ LONG(area.x), LONG(area.y), LONG(area.x + area.width), LONG(area.y + area.height) };
                list->ClearDepthStencilView(map->view, D3D12_CLEAR_FLAG_DEPTH, Target::kDepthFar, 0, 1, &part);
            }
        }

        void shadowMapEnd(TargetHandle h) noexcept
        {
            ID3D12GraphicsCommandList* const list = commands.list();
            const Target* const map = shadowMap(h);
            if (list && map)
            {
                transitionD3D12(*list, *map->texture.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE, map->drawState());
            }
        }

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
            // zapsane prikazy muzou kreslit do stareho: dokoncit, nez zanikne
            verifyD3D12(submitAndWait(), "zmena rozmeru targetu");
            targets.reset(h, context.device(), views, descriptor, kReadable);
            return h;
        }

        // bloky pameti pro data kresleni; v ustalenem behu nepribyvaji
        size_t uploadBlockCount() const noexcept
        {
            return memory.blockCount();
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

        // Jen pri startu; vyjimka projde ven. Na kartu se ceka az po davce
        // meshu; posledni dokonci textureRegister nebo uploadFinish.
        void meshRegister(Assets::MeshHandle h, const Geometry::MeshData& mesh)
        {
            if (mesh.customCount == 3)   // jen takovy se umi posouvat (Material::displacement)
            {
                geometry.prepareDisplaced();
            }
            auto uploaded = std::make_shared<MeshD3D12>(meshMemory, commands, mesh);
            meshes.put(h) = std::move(uploaded);
            if (meshMemory.waitingBytes() >= kMeshBatchBytes)
            {
                submitMeshes();
            }
        }

        void meshReserve(Assets::MeshHandle h)
        {
            meshes.reserve(h);
        }

        // Zapoji sit, kterou na kartu dostal nahravac (MeshUploaderD3D12) - bez kopie a bez
        // cekani. Vyjimku chyti obal.
        bool meshAttach(Assets::MeshHandle h, std::shared_ptr<MeshD3D12>&& staged)
        {
            meshEvict(h);
            if (!staged)
            {
                return false;
            }
            if (staged->customCount != 0)
            {
                // posouvani povrchu potrebuje nastaveni karty pripravene uz pri startu (meshRegister)
                throw std::runtime_error("Direct3D 12: streamovana sit nesmi mit vlastni hodnoty vrcholu");
            }
            if (ID3D12Resource* const memoryOfMesh = staged->ownMemory())
            {
                ComPtr<ID3D12Device> owner;
                verifyD3D12(memoryOfMesh->GetDevice(IID_PPV_ARGS(&owner)), "nahrana sit nema zarizeni");
                if (owner.Get() != &context.device())
                {
                    throw std::runtime_error("Direct3D 12: sit je nahrana na jine karte, nez na ktere se kresli");
                }
            }
            meshes.put(h) = std::move(staged);
            return true;
        }

        // Zapsane kresleni muze sit jeste cist, vydrzi do konce snimku.
        void meshEvict(Assets::MeshHandle h) noexcept
        {
            std::shared_ptr<MeshD3D12>* const stored = meshes.find(h);
            if (!stored)
            {
                return;
            }
            commands.keep(std::move(*stored));
            meshes.erase(h);
        }

        // jen pri startu; vyjimka projde ven
        void uploadFinish()
        {
            submitMeshes();
        }

        // pocet vrcholu se menit nesmi (MeshD3D12::update)
        void meshUpdate(Assets::MeshHandle h, const Geometry::MeshData& mesh) noexcept
        {
            const std::shared_ptr<MeshD3D12>* const stored = meshes.find(h);
            if (!stored)
            {
                return;
            }
            try
            {
                (*stored)->update(context.device(), commands, mesh);
            }
            catch (const std::exception& e)
            {
                if (!std::exchange(meshUpdateReported, true))
                {
                    Core::Log::error("%s - mesh se nezmenil (dalsi se nehlasi)", e.what());
                }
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
            submitMeshes();   // jejich neuspech by se jinak ohlasil jako textura
            textures.reserve(h);
            Texture fresh;
            if (texture.dynamic)
            {
                fresh.target = createTextureTarget(texture);
            }
            else
            {
                fresh.image = std::make_shared<TextureD3D12>(context.device(), commands, views, mipmaps, texture);
                commands.keep(fresh.image);
                // hned, aby se pri startu nehromadily kopie vsech textur
                verifyD3D12(submitAndWait(), textureUploadText(texture));
            }
            textureEvict(h, nullptr);
            textures.put(h) = std::move(fresh);
        }

        void textureReserve(Assets::TextureHandle h)
        {
            textures.reserve(h);
        }

        // Nahraje obsah mista. Nahrani se jen zapise a provede se s pristim
        // snimkem, na kartu se neceka; do te doby je v jeji pameti i stary
        // obsah. Kdyz se to nepovede, vyjimku chyti obal a misto zustane
        // prazdne. Pixely po nahrani preda k uvolneni jinam (retired).
        bool textureStream(Assets::TextureHandle h, PreparedTexture&& texture, PreparedTexture* retired)
        {
            if (!texture.data.isValid())
            {
                return false;
            }
            textures.reserve(h);
            textureEvict(h, nullptr);
            auto image = std::make_shared<TextureD3D12>(context.device(), commands, views, mipmaps, texture.data);
            textures.put(h).image = std::move(image);
            if (retired)
            {
                *retired = std::move(texture);
            }
            return true;
        }

        // Zapoji texturu, kterou na kartu dostal nahravac (TextureUploaderD3D12) -
        // bez kopie a bez cekani. Kdyz se to nepovede, vyjimku chyti obal a misto
        // zustane prazdne.
        bool textureAttach(Assets::TextureHandle h, StagedTextureD3D12&& staged)
        {
            textureEvict(h, nullptr);
            if (staged.status() != StagedStatus::Ready)
            {
                return false;
            }
            ComPtr<ID3D12Device> owner;
            verifyD3D12(staged.content.texture->GetDevice(IID_PPV_ARGS(&owner)), "nahrana textura nema zarizeni");
            if (owner.Get() != &context.device())
            {
                throw std::runtime_error("Direct3D 12: textura je nahrana na jine karte, nez na ktere se kresli");
            }
            auto image = std::make_shared<TextureD3D12>(context.device(), views, std::move(staged.content));
            textures.put(h).image = std::move(image);
            return true;
        }

        // Obsah je na karte, k uvolneni jinde neni nic. Zapsane kresleni ho
        // muze jeste cist: textura vydrzi do konce snimku, na target se pocka.
        void textureEvict(Assets::TextureHandle h, PreparedTexture*) noexcept
        {
            Texture* const texture = textures.find(h);
            if (!texture)
            {
                return;
            }
            commands.keep(std::move(texture->image));
            if (const TargetHandle t = std::exchange(texture->target, TARGET_INVALID); targets.isValid(t))
            {
                submitAndWait();
                targets.remove(t);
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
            const Texture* const texture = textures.find(h);
            return texture ? texture->target : TARGET_INVALID;
        }

        void drawMesh(const DrawingState& drawingState, Assets::MeshHandle h, const Mtx4& transform, const Core::Color& tint, bool wired) noexcept
        {
            const MeshDrawItem item{ transform, tint };
            drawMeshBatch(drawingState, h, &item, 1, wired);
        }

        void drawMeshBatch(const DrawingState& drawingState, Assets::MeshHandle h, const MeshDrawItem* items, uint32_t count, bool wired) noexcept
        {
            ID3D12GraphicsCommandList* const list = commands.list();
            const std::shared_ptr<MeshD3D12>* const mesh = meshes.find(h);
            const bool shadowPass = drawingState.shadowPass;
            Target* const color = shadowPass ? nullptr : colorTarget(drawingState.framebufferHandle);
            const Target* const depth = shadowPass ? shadowMap(drawingState.depthbufferHandle)
                : color ? depthTargetFor(*color, drawingState.depthbufferHandle) : nullptr;
            if (!list || !mesh || !(shadowPass ? depth : color))
            {
                return;
            }
            const Target* const shadows = shadowPass ? nullptr : shadowMap(drawingState.shadows.map);
            const Target* const pointShadows = shadowPass ? nullptr : shadowMap(drawingState.pointLights.map);

            const Target* rendered[3] = {};   // textury, do kterych se jindy kresli
            const auto slotOf = [&](Assets::TextureHandle wanted, const Target*& from) -> uint32_t
            {
                const Texture* const texture = textures.find(wanted);
                if (!texture)
                {
                    return ResourceViewsD3D12::kNone;
                }
                if (texture->image)
                {
                    return texture->image->slot();
                }
                // cist texturu, do ktere se prave kresli, nejde: bez textury
                from = target(texture->target);
                if (from == color)
                {
                    from = nullptr;
                }
                return from ? from->sampled->index : ResourceViewsD3D12::kNone;
            };
            const uint32_t slot = slotOf(drawingState.texture, rendered[0]);
            const uint32_t normalMap = shadowPass ? ResourceViewsD3D12::kNone : slotOf(drawingState.normalMap, rendered[1]);
            if (rendered[1] == rendered[0])
            {
                rendered[1] = nullptr;   // tataz textura prejde jen jednou
            }
            if (drawingState.distorts(wired))
            {
                const bool bends = Assets::usesNormalMap(drawingState.fragmentShader) && normalMap != ResourceViewsD3D12::kNone;
                rendered[2] = bends ? pictureBehind(*color) : nullptr;
                if (!rendered[2])
                {
                    return;
                }
            }
            else if (color)
            {
                behindOf = nullptr;
            }
            for (const Target* const t : rendered)
            {
                if (t)
                {
                    transitionD3D12(*list, *t->texture.Get(), t->drawState(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                }
            }
            geometry.drawMesh(*list, drawingState, color, depth, **mesh,
                              slot, normalMap, surfaceMapsOf(drawingState, **mesh), shadows ? shadows->sampled->index : ResourceViewsD3D12::kNone,
                              pointShadows ? pointShadows->sampled->index : ResourceViewsD3D12::kNone,
                              rendered[2] ? rendered[2]->sampled->index : ResourceViewsD3D12::kNone, items, count, wired,
                              frameStatsOn && !shadowPass ? &counter : nullptr);
            for (const Target* const t : rendered)
            {
                if (t)
                {
                    transitionD3D12(*list, *t->texture.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, t->drawState());
                }
            }
        }

        // Mapy, podle kterych se posouva povrch (Material::displacement a measured); bez nich zustane puvodni.
        SurfaceMapsD3D12 surfaceMapsOf(const DrawingState& drawingState, const MeshD3D12& mesh) const noexcept
        {
            SurfaceMapsD3D12 maps;
            if (!drawingState.movesSurface() || mesh.customCount != 3 || !drawingState.vertexShader->displaceable) [[likely]]
            {
                return maps;
            }
            const auto slotOf = [this](Assets::TextureHandle wanted)
            {
                const Texture* const map = textures.find(wanted);
                return map && map->image ? map->image->slot() : ResourceViewsD3D12::kNone;
            };
            if (drawingState.displacement > 0.0f)
            {
                maps.relief = slotOf(drawingState.displacementMap);
            }
            if (drawingState.measured.heightRange > 0.0f)
            {
                maps.measured = slotOf(drawingState.measured.map);
            }
            return maps;
        }

        void drawAxis(const DrawingState& drawingState, const Mtx4& transform) noexcept
        {
            ID3D12GraphicsCommandList* const list = commands.list();
            const Target* const color = colorTarget(drawingState.framebufferHandle);
            if (list && color)
            {
                behindOf = nullptr;
                geometry.drawAxis(*list, drawingState, *color, transform);
            }
        }

        void drawQuads(const DrawingState& drawingState, const OverlayQuad* quads, uint32_t count) noexcept
        {
            ID3D12GraphicsCommandList* const list = commands.list();
            const Target* const color = colorTarget(drawingState.framebufferHandle);
            if (!list || !color)
            {
                return;
            }
            uint32_t slot = ResourceViewsD3D12::kNone;
            const Target* rendered = nullptr;   // obrazek, do ktereho se jindy kresli
            if (drawingState.texture != Assets::TEXTURE_HANDLE_INVALID)
            {
                const Texture* const texture = textures.find(drawingState.texture);
                if (texture && texture->image)
                {
                    slot = texture->image->slot();
                }
                else if (texture)
                {
                    rendered = target(texture->target);
                    slot = rendered && rendered != color ? rendered->sampled->index : ResourceViewsD3D12::kNone;
                }
                if (slot == ResourceViewsD3D12::kNone)
                {
                    return;
                }
            }
            behindOf = nullptr;
            if (rendered)
            {
                transitionD3D12(*list, *rendered->texture.Get(), rendered->drawState(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            }
            geometry.drawQuads(*list, *color, drawingState.getViewport(), slot, quads, count);
            if (rendered)
            {
                transitionD3D12(*list, *rendered->texture.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, rendered->drawState());
            }
        }

        // kopie na karte; jiny rozmer nebo druh targetu se preskoci
        void targetCopyColor(TargetHandle from, TargetHandle to) noexcept
        {
            ID3D12GraphicsCommandList* const list = commands.list();
            const Target* const source = colorTarget(from);
            const Target* const destination = colorTarget(to);
            if (!list || !source || !destination || source == destination)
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
            copyColor(*list, *source, *destination);
        }

        void targetCopyDepthGray(TargetHandle from, TargetHandle to) noexcept
        {
            ID3D12GraphicsCommandList* const list = commands.list();
            const Target* const color = colorTarget(to);
            const Target* const depth = target(from);
            if (!list || !color || !depth || !depth->isDepth() || depth->descriptor.width != color->descriptor.width
                || depth->descriptor.height != color->descriptor.height)
            {
                return;
            }
            transitionD3D12(*list, *depth->texture.Get(), depth->drawState(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            behindOf = nullptr;
            geometry.drawDepthGray(*list, *depth, *color);
            transitionD3D12(*list, *depth->texture.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, depth->drawState());
        }

        bool depthPanels() const noexcept
        {
            return true;
        }

        void drawDepthPanel(TargetHandle color, TargetHandle depth, const DepthPanel& panel) noexcept
        {
            ID3D12GraphicsCommandList* const list = commands.list();
            const Target* const c = colorTarget(color);
            const Target* const d = target(depth);
            if (!list || !c || !d || !d->isDepth() || panel.shadowMap != (d->descriptor.usage == TextureUsage::ShaderResource)
                || (!panel.shadowMap && (d->descriptor.width != c->descriptor.width || d->descriptor.height != c->descriptor.height)))
            {
                return;
            }
            // rozsah mapy stinu cte i vertex shader
            constexpr D3D12_RESOURCE_STATES kForShaders = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
            transitionD3D12(*list, *d->texture.Get(), d->drawState(), kForShaders);
            behindOf = nullptr;
            geometry.drawDepthPanel(*list, *c, *d, panel);
            transitionD3D12(*list, *d->texture.Get(), kForShaders, d->drawState());
        }

        // dokonci zapsane kresleni a pocka
        FrameStats frameStatsTake() noexcept
        {
            if (!frameStatsOn)
            {
                return {};
            }
            if (counter.recorded())
            {
                submitAndWait();   // po finishFrame uz neni na co cekat
            }
            return counter.take(commands);
        }

        void frameStatsEnable(bool on) noexcept
        {
            submitAndWait();
            counter.take(commands);   // zahodit
            frameStatsOn = on;
        }

        // maze cele targety, viewport ho neomezuje
        void clear(const DrawingState& drawingState) noexcept
        {
            ID3D12GraphicsCommandList* const list = commands.list();
            if (!list)
            {
                return;
            }

            if (const Target* depth = target(drawingState.depthbufferHandle); depth && depth->isDepth())
            {
                list->ClearDepthStencilView(depth->view, D3D12_CLEAR_FLAG_DEPTH, Target::kDepthFar, 0, 0, nullptr);
            }

            if (const Target* color = colorTarget(drawingState.framebufferHandle))
            {
                behindOf = nullptr;
                const Core::Color& c = drawingState.clearColor;
                const float value[4] = { float(c.r) / 255.0f, float(c.g) / 255.0f, float(c.b) / 255.0f, float(c.a) / 255.0f };
                list->ClearRenderTargetView(color->view, value, 0, nullptr);
            }
        }

        // Preda snimek karte, pocka na nej a podle Output ho precte. Kdyz se to nepovede,
        // vrati prazdny obraz - na obrazovce zustane predchozi - a ohlasi prvni
        // neuspech rady. Ztracena karta se uz nevrati, prazdne budou i dalsi (deviceLost).
        // Radek 0 textury je nahore, nic se neprevraci.
        PresentImage finishFrame(TargetHandle h) noexcept
        {
            Target* const color = target(h);
            if (!color || color->isDepth() || color->isShaderResource())
            {
                return {};
            }
            if (color->resolved)
            {
                if (ID3D12GraphicsCommandList* const list = commands.list())
                {
                    color->resolveTo(*list, *color->resolved.Get());
                }
            }
            if constexpr (Output == FrameOutputD3D12::Card)
            {
                if (const HRESULT result = submitAndWait(); FAILED(result)) [[unlikely]]
                {
                    reportFailedFrame(result);
                    return {};
                }
                frameFailing = false;
                finished = { &context.device(), &color->picture(), color->drawState() };
                return { nullptr, color->descriptor.width, color->descriptor.height, &finished };
            }
            else
            {
                return readFrame(*color);
            }
        }

        bool deviceLost() const noexcept
        {
            return lost;
        }

        bool targetRead(TargetHandle h, TargetCopy& out)
        {
            const Target* const source = target(h);
            if (!source)
            {
                return false;
            }
            const RenderTargetDescriptor& d = source->descriptor;
            Target copy(context.device(), views, RenderTargetDescriptor::FramebufferRGBA32bit(d.width, d.height), true);
            ID3D12GraphicsCommandList* const list = commands.list();
            if (!list)
            {
                return false;
            }
            if (source->isDepth())
            {
                // mapa stinu uz je pro shader pripravena; prechod do tehoz stavu nejde
                const bool readable = source->drawState() == D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
                if (!readable)
                {
                    transitionD3D12(*list, *source->texture.Get(), source->drawState(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                }
                geometry.drawDepthBits(*list, *source, copy);
                if (!readable)
                {
                    transitionD3D12(*list, *source->texture.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, source->drawState());
                }
            }
            else if (source->isMultisampled())
            {
                source->resolveTo(*list, *copy.texture.Get());
            }
            else
            {
                transitionD3D12(*list, *source->texture.Get(), source->drawState(), D3D12_RESOURCE_STATE_COPY_SOURCE);
                transitionD3D12(*list, *copy.texture.Get(), copy.drawState(), D3D12_RESOURCE_STATE_COPY_DEST);
                // jen uroven 0: textura muze mit i zmensene
                const D3D12_TEXTURE_COPY_LOCATION from{ .pResource = source->texture.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0 };
                const D3D12_TEXTURE_COPY_LOCATION to{ .pResource = copy.texture.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0 };
                list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
                transitionD3D12(*list, *copy.texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, copy.drawState());
                transitionD3D12(*list, *source->texture.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, source->drawState());
            }
            verifyD3D12(download(copy), "obsah targetu nejde precist");

            if (source->isDepth())
            {
                out.depth.resize(copy.readback.size());
                std::memcpy(out.depth.data(), copy.readback.data(), copy.readback.size() * sizeof(float));
            }
            else
            {
                out.color = std::move(copy.readback);
            }
            out.width = d.width;
            out.height = d.height;
            return true;
        }

    private:

        PresentImage readFrame(Target& target) noexcept
        {
            if (const HRESULT result = download(target); FAILED(result)) [[unlikely]]
            {
                reportFailedFrame(result);
                return {};
            }
            frameFailing = false;
            return { target.readback.data(), target.descriptor.width, target.descriptor.height };
        }

        // Zkopiruje barvu do target.readback a pocka na kartu.
        HRESULT download(Target& target) noexcept
        {
            Target* const color = &target;

            if (ID3D12GraphicsCommandList* const list = commands.list())
            {
                recordDownload(*list, *color);
            }
            HRESULT result = submitAndWait();
            void* mapped = nullptr;
            const RenderTargetDescriptor& d = color->descriptor;
            // radky na karte byvaji delsi nez obraz (RowPitch), posledni ale ne
            const size_t rowPitch = color->layout.Footprint.RowPitch, rowBytes = size_t(d.width) * sizeof(uint32_t);
            const D3D12_RANGE read{ 0, rowPitch * (d.height - 1) + rowBytes };
            if (SUCCEEDED(result))
            {
                result = color->download->Map(0, &read, &mapped);
            }
            if (FAILED(result)) [[unlikely]]
            {
                return result;
            }
            for (uint32_t y = 0; y < d.height; ++y)
            {
                std::memcpy(color->readback.data() + size_t(y) * d.width, static_cast<const uint8_t*>(mapped) + y * rowPitch, rowBytes);
            }
            const D3D12_RANGE written{ 0, 0 };
            color->download->Unmap(0, &written);
            return S_OK;
        }

        static void recordDownload(ID3D12GraphicsCommandList& list, const Target& color) noexcept
        {
            transitionD3D12(list, color.picture(), color.drawState(), D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION from{ .pResource = &color.picture(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX };
            D3D12_TEXTURE_COPY_LOCATION to{ .pResource = color.download.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };
            to.PlacedFootprint = color.layout;
            list.CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
            transitionD3D12(list, color.picture(), D3D12_RESOURCE_STATE_COPY_SOURCE, color.drawState());
        }

        void reportFailedFrame(HRESULT result) noexcept
        {
            const HRESULT removed = context.device().GetDeviceRemovedReason();
            const bool lostNow = FAILED(removed) && !lost;
            lost = FAILED(removed);
            if (frameFailing && !lostNow)
            {
                return;
            }
            frameFailing = true;
            try
            {
                Core::Log::error("Direct3D 12: snimek selhal: %s (dalsi se nehlasi, dokud se snimek nepovede)", failureTextD3D12(FAILED(removed) ? removed : result).c_str());
            }
            catch (...)
            {
                Core::Log::error("Direct3D 12: snimek selhal");
            }
            if (lostNow)
            {
                reportLostDeviceD3D12(context.device());
            }
        }
    };

}
