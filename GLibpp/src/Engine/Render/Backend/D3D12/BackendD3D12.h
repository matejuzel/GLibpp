#pragma once

#include "BackendDefaults.h"
#include "CommandQueueD3D12.h"
#include "D3D12Api.h"
#include "GeometryPipelineD3D12.h"
#include "HandleMap.h"
#include "Log.h"
#include "MeshD3D12.h"
#include "MeshDrawItem.h"
#include "MipmapsD3D12.h"
#include "RenderTargetD3D12.h"
#include "ResourceViewsD3D12.h"
#include "TextureD3D12.h"
#include "UploadMemoryD3D12.h"

#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>

namespace GLibpp::Render {

    // Backend na Direct3D 12 (backlog Funkce-5). Kresli do textur na karte, ne
    // do okna; hotovy snimek precte do pameti a ukaze ho tentyz prezenter jako
    // u ostatnich backendu. Cteni ceka na kartu - kopii odstrani az primy
    // prezenter (Present-2).
    //
    // Umi zatim vsechno krome zachyceni, kresleni do textury,
    // streamovanych textur, meshUpdate a statistiky (etapa 4). Pri vzniku to
    // ohlasi a volba auto ho nevybira (Host::chooseBackend).
    //
    // Context (D3D12Context) vznika prvni a zanika posledni.
    template <D3D12Context Context>
    class BackendD3D12 : public BackendDefaults
    {
    public:

        // jmeno do titulku okna (musi souhlasit s Host::backendName)
        static constexpr const char* kBackendName = "D3D12";

        using Target = RenderTargetD3D12;

        // Pripoji se ke karte. Kdyz Direct3D 12 na stroji nejde, vyhodi std::runtime_error.
        BackendD3D12()
        {
            Core::Log::info("Direct3D 12: %s", context.adapterName());
            Core::Log::warning("Direct3D 12 je rozpracovany: zatim nezachytava obraz a nestreamuje textury");
        }

        BackendD3D12(const BackendD3D12&) = delete;
        BackendD3D12& operator=(const BackendD3D12&) = delete;

    private:

        // poradi clenu = poradi vzniku; vse na karte zanika driv nez spojeni s ni
        Context context;
        CommandQueueD3D12 commands{ context.device() };
        UploadMemoryD3D12 memory{ context.device() };
        ResourceViewsD3D12 views{ context.device() };
        MipmapsD3D12 mipmaps{ context.device() };
        GeometryPipelineD3D12 geometry{ context.device(), memory, views };
        TargetRegistry<RenderTargetD3D12> targets;
        Core::HandleMap<std::unique_ptr<MeshD3D12>, Geometry::MeshData> meshes;
        Core::HandleMap<std::unique_ptr<TextureD3D12>, Assets::TextureData> textures;
        bool frameFailing = false;   // probiha rada nepovedenych snimku (hlasi se jen jeji zacatek)

        Target* target(TargetHandle h) noexcept { return targets.isValid(h) ? &targets.get(h) : nullptr; }

        Target* colorTarget(TargetHandle h) noexcept
        {
            Target* const t = target(h);
            return t && !t->isDepth() ? t : nullptr;
        }

        // hloubka jineho rozmeru se nepouzije (jako na DIB)
        const Target* depthTargetFor(const Target& color, TargetHandle h) noexcept
        {
            const Target* const t = target(h);
            return t && t->isDepth() && t->descriptor.width == color.descriptor.width && t->descriptor.height == color.descriptor.height ? t : nullptr;
        }

        // Po navratu karta nic nedela a data kresleni uz nikdo necte.
        HRESULT submitAndWait() noexcept
        {
            const HRESULT result = commands.submitAndWait();
            memory.reset();
            return result;
        }

    public:

        TargetHandle targetCreate(const RenderTargetDescriptor& descriptor) { return targets.add(context.device(), descriptor); }

        // novy target vznikne driv, nez stary zanikne; vyjimka necha stary byt
        TargetHandle targetResize(TargetHandle h, uint32_t width, uint32_t height)
        {
            if (!targets.isValid(h) || width == 0 || height == 0) return TARGET_INVALID;
            RenderTargetDescriptor descriptor = targets.get(h).descriptor;
            descriptor.width = width;
            descriptor.height = height;
            // zapsane prikazy muzou kreslit do stareho: dokoncit, nez zanikne
            verifyD3D12(submitAndWait(), "zmena rozmeru targetu");
            targets.reset(h, context.device(), descriptor);
            return h;
        }

        // bloky pameti pro data kresleni; v ustalenem behu nepribyvaji
        size_t uploadBlockCount() const noexcept { return memory.blockCount(); }

        Target& targetGet(TargetHandle h)
        {
            if (!targets.isValid(h)) throw std::runtime_error("Invalid TargetHandle: " + std::to_string(h.index) + ", " + std::to_string(h.generation));
            return targets.get(h);
        }

        bool targetIsValid(TargetHandle h) const noexcept { return targets.isValid(h); }

        DrawingState createDrawingState() noexcept { return DrawingState{}; }

        // jen pri startu; vyjimka projde ven
        void meshRegister(Assets::MeshHandle h, const Geometry::MeshData& mesh)
        {
            auto uploaded = std::make_unique<MeshD3D12>(context.device(), commands, mesh);
            meshes.put(h) = std::move(uploaded);
        }

        // jen pri startu; vyjimka projde ven
        void vertexShaderRegister(const Assets::VertexProgram& shader) { geometry.prepare(shader); }

