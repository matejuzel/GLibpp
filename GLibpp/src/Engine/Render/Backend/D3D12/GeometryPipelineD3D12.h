#pragma once

#include "Axis.ps.hlsl.h"
#include "Axis.vs.hlsl.h"
#include "Contract.h"
#include "D3D12Api.h"
#include "DepthBits.ps.hlsl.h"
#include "DepthBitsSamples.ps.hlsl.h"
#include "DepthGray.ps.hlsl.h"
#include "DepthGraySamples.ps.hlsl.h"
#include "DepthPanel.ps.hlsl.h"
#include "DepthPanelSamples.ps.hlsl.h"
#include "Overlay.h"
#include "Overlay.ps.hlsl.h"
#include "Overlay.vs.hlsl.h"
#include "ShadowPanel.ps.hlsl.h"
#include "ShadowPanel.vs.hlsl.h"
#include "DrawConstants.h"
#include "DrawingState.h"
#include "SplitView.h"
#include "Fullscreen.vs.hlsl.h"
#include "Log.h"
#include "Mesh.ps.hlsl.h"
#include "MeshSamples.ps.hlsl.h"
#include "MeshD3D12.h"
#include "MeshDrawItem.h"
#include "Mtx4.h"
#include "RenderTargetD3D12.h"
#include "ResourceViewsD3D12.h"
#include "TriangleCounterD3D12.h"
#include "UploadMemoryD3D12.h"
#include "VertexProgram.h"
#include "VertexTransform.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace GLibpp::Render
{

    // Mapy posunuteho povrchu v tabulce textur, kNone = ta cast posunu neni.
    struct SurfaceMapsD3D12
    {
        uint32_t relief = ResourceViewsD3D12::kNone;     // DrawingState::displacementMap
        uint32_t measured = ResourceViewsD3D12::kNone;   // DrawingState::measured

        bool any() const noexcept
        {
            return relief != ResourceViewsD3D12::kNone || measured != ResourceViewsD3D12::kNone;
        }
    };

    // Kresleni backendu Direct3D 12: prelozene shadery se stavem karty (pipeline
    // state) a zapis kresleni do seznamu prikazu. Handly nezna - dostane hotove
    // targety a mesh (jako GeometryPipelineDIB).
    //
    // Shadery jsou ve Shaders/. Prepis spolecnych shaderu z Backend/Common/Shaders
    // a mlhy z Fog.h - pri zmene tam se musi zmenit i ony; shodu s DIB hlida
    // test_d3d12.cpp. Jedna pipeline umi vsechny shadery materialu a mlhu,
    // vybira konstanta spolecna celemu kresleni.
    //
    // Viewport hry neorezava (kontrakt Viewport): karta kresli vzdy do celeho
    // targetu a posun do obdelniku dela shader. Bez hloubky se geometrie za far
    // rovinou orizne (DIB ji nakresli); drat smi lezet o pixel jinde nez na DIB.
    //
    // Konstruktor hazi, kdyz ovladac pipeline neprijme. Kresleni nehazi.
    class GeometryPipelineD3D12
    {
        ID3D12Device& device;
        UploadMemoryD3D12& memory;
        const ResourceViewsD3D12& views;

        // Stav karty je soucasti pipeline, takze ma kazdy zpusob kresleni svou,
        // zvlast pro kazdy pocet vzorku na pixel.
        struct MeshPipelines
        {
            const Assets::VertexProgram* shader = nullptr;
            uint32_t samples = 1;
            bool displaced = false;   // s delenim trojuhelniku a posunem (Material::displacement)
            ComPtr<ID3D12PipelineState> filled[2], filledNoDepth[2], blended[2], blendedNoDepth[2];   // [1] bez rubu (DrawingState::cullBack)
            ComPtr<ID3D12PipelineState> wired;
            ComPtr<ID3D12PipelineState> shadow, shadowTested;   // jen hloubka do mapy stinu, i s alfa testem nebo sitem; jen pro 1 vzorek
        };

        bool displacing = false;   // je mesh s posunem, shadery se pripravuji i s delenim
        ComPtr<ID3D12RootSignature> meshRoot, axisRoot, fullscreenRoot, panelRoot, overlayRoot;   // co shadery ctou a odkud
        std::vector<MeshPipelines> meshPipelines;         // jedna na vertex shader a pocet vzorku; je jich par, hleda se prochazenim

        struct AxisPipeline
        {
            uint32_t samples;
            ComPtr<ID3D12PipelineState> state;
        };

        std::vector<AxisPipeline> axisPipelines;          // jedna na pripraveny pocet vzorku
        ComPtr<ID3D12PipelineState> depthGrayPipeline, depthGraySamplesPipeline;   // zdroj s jednim a s vic vzorky
        ComPtr<ID3D12PipelineState> depthBitsPipeline, depthBitsSamplesPipeline;

        struct PanelPipelines
        {
            uint32_t samples;
            ComPtr<ID3D12PipelineState> depth, shadowMap, overlay;
        };

        std::vector<PanelPipelines> panelPipelines;       // jako axisPipelines
        bool missingShaderReported = false;   // hlasi se jednou
        bool noMemoryReported = false;
        std::vector<PointLightData> lightList;            // bodova svetla dalsiho kresleni
        UploadMemoryD3D12::Piece lights;                  // lightList pro kartu; prazdne = jeste (nebo uz) neni nahrany
        static_assert(PointLights::kMax * sizeof(PointLightData) <= UploadMemoryD3D12::kBlockBytes);

        static constexpr uint32_t kInstancesPerDraw = 256;   // delsi davka se rozdeli
        static_assert(kInstancesPerDraw * sizeof(InstanceData) <= UploadMemoryD3D12::kBlockBytes);

    public:

        GeometryPipelineD3D12(ID3D12Device& device, UploadMemoryD3D12& memory, const ResourceViewsD3D12& views)
            : device(device), memory(memory), views(views)
        {
            meshRoot = rootSignature(Assets::Hlsl::VertexProgram_hlsl.draw);
            axisRoot = rootSignature(Assets::Hlsl::Axis_vs_hlsl);
            panelRoot = rootSignature(Assets::Hlsl::ShadowPanel_vs_hlsl);
            overlayRoot = rootSignature(Assets::Hlsl::Overlay_vs_hlsl);
            prepareSamples(1);
            prepare(Assets::kVertexProgram<Assets::VertexTransform>);
            fullscreenRoot = rootSignature(Assets::Hlsl::Fullscreen_vs_hlsl);
            depthGrayPipeline = pipeline("hloubka jako seda", *fullscreenRoot.Get(), Assets::Hlsl::Fullscreen_vs_hlsl, Assets::Hlsl::DepthGray_ps_hlsl, {});
            depthGraySamplesPipeline = pipeline("hloubka s vic vzorky jako seda", *fullscreenRoot.Get(), Assets::Hlsl::Fullscreen_vs_hlsl, Assets::Hlsl::DepthGraySamples_ps_hlsl, {});
            depthBitsPipeline = pipeline("hloubka po bitech", *fullscreenRoot.Get(), Assets::Hlsl::Fullscreen_vs_hlsl, Assets::Hlsl::DepthBits_ps_hlsl, {});
            depthBitsSamplesPipeline = pipeline("hloubka s vic vzorky po bitech", *fullscreenRoot.Get(), Assets::Hlsl::Fullscreen_vs_hlsl, Assets::Hlsl::DepthBitsSamples_ps_hlsl, {});
        }

        GeometryPipelineD3D12(const GeometryPipelineD3D12&) = delete;
        GeometryPipelineD3D12& operator=(const GeometryPipelineD3D12&) = delete;

        // Pripravi kresleni s vertex shaderem; kdyz verzi v HLSL nema nebo ji
        // ovladac neprijme, vyhodi vyjimku. Znovu pro tentyz nic nedela.
        void prepare(const Assets::VertexProgram& shader)
        {
            if (!shader.hlsl)
            {
                throw std::runtime_error(std::string("Direct3D 12: vertex shader '") + shader.name + "' nema verzi v HLSL");
            }
            prepareFor(shader, false);
            if (displacing && shader.displaceable)
            {
                prepareFor(shader, true);
            }
        }

        // Pripravi kresleni s posunutim povrchu pro vsechny shadery, ktere ho dovoli,
        // ohlasene uz i teprve potom; selhani a opakovani jako prepare.
        void prepareDisplaced()
        {
            std::vector<const Assets::VertexProgram*> shaders;
            for (const MeshPipelines& prepared : meshPipelines)
            {
                if (prepared.shader->displaceable && !prepared.displaced)
                {
                    shaders.push_back(prepared.shader);
                }
            }
            for (const Assets::VertexProgram* const shader : shaders)
            {
                prepareFor(*shader, true);
            }
            displacing = true;
        }

        // Pripravi kresleni do targetu s timto poctem vzorku na pixel, i pro
        // vsechny dosud ohlasene shadery; selhani a opakovani jako prepare.
        void prepareSamples(uint32_t samples)
        {
            for (const AxisPipeline& prepared : axisPipelines)
            {
                if (prepared.samples == samples)
                {
                    return;
                }
            }
            std::vector<MeshPipelines> fresh;
            for (const MeshPipelines& p : meshPipelines)
            {
                if (p.samples == 1)
                {
                    fresh.push_back(meshPipelinesFor(*p.shader, samples, p.displaced));
                }
            }
            // hloubka okna ma vzdy tolik vzorku co barva, mapa stinu jeden
            PanelPipelines panels{ samples,
                pipeline("panel hloubky", *panelRoot.Get(), Assets::Hlsl::Fullscreen_vs_hlsl,
                         samples > 1 ? Assets::Hlsl::DepthPanelSamples_ps_hlsl : Assets::Hlsl::DepthPanel_ps_hlsl, { .samples = samples }),
                pipeline("panel mapy stinu", *panelRoot.Get(), Assets::Hlsl::ShadowPanel_vs_hlsl, Assets::Hlsl::ShadowPanel_ps_hlsl, { .samples = samples }),
                pipeline("2D pres obraz", *overlayRoot.Get(), Assets::Hlsl::Overlay_vs_hlsl, Assets::Hlsl::Overlay_ps_hlsl, { .blend = true, .samples = samples }) };
            panelPipelines.reserve(panelPipelines.size() + 1);
            meshPipelines.reserve(meshPipelines.size() + fresh.size());   // dal uz se povede vsechno, nebo nic
            axisPipelines.push_back({ samples, pipeline("osy", *axisRoot.Get(), Assets::Hlsl::Axis_vs_hlsl, Assets::Hlsl::Axis_ps_hlsl,
                                                        { .lines = true, .samples = samples }) });
            meshPipelines.insert(meshPipelines.end(), fresh.begin(), fresh.end());
            panelPipelines.push_back(std::move(panels));
        }

    private:

        // pro vsechny pocty vzorku, ktere uz se kresli; co je hotove, zustane
        void prepareFor(const Assets::VertexProgram& shader, bool displaced)
        {
            for (const AxisPipeline& prepared : axisPipelines)
            {
                if (!find(shader, prepared.samples, displaced))
                {
                    meshPipelines.push_back(meshPipelinesFor(shader, prepared.samples, displaced));
                }
            }
        }

        MeshPipelines meshPipelinesFor(const Assets::VertexProgram& shader, uint32_t samples, bool displaced) const
        {
            MeshPipelines fresh;
            fresh.shader = &shader;
            fresh.samples = samples;
            fresh.displaced = displaced;
            const Assets::DxilShader& vertex = displaced ? shader.hlsl->displacedVertex : shader.hlsl->draw;
            const auto make = [&](Mode mode)
            {
                mode.samples = samples;
                mode.displaced = displaced ? shader.hlsl : nullptr;
                return pipeline(shader.name, *meshRoot.Get(), vertex, samples > 1 ? Assets::Hlsl::MeshSamples_ps_hlsl : Assets::Hlsl::Mesh_ps_hlsl, mode);
            };
            for (const bool cull : { false, true })
            {
                fresh.filled[cull] = make({ .depth = true, .cull = cull });
                fresh.filledNoDepth[cull] = make({ .cull = cull });
                fresh.blended[cull] = make({ .depth = true, .blend = true, .cull = cull });
                fresh.blendedNoDepth[cull] = make({ .blend = true, .cull = cull });
            }
            fresh.wired = make({ .wired = true });
            if (samples == 1)
            {
                fresh.shadow = make({ .depth = true, .color = false });
                fresh.shadowTested = make({ .depth = true, .color = false, .alphaTest = true });
            }
            return fresh;
        }

    public:

        // GuardedBackend::pointLightsReserve a pointLightSet
        void reserveLights(uint32_t capacity)
        {
            lightList.resize(capacity);
        }

        // Kousky nahravaci pameti prestaly platit (UploadMemoryD3D12::reset);
        // svetla se pred dalsim kreslenim nahraji znovu.
        void memoryReset() noexcept
        {
            lights = {};
        }

        void setLight(uint32_t index, const PointLightData& light) noexcept
        {
            if (index < lightList.size())
            {
                lightList[index] = light;
                lights = {};   // zapsana kresleni si nechaji svuj kousek
            }
        }

        // Nakresli mesh jednou pro kazdou polozku. color nullptr = jen hloubka do
        // mapy stinu, orezana viewportem (DrawingState::shadowPass). depth nullptr = bez testu
        // hloubky, v poradi prikazu; jinak musi mit rozmer color. shadows a
        // pointShadows = misto map stinu v tabulce textur. Drateny model
        // hloubku ignoruje. Mekky okraj (DrawingState::softDistance) ji cte: po dobu kresleni je
        // jen ke cteni, pak se vrati do sveho stavu. Vertex shader materialu musi byt pripraveny
        // (prepare), jinak se nekresli nic. texture a normalMap = misto v tabulce textur,
        // kNone = material ji nema; surface = mapy posunuteho povrchu; behind = kopie obrazu pro zkresleni (DrawingState::distorts), jinak kNone. counter nullptr = trojuhelniky se nepocitaji.
        void drawMesh(ID3D12GraphicsCommandList& list, const DrawingState& drawingState, const RenderTargetD3D12* color,
                      const RenderTargetD3D12* depth, const MeshD3D12& mesh, uint32_t texture, uint32_t normalMap, const SurfaceMapsD3D12& surface, uint32_t shadows, uint32_t pointShadows, uint32_t behind, const MeshDrawItem* items, uint32_t count, bool wired,
                      TriangleCounterD3D12* counter) noexcept
        {
            assert(color || depth);
            assert(!depth || !color || (depth->descriptor.width == color->descriptor.width && depth->descriptor.height == color->descriptor.height));
            const RenderTargetDescriptor& area = (color ? color : depth)->descriptor;
            const bool displaced = surface.any();
            const MeshPipelines* const pipelines = find(*drawingState.vertexShader, area.samples, displaced);
            if (mesh.indexCount == 0)
            {
                return;
            }
            if (!pipelines) [[unlikely]]
            {
                if (!missingShaderReported)
                {
                    Core::Log::error("Direct3D 12: vertex shader '%s' nebyl ohlasen pri startu - nekresli se", drawingState.vertexShader->name);
                }
                missingShaderReported = true;
                GLIBPP_CONTRACT_ASSERT(false, "kresleni s neohlasenym vertex shaderem");
                return;
            }
            if (wired && color)
            {
                depth = nullptr;
            }

            MeshConstants constants = meshConstants(drawingState, area.width, area.height,
                                                          mesh.normals != 0, mesh.colors != 0, mesh.customCount, texture != ResourceViewsD3D12::kNone,
                                                          normalMap != ResourceViewsD3D12::kNone, wired, area.samples);
            if (const size_t bytes = std::min<size_t>(drawingState.pointLights.count, lightList.size()) * sizeof(PointLightData); color && bytes > 0 && !lights.data)
            {
                lights = allocate(bytes);
                if (lights.data)
                {
                    std::memcpy(lights.data, lightList.data(), bytes);
                }
            }
            if (!lights.data)
            {
                constants.u[kPointLightRow][0] = 0.0f;
            }
            if (surface.relief == ResourceViewsD3D12::kNone)
            {
                constants.u[kDisplacementRow][0] = 0.0f;
            }
            if (surface.measured == ResourceViewsD3D12::kNone)
            {
                constants.u[kMeasuredRow + 1][0] = 0.0f;
            }
            // mekky okraj a zkresleni: shader cte hloubku, ktera se pri michani jen testuje
            const bool wantsDepth = constants.u[kSoftRow][0] > 0.0f || behind != ResourceViewsD3D12::kNone;
            const bool readsDepth = wantsDepth && color && depth && depth->sampled;
            if (!readsDepth)
            {
                constants.u[kSoftRow][0] = 0.0f;
                constants.u[kDistortionRow][2] = 0.0f;
            }
            const D3D12_GPU_VIRTUAL_ADDRESS constantsAt = upload(&constants, sizeof(constants));
            if (!constantsAt)
            {
                return;
            }

            ID3D12PipelineState& state = *(!color ? (drawingState.shadowOpacity < 1.0f || (drawingState.alphaTest && texture != ResourceViewsD3D12::kNone) ? pipelines->shadowTested : pipelines->shadow)
                : wired ? pipelines->wired
                : drawingState.blend ? (depth ? pipelines->blended : pipelines->blendedNoDepth)[drawingState.cullBack]
                : (depth ? pipelines->filled : pipelines->filledNoDepth)[drawingState.cullBack]).Get();
            begin(list, *meshRoot.Get(), state, color, depth);
            constexpr D3D12_RESOURCE_STATES kReadDepth = D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            if (readsDepth)
            {
                transitionD3D12(list, *depth->texture.Get(), depth->drawState(), kReadDepth);
                list.OMSetRenderTargets(1, &color->view, FALSE, &depth->readOnlyView);
            }
            const Viewport tile = drawingState.getViewport();
            const D3D12_RECT all = color ? D3D12_RECT{ 0, 0, LONG(area.width), LONG(area.height) }
                : D3D12_RECT{ LONG(tile.x), LONG(tile.y), LONG(tile.x + tile.width), LONG(tile.y + tile.height) };
            list.RSSetScissorRects(1, &all);
            list.IASetPrimitiveTopology(displaced ? D3D_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST : D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            // poradi podle MESH_ROOT (MeshCommon.hlsli)
            list.SetGraphicsRootConstantBufferView(0, constantsAt);
            list.SetGraphicsRootShaderResourceView(1, mesh.positions);
            list.SetGraphicsRootShaderResourceView(2, mesh.indices);
            list.SetGraphicsRootShaderResourceView(3, mesh.uvs);
            // kdyz chybi, shader je nepouzije; precist je ale smi (podminku muze prekladac obejit), proto platna adresa
            list.SetGraphicsRootShaderResourceView(4, mesh.normals ? mesh.normals : mesh.positions);
            list.SetGraphicsRootShaderResourceView(7, mesh.colors ? mesh.colors : mesh.positions);
            list.SetGraphicsRootShaderResourceView(12, mesh.custom ? mesh.custom : mesh.positions);

            ID3D12DescriptorHeap* const heaps[] = { views.heap() };
            list.SetDescriptorHeaps(1, heaps);
            list.SetGraphicsRootDescriptorTable(6, views.gpu(texture));
            list.SetGraphicsRootDescriptorTable(8, views.gpu(shadows));
            list.SetGraphicsRootDescriptorTable(9, views.gpu(pointShadows));
            list.SetGraphicsRootDescriptorTable(11, views.gpu(normalMap));
            // MeshSamples.ps.hlsl ma v tabulce hloubku s vic vzorky, i kdyz ji nakonec necte
            const uint32_t noDepth = area.samples > 1 ? ResourceViewsD3D12::kNoneSamples : ResourceViewsD3D12::kNone;
            list.SetGraphicsRootDescriptorTable(13, views.gpu(readsDepth ? depth->sampled->index : noDepth));
            list.SetGraphicsRootDescriptorTable(14, views.gpu(behind));
            list.SetGraphicsRootDescriptorTable(15, views.gpu(surface.relief));
            list.SetGraphicsRootDescriptorTable(16, views.gpu(surface.measured));
            list.SetGraphicsRootShaderResourceView(10, lights.data ? lights.address : mesh.positions);

            for (uint32_t first = 0; first < count; first += kInstancesPerDraw)
            {
                const uint32_t part = std::min(count - first, kInstancesPerDraw);
                const UploadMemoryD3D12::Piece piece = allocate(part * sizeof(InstanceData));
                if (!piece.data)
                {
                    break;
                }
                InstanceData* const instances = static_cast<InstanceData*>(piece.data);
                for (uint32_t i = 0; i < part; ++i)
                {
                    // pres hotovou hodnotu: pamet pro kartu je pomala na cteni a pise se do ni v kuse
                    InstanceData instance;
                    writeInstance(instance, drawingState, items[first + i]);
                    std::memcpy(instances + i, &instance, sizeof(instance));
                }
                if (counter) [[unlikely]]
                {
                    counter->count(list, *drawingState.vertexShader, mesh, constantsAt, piece.address, part);
                    list.SetPipelineState(&state);
                }
                list.SetGraphicsRootShaderResourceView(5, piece.address);
                list.DrawInstanced(mesh.indexCount, part, 0, 0);
            }
            if (readsDepth)
            {
                transitionD3D12(list, *depth->texture.Get(), kReadDepth, depth->drawState());
            }
        }

        // Osy X, Y, Z (cervena, zelena, modra) delky 1; bez hloubky, orezane viewportem.
        void drawAxis(ID3D12GraphicsCommandList& list, const DrawingState& drawingState, const RenderTargetD3D12& color, const Mtx4& transform) noexcept
        {
            const AxisConstants axis = axisConstants(drawingState, color.descriptor.width, color.descriptor.height, transform);
            const D3D12_GPU_VIRTUAL_ADDRESS constantsAt = upload(axis.u, sizeof(axis.u));
            if (!constantsAt)
            {
                return;
            }
            const auto prepared = std::find_if(axisPipelines.begin(), axisPipelines.end(),
                [&](const AxisPipeline& p) { return p.samples == color.descriptor.samples; });
            if (prepared == axisPipelines.end())
            {
                return;   // kazdy target prosel prepareSamples
            }
            begin(list, *axisRoot.Get(), *prepared->state.Get(), &color, nullptr);
            const D3D12_RECT area{ axis.left, axis.top, axis.right, axis.bottom };
            list.RSSetScissorRects(1, &area);
            list.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_LINELIST);
            list.SetGraphicsRootConstantBufferView(0, constantsAt);
            list.DrawInstanced(6, 1, 0, 0);
        }

        // Vykresli hloubku do barevneho targetu tehoz rozmeru jako stupne sede
        // (z vic vzorku prvni). color smi mit jen jeden vzorek na pixel;
        // depth musi byt ve stavu PIXEL_SHADER_RESOURCE.
        void drawDepthGray(ID3D12GraphicsCommandList& list, const RenderTargetD3D12& depth, const RenderTargetD3D12& color) noexcept
        {
            if (color.isMultisampled())
            {
                return;
            }
            drawDepth(list, depth, color, *(depth.isMultisampled() ? depthGraySamplesPipeline : depthGrayPipeline).Get());
        }

        // Hloubka beze ztraty jako bity barvy (DepthBits.ps.hlsl); color ma
        // jeden vzorek a rozmer hloubky, stav hloubky jako u drawDepthGray.
        void drawDepthBits(ID3D12GraphicsCommandList& list, const RenderTargetD3D12& depth, const RenderTargetD3D12& color) noexcept
        {
            drawDepth(list, depth, color, *(depth.isMultisampled() ? depthBitsSamplesPipeline : depthBitsPipeline).Get());
        }

        // GuardedBackend::drawDepthPanel; barva smi mit i vic vzorku, depth musi
        // byt ve stavu pro cteni vsemi shadery.
        void drawDepthPanel(ID3D12GraphicsCommandList& list, const RenderTargetD3D12& color, const RenderTargetD3D12& depth, const DepthPanel& panel) noexcept
        {
            const auto prepared = std::find_if(panelPipelines.begin(), panelPipelines.end(),
                [&](const PanelPipelines& p) { return p.samples == color.descriptor.samples; });
            const DepthPanel::Constants constants = panel.constants();
            const D3D12_GPU_VIRTUAL_ADDRESS constantsAt = upload(&constants, sizeof(constants));
            if (prepared == panelPipelines.end() || !constantsAt)
            {
                return;
            }
            begin(list, *panelRoot.Get(), *(panel.shadowMap ? prepared->shadowMap : prepared->depth).Get(), &color, nullptr);
            const D3D12_RECT area{ LONG(panel.area.x), LONG(panel.area.y), LONG(panel.area.x + panel.area.width), LONG(panel.area.y + panel.area.height) };
            list.RSSetScissorRects(1, &area);
            list.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            ID3D12DescriptorHeap* const heaps[] = { views.heap() };
            list.SetDescriptorHeaps(1, heaps);
            list.SetGraphicsRootConstantBufferView(0, constantsAt);
            list.SetGraphicsRootDescriptorTable(1, views.gpu(depth.sampled->index));
            list.DrawInstanced(3, 1, 0, 0);
        }

        // 2D pres obraz (GuardedBackend::drawQuads); texture = misto v tabulce
        // textur, kNone = plna barva.
        void drawQuads(ID3D12GraphicsCommandList& list, const RenderTargetD3D12& color, const Viewport& viewport, uint32_t texture,
                       const OverlayQuad* quads, uint32_t count) noexcept
        {
            const auto prepared = std::find_if(panelPipelines.begin(), panelPipelines.end(),
                [&](const PanelPipelines& p) { return p.samples == color.descriptor.samples; });
            const OverlayConstants constants = overlayConstants(viewport, color.descriptor.width, color.descriptor.height,
                                                                texture != ResourceViewsD3D12::kNone);
            const D3D12_GPU_VIRTUAL_ADDRESS constantsAt = upload(&constants, sizeof(constants));
            if (prepared == panelPipelines.end() || !constantsAt)
            {
                return;
            }
            begin(list, *overlayRoot.Get(), *prepared->overlay.Get(), &color, nullptr);
            const D3D12_RECT area{ LONG(viewport.x), LONG(viewport.y), LONG(viewport.x + viewport.width), LONG(viewport.y + viewport.height) };
            list.RSSetScissorRects(1, &area);
            list.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            ID3D12DescriptorHeap* const heaps[] = { views.heap() };
            list.SetDescriptorHeaps(1, heaps);
            list.SetGraphicsRootConstantBufferView(0, constantsAt);
            list.SetGraphicsRootDescriptorTable(2, views.gpu(texture));
            for (uint32_t first = 0; first < count; first += kQuadsPerDraw)
            {
                const uint32_t part = std::min(count - first, kQuadsPerDraw);
                const D3D12_GPU_VIRTUAL_ADDRESS quadsAt = upload(quads + first, part * sizeof(OverlayQuad));
                if (!quadsAt)
                {
                    return;
                }
                list.SetGraphicsRootShaderResourceView(1, quadsAt);
                list.DrawInstanced(6, part, 0, 0);
            }
        }

    private:

        static constexpr uint32_t kQuadsPerDraw = 4096;   // vic se rozdeli
        static_assert(kQuadsPerDraw * sizeof(OverlayQuad) <= UploadMemoryD3D12::kBlockBytes);

        void drawDepth(ID3D12GraphicsCommandList& list, const RenderTargetD3D12& depth, const RenderTargetD3D12& color, ID3D12PipelineState& state) noexcept
        {
            begin(list, *fullscreenRoot.Get(), state, &color, nullptr);
            const D3D12_RECT all{ 0, 0, LONG(color.descriptor.width), LONG(color.descriptor.height) };
            list.RSSetScissorRects(1, &all);
            list.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            ID3D12DescriptorHeap* const heaps[] = { views.heap() };
            list.SetDescriptorHeaps(1, heaps);
            list.SetGraphicsRootDescriptorTable(0, views.gpu(depth.sampled->index));
            list.DrawInstanced(3, 1, 0, 0);
        }

        const MeshPipelines* find(const Assets::VertexProgram& shader, uint32_t samples, bool displaced) const noexcept
        {
            for (const MeshPipelines& p : meshPipelines)
            {
                if (p.shader == &shader && p.samples == samples && p.displaced == displaced)
                {
                    return &p;
                }
            }
            return nullptr;
        }

        // Stav karty nepretrva seznam prikazu, proto se nastavuje pri kazdem kresleni cely.
        static void begin(ID3D12GraphicsCommandList& list, ID3D12RootSignature& root, ID3D12PipelineState& state,
                          const RenderTargetD3D12* color, const RenderTargetD3D12* depth) noexcept
        {
            const RenderTargetDescriptor& area = (color ? color : depth)->descriptor;
            list.SetGraphicsRootSignature(&root);
            list.SetPipelineState(&state);
            list.OMSetRenderTargets(color ? 1 : 0, color ? &color->view : nullptr, FALSE, depth ? &depth->view : nullptr);
            const D3D12_VIEWPORT whole{ 0.0f, 0.0f, float(area.width), float(area.height), 0.0f, 1.0f };
            list.RSSetViewports(1, &whole);
        }

        UploadMemoryD3D12::Piece allocate(size_t bytes) noexcept
        {
            const UploadMemoryD3D12::Piece piece = memory.allocate(bytes);
            if (!piece.data && !std::exchange(noMemoryReported, true)) [[unlikely]]
            {
                Core::Log::error("Direct3D 12: nestaci pamet pro data kresleni - neco se nenakresli (dalsi se nehlasi)");
            }
            return piece;
        }

        // 0 = nedostatek pameti
        D3D12_GPU_VIRTUAL_ADDRESS upload(const void* data, size_t bytes) noexcept
        {
            const UploadMemoryD3D12::Piece piece = allocate(bytes);
            if (piece.data)
            {
                std::memcpy(piece.data, data, bytes);
            }
            return piece.address;
        }

        // Korenova signatura je zapsana v shaderu ([RootSignature]) a prelozena s nim.
        ComPtr<ID3D12RootSignature> rootSignature(const Assets::DxilShader& shader) const
        {
            ComPtr<ID3D12RootSignature> out;
            verifyD3D12(device.CreateRootSignature(0, shader.bytes, shader.size, IID_PPV_ARGS(&out)),
                        std::string("korenova signatura ze shaderu '") + shader.name + "' nejde vytvorit");
            return out;
        }

        struct Mode
        {
            bool depth = false, blend = false, wired = false, lines = false;
            uint32_t samples = 1;
            bool color = true, alphaTest = false;
            bool cull = false;   // bez rubu
            const Assets::DxilVertexProgram* displaced = nullptr;   // s posunutim povrchu: odkud hull a domain shader
        };

        ComPtr<ID3D12PipelineState> pipeline(const char* name, ID3D12RootSignature& root, const Assets::DxilShader& vertex,
                                             const Assets::DxilShader& pixel, const Mode& mode) const
        {
            D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
            desc.pRootSignature = &root;
            desc.VS = { vertex.bytes, vertex.size };
            if (mode.displaced)
            {
                desc.HS = { mode.displaced->displacedHull.bytes, mode.displaced->displacedHull.size };
                desc.DS = { mode.displaced->displacedDomain.bytes, mode.displaced->displacedDomain.size };
            }
            if (mode.color || mode.alphaTest)
            {
                desc.PS = { pixel.bytes, pixel.size };   // samotna hloubka pixel shader nepotrebuje
            }
            desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
            if (mode.blend)   // blendOver (Blended.h); alfa obrazu zustava
            {
                D3D12_RENDER_TARGET_BLEND_DESC& blend = desc.BlendState.RenderTarget[0];
                blend.BlendEnable = TRUE;
                blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
                blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
                blend.BlendOp = D3D12_BLEND_OP_ADD;
                blend.SrcBlendAlpha = D3D12_BLEND_ZERO;
                blend.DestBlendAlpha = D3D12_BLEND_ONE;
                blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
            }
            desc.SampleMask = UINT_MAX;
            desc.RasterizerState.FillMode = mode.wired ? D3D12_FILL_MODE_WIREFRAME : D3D12_FILL_MODE_SOLID;
            desc.RasterizerState.CullMode = mode.cull ? D3D12_CULL_MODE_BACK : D3D12_CULL_MODE_NONE;
            desc.RasterizerState.FrontCounterClockwise = TRUE;   // lic podle Geometry::MeshData
            desc.RasterizerState.DepthClipEnable = TRUE;
            if (mode.depth)
            {
                desc.DepthStencilState.DepthEnable = TRUE;
                desc.DepthStencilState.DepthWriteMask = mode.blend ? D3D12_DEPTH_WRITE_MASK_ZERO : D3D12_DEPTH_WRITE_MASK_ALL;
                desc.DepthStencilState.DepthFunc = mode.blend ? D3D12_COMPARISON_FUNC_LESS_EQUAL : D3D12_COMPARISON_FUNC_LESS;
                desc.DSVFormat = RenderTargetD3D12::kDepthFormat;
            }
            desc.PrimitiveTopologyType = mode.displaced ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH
                : mode.lines ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE : D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            desc.NumRenderTargets = mode.color ? 1 : 0;
            if (mode.color)
            {
                desc.RTVFormats[0] = RenderTargetD3D12::kColorFormat;
            }
            desc.SampleDesc.Count = mode.samples;
            desc.RasterizerState.MultisampleEnable = mode.samples > 1;

            ComPtr<ID3D12PipelineState> out;
            verifyD3D12(device.CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&out)), std::string("shader '") + name + "' ovladac neprijal");
            return out;
        }
    };

}
