#pragma once

#include "Color.h"
#include "DeviceContext.h"
#include "FrameStats.h"
#include "MeshData.h"
#include "MeshDrawItem.h"
#include "Mtx4.h"
#include "PreparedTexture.h"
#include "Presenter.h"
#include "RenderTargetDescriptor.h"
#include "ResourceHandles.h"
#include "StableRegistry.h"
#include "TargetHandle.h"
#include "TextureData.h"
#include "VertexProgram.h"

#include <concepts>
#include <type_traits>
#include <cstdint>

namespace GLibpp::Render {

    // Kontrakt backendu (backlog Engine-11): co musi umet trida, ze ktere
    // RenderDevice<Backend> udela zarizeni. Je to obycejna trida s verejnymi
    // metodami; co presne ktera slibuje, je u metody stejneho jmena v
    // RenderDevice.h, jak backend napsat v docs/backendy/kontrakt.html.
    //
    // Backend vola jen obal, a to z render vlakna. Obal za nej chyta vyjimky za
    // behu (targetResize, drawMesh, drawMeshBatch, textureStream), kontroluje
    // data meshe a o statistice ho vola, jen kdyz se zapnuti opravdu meni.
    // Funkce, kde koncept zada noexcept, vyjimku pustit ven nesmi.

    // Vychozi chovani toho, co backend umet nemusi: nic nedela, nebo rekne
    // "neumim". Backend z ni dedi a prekryje, co umi. Metoda se spatnymi
    // parametry vychozi zakryje, takze ji nahlasi koncept, misto aby se tise
    // pouzila vychozi.
    struct BackendDefaults
    {
        using Context = DeviceContext;
        using TargetHandle = Render::TargetHandle;
        static constexpr TargetHandle TARGET_INVALID = Render::TARGET_INVALID;

        // snimek se vydava hned, zadny nezbyva
        PresentImage pendingFrame() noexcept { return {}; }

        // on = nove zapnuti; co se napocitalo a nevyzvedlo, se zahodi
        void frameStatsEnable(bool /*on*/) noexcept {}
        FrameStats frameStatsTake() noexcept { return {}; }

        void meshRegister(Assets::MeshHandle, const Geometry::MeshData&) {}
        void meshUpdate(Assets::MeshHandle, const Geometry::MeshData&) noexcept {}
        void vertexShaderRegister(const Assets::VertexProgram&) {}

        void textureRegister(Assets::TextureHandle, const Assets::TextureData&) {}
        TargetHandle textureTargetGet(Assets::TextureHandle) noexcept { return TARGET_INVALID; }
        void targetCopyColor(TargetHandle, TargetHandle) noexcept {}
        void targetCopyDepthGray(TargetHandle, TargetHandle) noexcept {}

        // streamovane misto zustane prazdne, kresli se nahradni textura
        void textureReserve(Assets::TextureHandle) {}
        bool textureStream(Assets::TextureHandle, PreparedTexture&&, PreparedTexture*) { return false; }
        void textureEvict(Assets::TextureHandle, PreparedTexture*) noexcept {}
        bool textureResident(Assets::TextureHandle) const noexcept { return false; }
    };

    // Davka pro backend, ktery instance kreslit najednou neumi: po jedne.
    // Vyjimku z drawMesh pusti ven, zbytek davky se nenakresli.
    template <typename Backend>
    void drawMeshesOneByOne(Backend& backend, const DeviceContext& ctx, Assets::MeshHandle h,
                            const MeshDrawItem* items, uint32_t count, bool wired)
    {
        for (uint32_t i = 0; i < count; ++i) backend.drawMesh(ctx, h, items[i].transform, items[i].color, wired);
    }

    // Registr targetu, ktery backend drzi: handly ma stejne jako zbytek enginu.
    template <typename Target>
    using TargetRegistry = Core::StableRegistry<Target, RenderTargetTag>;

    // Kdo ma vlastni nahravac textur (TextureUpload.h), musi umet zapojit, co
    // nahravac vyrobi; kdo ho nema, nic nemusi.
    template <typename B>
    concept UploaderComplete = !requires { typename B::TextureUploader; }
        || requires(B& b, typename B::TextureUploader& uploader, Assets::TextureHandle texture, PreparedTexture&& prepared)
        {
            { b.textureAttach(texture, uploader.stage(static_cast<PreparedTexture&&>(prepared))) } -> std::same_as<bool>;
        };

    template <typename B>
    concept RenderBackend = std::default_initializable<B>
        && UploaderComplete<B>
        && requires { { B::kBackendName } -> std::convertible_to<const char*>; typename std::bool_constant<(B::kBackendName != nullptr)>; }   // znamo pri prekladu
        && requires(typename B::Target& target) {
            { target.descriptor } -> std::same_as<RenderTargetDescriptor&>;
            { target.isUsable() } noexcept -> std::same_as<bool>;
        }
        && requires(B& b, const B& constB, const DeviceContext& ctx, const RenderTargetDescriptor& descriptor,
                    TargetHandle target, Assets::MeshHandle mesh, Assets::TextureHandle texture,
                    const Geometry::MeshData& meshData, const Assets::TextureData& textureData,
                    const Assets::VertexProgram& shader, const MeshDrawItem* items, const Mtx4& transform,
                    const Core::Color& color, PreparedTexture&& prepared, PreparedTexture* retired,
                    uint32_t number, bool flag)
        {
            // targety
            { b.targetCreate(descriptor) } -> std::same_as<TargetHandle>;
            { b.targetResize(target, number, number) } -> std::same_as<TargetHandle>;
            { b.targetGet(target) } -> std::same_as<typename B::Target&>;
            { constB.targetIsValid(target) } noexcept -> std::same_as<bool>;

            // assety
            { b.meshRegister(mesh, meshData) } -> std::same_as<void>;
            { b.meshUpdate(mesh, meshData) } noexcept -> std::same_as<void>;
            { b.vertexShaderRegister(shader) } -> std::same_as<void>;
            { b.textureRegister(texture, textureData) } -> std::same_as<void>;
            { b.textureReserve(texture) } -> std::same_as<void>;
            { b.textureStream(texture, static_cast<PreparedTexture&&>(prepared), retired) } -> std::same_as<bool>;
            { b.textureEvict(texture, retired) } noexcept -> std::same_as<void>;
            { constB.textureResident(texture) } noexcept -> std::same_as<bool>;

            // snimek
            { b.createContext() } noexcept -> std::same_as<DeviceContext>;
            { b.clear(ctx) } noexcept -> std::same_as<void>;
            { b.drawMesh(ctx, mesh, transform, color, flag) } -> std::same_as<void>;
            { b.drawMeshBatch(ctx, mesh, items, number, flag) } -> std::same_as<void>;
            { b.drawAxis(ctx, transform) } -> std::same_as<void>;
            { b.finishFrame(target) } noexcept -> std::same_as<PresentImage>;
            { b.pendingFrame() } noexcept -> std::same_as<PresentImage>;

            // zachyceni a kresleni do textury
            { b.textureTargetGet(texture) } noexcept -> std::same_as<TargetHandle>;
            { b.targetCopyColor(target, target) } noexcept -> std::same_as<void>;
            { b.targetCopyDepthGray(target, target) } noexcept -> std::same_as<void>;

            // statistika
            { b.frameStatsEnable(flag) } noexcept -> std::same_as<void>;
            { b.frameStatsTake() } noexcept -> std::same_as<FrameStats>;
        };

}
