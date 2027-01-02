#pragma once

#include "Color.h"
#include "DrawingState.h"
#include "FrameStats.h"
#include "MeshData.h"
#include "MeshDrawItem.h"
#include "Mtx4.h"
#include "Overlay.h"
#include "PreparedTexture.h"
#include "Presenter.h"
#include "RenderTargetDescriptor.h"
#include "ResourceHandles.h"
#include "SplitView.h"
#include "TargetCopy.h"
#include "TargetHandle.h"
#include "TextureData.h"
#include "VertexProgram.h"

#include <concepts>
#include <type_traits>
#include <cstdint>

namespace GLibpp::Render
{

    // Kontrakt backendu (backlog Engine-11): co musi umet trida, ze ktere
    // GuardedBackend<Backend> udela hlidany backend. Je to obycejna trida s verejnymi
    // metodami; co presne ktera slibuje, je u metody stejneho jmena v
    // GuardedBackend.h, jak backend napsat v docs/backendy/kontrakt.html.
    //
    // Backend vola jen obal, a to z render vlakna. Obal za nej chyta vyjimky za
    // behu (targetResize, targetRead, drawMesh, drawMeshBatch, textureStream), kontroluje
    // data meshe a o statistice ho vola, jen kdyz se zapnuti opravdu meni.
    // Funkce, kde koncept zada noexcept, vyjimku pustit ven nesmi. Co umet
    // nemusi, zdedi z BackendDefaults (BackendDefaults.h).

    // Kdo ma vlastni nahravac textur (TextureUpload.h), musi umet zapojit, co
    // nahravac vyrobi; kdo ho nema, nic nemusi.
    template <typename B>
    concept UploaderComplete = !requires { typename B::TextureUploader; }
        || requires(B& b, typename B::TextureUploader& uploader, Assets::TextureHandle texture, PreparedTexture&& prepared)
        {
            { b.textureAttach(texture, uploader.stage(static_cast<PreparedTexture&&>(prepared))) } -> std::same_as<bool>;
        };

    // Totez pro nahravac siti (MeshStreaming.h).
    template <typename B>
    concept MeshUploaderComplete = !requires { typename B::MeshUploader; }
        || requires(B& b, typename B::MeshUploader& uploader, Assets::MeshHandle mesh, const Geometry::MeshData& data)
        {
            { b.meshAttach(mesh, uploader.stage(data)) } -> std::same_as<bool>;
        };

    template <typename B>
    concept RenderBackend = std::default_initializable<B>
        && UploaderComplete<B>
        && MeshUploaderComplete<B>
        && requires { { B::kBackendName } -> std::convertible_to<const char*>; typename std::bool_constant<(B::kBackendName != nullptr)>; }   // znamo pri prekladu
        && requires(typename B::Target& target) {
            { target.descriptor } -> std::same_as<RenderTargetDescriptor&>;
            { target.isUsable() } noexcept -> std::same_as<bool>;
        }
        && requires(B& b, const B& constB, const DrawingState& drawingState, const RenderTargetDescriptor& descriptor,
                    TargetHandle target, Assets::MeshHandle mesh, Assets::TextureHandle texture,
                    const Geometry::MeshData& meshData, const Assets::TextureData& textureData,
                    const Assets::VertexProgram& shader, const MeshDrawItem* items, const Mtx4& transform,
                    const Core::Color& color, PreparedTexture&& prepared, PreparedTexture* retired,
                    uint32_t number, const PointLightData& light, bool flag, TargetCopy& copy, const DepthPanel& panel, const Viewport& area,
                    const OverlayQuad* quads)
        {
            // targety
            { b.targetCreate(descriptor) } -> std::same_as<TargetHandle>;
            { b.targetResize(target, number, number) } -> std::same_as<TargetHandle>;
            { b.targetGet(target) } -> std::same_as<typename B::Target&>;
            { constB.targetIsValid(target) } noexcept -> std::same_as<bool>;

            // assety
            { b.meshRegister(mesh, meshData) } -> std::same_as<void>;
            { b.meshUpdate(mesh, meshData) } noexcept -> std::same_as<void>;
            { b.meshReserve(mesh) } -> std::same_as<void>;
            { b.meshEvict(mesh) } noexcept -> std::same_as<void>;
            { b.vertexShaderRegister(shader) } -> std::same_as<void>;
            { b.textureRegister(texture, textureData) } -> std::same_as<void>;
            { b.textureReserve(texture) } -> std::same_as<void>;
            { b.uploadFinish() } -> std::same_as<void>;
            { b.textureStream(texture, static_cast<PreparedTexture&&>(prepared), retired) } -> std::same_as<bool>;
            { b.textureEvict(texture, retired) } noexcept -> std::same_as<void>;
            { constB.textureResident(texture) } noexcept -> std::same_as<bool>;

            // snimek
            { b.createDrawingState() } noexcept -> std::same_as<DrawingState>;
            { b.clear(drawingState) } noexcept -> std::same_as<void>;
            { b.drawMesh(drawingState, mesh, transform, color, flag) } -> std::same_as<void>;
            { b.drawMeshBatch(drawingState, mesh, items, number, flag) } -> std::same_as<void>;
            { b.drawAxis(drawingState, transform) } -> std::same_as<void>;
            { b.drawQuads(drawingState, quads, number) } noexcept -> std::same_as<void>;
            { b.finishFrame(target) } noexcept -> std::same_as<PresentImage>;
            { b.pendingFrame() } noexcept -> std::same_as<PresentImage>;
            { b.deviceLost() } noexcept -> std::same_as<bool>;

            // zachyceni a kresleni do textury
            { b.textureTargetGet(texture) } noexcept -> std::same_as<TargetHandle>;
            { b.targetCopyColor(target, target) } noexcept -> std::same_as<void>;
            { b.targetCopyDepthGray(target, target) } noexcept -> std::same_as<void>;
            { b.targetRead(target, copy) } -> std::same_as<bool>;
            { b.depthPanels() } noexcept -> std::same_as<bool>;
            { b.drawDepthPanel(target, target, panel) } noexcept -> std::same_as<void>;

            // bodova svetla
            { b.pointLightsReserve(number) } -> std::same_as<void>;
            { b.pointLightSet(number, light) } noexcept -> std::same_as<void>;

            // stiny
            { b.shadowMapCreate(number, number) } -> std::same_as<TargetHandle>;
            { b.shadowMapBegin(target, flag) } noexcept -> std::same_as<void>;
            { b.shadowMapClear(target, area) } noexcept -> std::same_as<void>;
            { b.shadowMapEnd(target) } noexcept -> std::same_as<void>;

            // statistika
            { b.frameStatsEnable(flag) } noexcept -> std::same_as<void>;
            { b.frameStatsTake() } noexcept -> std::same_as<FrameStats>;
        };

}