        // jen pri startu; vyjimka projde ven a puvodni obsah necha byt
        void textureRegister(Assets::TextureHandle h, const Assets::TextureData& texture)
        {
            if (!texture.isValid()) return;
            // nahrani dokonci i zapsane kresleni, takze stary obsah smi zaniknout
            auto uploaded = std::make_unique<TextureD3D12>(context.device(), commands, views, mipmaps, texture);
            textures.put(h) = std::move(uploaded);
        }

        bool textureResident(Assets::TextureHandle h) const noexcept { return textures.find(h) != nullptr; }

        void drawMesh(const DrawingState& drawingState, Assets::MeshHandle h, const Mtx4& transform, const Core::Color& tint, bool wired) noexcept
        {
            const MeshDrawItem item{ transform, tint };
            drawMeshBatch(drawingState, h, &item, 1, wired);
        }

        void drawMeshBatch(const DrawingState& drawingState, Assets::MeshHandle h, const MeshDrawItem* items, uint32_t count, bool wired) noexcept
        {
            ID3D12GraphicsCommandList* const list = commands.list();
            const std::unique_ptr<MeshD3D12>* const mesh = meshes.find(h);
            const std::unique_ptr<TextureD3D12>* const texture = textures.find(drawingState.texture);
            const Target* const color = colorTarget(drawingState.framebufferHandle);
            if (!list || !mesh || !color) return;
            geometry.drawMesh(*list, drawingState, *color, depthTargetFor(*color, drawingState.depthbufferHandle), **mesh,
                              texture ? (*texture)->slot() : ResourceViewsD3D12::kNone, items, count, wired);
        }

        void drawAxis(const DrawingState& drawingState, const Mtx4& transform) noexcept
        {
            ID3D12GraphicsCommandList* const list = commands.list();
            const Target* const color = colorTarget(drawingState.framebufferHandle);
            if (list && color) geometry.drawAxis(*list, drawingState, *color, transform);
        }

        // maze cele targety, viewport ho neomezuje
        void clear(const DrawingState& drawingState) noexcept
        {
            ID3D12GraphicsCommandList* const list = commands.list();
            if (!list) return;

            if (const Target* depth = target(drawingState.depthbufferHandle); depth && depth->isDepth())
                list->ClearDepthStencilView(depth->view, D3D12_CLEAR_FLAG_DEPTH, Target::kDepthFar, 0, 0, nullptr);

            if (const Target* color = colorTarget(drawingState.framebufferHandle))
            {
                const Core::Color& c = drawingState.clearColor;
                const float value[4] = { float(c.r) / 255.0f, float(c.g) / 255.0f, float(c.b) / 255.0f, float(c.a) / 255.0f };
                list->ClearRenderTargetView(color->view, value, 0, nullptr);
            }
        }

        // Preda snimek karte, pocka na nej a precte ho. Kdyz se to nepovede,
        // vrati prazdny obraz - na obrazovce zustane predchozi - a ohlasi prvni
        // neuspech rady. Ztracena karta se uz nevrati, prazdne budou i dalsi.
        // Radek 0 textury je nahore, nic se neprevraci.
        PresentImage finishFrame(TargetHandle h) noexcept
        {
            Target* const color = target(h);
            if (!color || !color->download) return {};

            if (ID3D12GraphicsCommandList* const list = commands.list()) recordDownload(*list, *color);
            HRESULT result = submitAndWait();
            void* mapped = nullptr;
            const RenderTargetDescriptor& d = color->descriptor;
            // radky na karte byvaji delsi nez obraz (RowPitch), posledni ale ne
            const size_t rowPitch = color->layout.Footprint.RowPitch, rowBytes = size_t(d.width) * sizeof(uint32_t);
            const D3D12_RANGE read{ 0, rowPitch * (d.height - 1) + rowBytes };
            if (SUCCEEDED(result)) result = color->download->Map(0, &read, &mapped);
            if (FAILED(result)) [[unlikely]]
            {
                reportFailedFrame(result);
                return {};
            }
            for (uint32_t y = 0; y < d.height; ++y)
                std::memcpy(color->readback.data() + size_t(y) * d.width, static_cast<const uint8_t*>(mapped) + y * rowPitch, rowBytes);
            const D3D12_RANGE written{ 0, 0 };
            color->download->Unmap(0, &written);
            frameFailing = false;
            return { color->readback.data(), d.width, d.height };
        }

    private:

        static void recordDownload(ID3D12GraphicsCommandList& list, const Target& color) noexcept
        {
            transitionD3D12(list, *color.texture.Get(), color.drawState(), D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION from{ .pResource = color.texture.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX };
            D3D12_TEXTURE_COPY_LOCATION to{ .pResource = color.download.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };
            to.PlacedFootprint = color.layout;
            list.CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
            transitionD3D12(list, *color.texture.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, color.drawState());
        }

        void reportFailedFrame(HRESULT result) noexcept
        {
            if (frameFailing) return;
            frameFailing = true;
            const HRESULT removed = context.device().GetDeviceRemovedReason();
            try { Core::Log::error("Direct3D 12: snimek selhal: %s (dalsi se nehlasi, dokud se snimek nepovede)", failureTextD3D12(FAILED(removed) ? removed : result).c_str()); }
            catch (...) { Core::Log::error("Direct3D 12: snimek selhal"); }
        }
    };

}
