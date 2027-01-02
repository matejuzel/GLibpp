#pragma once

#include "BackendFeatures.h"
#include "DrawingState.h"
#include "FrameStats.h"
#include "MeshData.h"
#include "MeshDrawItem.h"
#include "Overlay.h"
#include "PreparedTexture.h"
#include "Presenter.h"
#include "ResourceHandles.h"
#include "StableRegistry.h"
#include "SplitView.h"
#include "TargetCopy.h"
#include "TargetHandle.h"
#include "TextureData.h"
#include "VertexProgram.h"

#include <cstdint>

namespace GLibpp::Render
{

    // Z ceho se backend sklada (backlog Engine-11); co musi umet, rika koncept
    // v RenderBackend.h.

    // Vychozi chovani toho, co backend umet nemusi: nic nedela, nebo rekne
    // "neumim". Backend z ni dedi a prekryje, co umi. Metoda se spatnymi
    // parametry vychozi zakryje, takze ji nahlasi koncept, misto aby se tise
    // pouzila vychozi.
    struct BackendDefaults
    {
        using TargetHandle = Render::TargetHandle;
        static constexpr TargetHandle TARGET_INVALID = Render::TARGET_INVALID;

        // Co backend umi. Bez distortion a overlay takove kresleni vynecha uz
        // GuardedBackend a backend o nem nevi (2D navic jednou ohlasi).
        static constexpr BackendFeatures kFeatures{};

        // snimek se vydava hned, zadny nezbyva
        PresentImage pendingFrame() noexcept
        {
            return {};
        }

        // karta se za behu ztratit nemuze, nebo se to nepozna
        bool deviceLost() const noexcept
        {
            return false;
        }

        // on = nove zapnuti; co se napocitalo a nevyzvedlo, se zahodi
        void frameStatsEnable(bool /*on*/) noexcept {}

        FrameStats frameStatsTake() noexcept
        {
            return {};
        }

        void meshRegister(Assets::MeshHandle, const Geometry::MeshData&) {}
        void meshUpdate(Assets::MeshHandle, const Geometry::MeshData&) noexcept {}
        void vertexShaderRegister(const Assets::VertexProgram&) {}

        // site za behu nahravat neumi (MeshStreaming.h), mista zustanou prazdna
        void meshReserve(Assets::MeshHandle) {}
        void meshEvict(Assets::MeshHandle) noexcept {}

        void textureRegister(Assets::TextureHandle, const Assets::TextureData&) {}

        // registrace nahrava hned, nic nezbyva
        void uploadFinish() {}

        TargetHandle textureTargetGet(Assets::TextureHandle) noexcept
        {
            return TARGET_INVALID;
        }

        void targetCopyColor(TargetHandle, TargetHandle) noexcept {}
        void targetCopyDepthGray(TargetHandle, TargetHandle) noexcept {}

        bool targetRead(TargetHandle, TargetCopy&)
        {
            return false;
        }

        bool depthPanels() const noexcept
        {
            return false;
        }

        void drawDepthPanel(TargetHandle, TargetHandle, const DepthPanel&) noexcept {}

        void drawQuads(const DrawingState&, const OverlayQuad*, uint32_t) noexcept {}

        // bodova svetla neumi
        void pointLightsReserve(uint32_t) {}
        void pointLightSet(uint32_t, const PointLightData&) noexcept {}

        // stiny neumi
        TargetHandle shadowMapCreate(uint32_t, uint32_t)
        {
            return TARGET_INVALID;
        }

        void shadowMapBegin(TargetHandle, bool) noexcept {}
        void shadowMapClear(TargetHandle, const Viewport&) noexcept {}
        void shadowMapEnd(TargetHandle) noexcept {}

        // streamovane misto zustane prazdne, kresli se nahradni textura
        void textureReserve(Assets::TextureHandle) {}

        bool textureStream(Assets::TextureHandle, PreparedTexture&&, PreparedTexture*)
        {
            return false;
        }

        void textureEvict(Assets::TextureHandle, PreparedTexture*) noexcept {}

        bool textureResident(Assets::TextureHandle) const noexcept
        {
            return false;
        }
    };

    // Davka pro backend, ktery instance kreslit najednou neumi: po jedne.
    // Vyjimku z drawMesh pusti ven, zbytek davky se nenakresli.
    template <typename Backend>
    void drawMeshesOneByOne(Backend& backend, const DrawingState& drawingState, Assets::MeshHandle h,
                            const MeshDrawItem* items, uint32_t count, bool wired)
    {
        for (uint32_t i = 0; i < count; ++i)
        {
            backend.drawMesh(drawingState, h, items[i].transform, items[i].color, wired);
        }
    }

    // Registr targetu, ktery backend drzi: handly ma stejne jako zbytek enginu.
    template <typename Target>
    using TargetRegistry = Core::StableRegistry<Target, RenderTargetTag>;

}
