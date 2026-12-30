#pragma once

#include "CommandQueueD3D12.h"
#include "D3D12Api.h"
#include "FrameStats.h"
#include "MeshD3D12.h"
#include "VertexProgram.h"
#include "VertexTransform.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace GLibpp::Render
{

    // Statistika trojuhelniku (FrameStats.h). Odeslane scita procesor, nakreslene
    // compute shader (Shaders/TriangleCount.hlsli) z tychz bufferu a stejnym
    // testem jako DIB; karta sama takove cislo nema (jeji pocitadla scitaji i
    // kousky po orezu). Bezi, jen kdyz je statistika zapnuta.
    //
    // Pocitadlo na karte se nenuluje, vydava se rozdil od minula. Konstruktor
    // a prepare hazi, zbytek ne.
    class TriangleCounterD3D12
    {
        ID3D12Device& device;

        struct Program
        {
            const Assets::VertexProgram* shader;
            ComPtr<ID3D12PipelineState> pipeline;
        };

        ComPtr<ID3D12RootSignature> root;
        std::vector<Program> programs;         // jeden na vertex shader
        ComPtr<ID3D12Resource> total;          // jedno cislo uint; vznikne vynulovane
        ComPtr<ID3D12Resource> download;       // jeho kopie pro procesor
        uint32_t lastTotal = 0;
        uint64_t submitted = 0;                // od posledniho take
        bool pending = false;                  // pocitani je zapsane, ale karta ho jeste nema

        // TriangleCount.hlsli
        static constexpr uint32_t kTrianglesPerGroup = 64;
        static constexpr uint32_t kMaxGroups = D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION;
        static_assert(kMaxGroups == 65535);

    public:

        explicit TriangleCounterD3D12(ID3D12Device& device) : device(device)
        {
            const Assets::DxilShader& shader = Assets::Hlsl::VertexProgram_hlsl.count;
            verifyD3D12(device.CreateRootSignature(0, shader.bytes, shader.size, IID_PPV_ARGS(&root)), "statistika: signatura shaderu nejde vytvorit");
            verifyD3D12(createBufferD3D12(device, D3D12_HEAP_TYPE_DEFAULT, sizeof(uint32_t), total, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS), "statistika: pocitadlo nejde vytvorit");
            verifyD3D12(createBufferD3D12(device, D3D12_HEAP_TYPE_READBACK, sizeof(uint32_t), download), "statistika: pocitadlo nejde vytvorit");
            prepare(Assets::kVertexProgram<Assets::VertexTransform>);
        }

        TriangleCounterD3D12(const TriangleCounterD3D12&) = delete;
        TriangleCounterD3D12& operator=(const TriangleCounterD3D12&) = delete;

        // Pripravi pocitani pro vertex shader s hlsl; znovu pro tentyz nic nedela.
        void prepare(const Assets::VertexProgram& shader)
        {
            if (find(shader))
            {
                return;
            }
            D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
            desc.pRootSignature = root.Get();
            desc.CS = { shader.hlsl->count.bytes, shader.hlsl->count.size };
            Program fresh{ &shader, nullptr };
            verifyD3D12(device.CreateComputePipelineState(&desc, IID_PPV_ARGS(&fresh.pipeline)), std::string("statistika: shader '") + shader.name + "' ovladac neprijal");
            programs.push_back(std::move(fresh));
        }

        // Pricte count instanci meshe; adresy jsou tytez, ktere dostane kresleni.
        // Zmeni nastavenou pipeline. shader musi byt pripraveny.
        void count(ID3D12GraphicsCommandList& list, const Assets::VertexProgram& shader, const MeshD3D12& mesh,
                   D3D12_GPU_VIRTUAL_ADDRESS constants, D3D12_GPU_VIRTUAL_ADDRESS instances, uint32_t count) noexcept
        {
            const Program* const program = find(shader);
            if (!program)
            {
                return;
            }
            const uint32_t triangles = mesh.indexCount / 3u;
            submitted += uint64_t(triangles) * count;
            pending = true;
            list.SetComputeRootSignature(root.Get());
            list.SetPipelineState(program->pipeline.Get());
            // poradi podle ROOT v TriangleCount.hlsli
            list.SetComputeRootConstantBufferView(0, constants);
            list.SetComputeRootShaderResourceView(1, mesh.positions);
            list.SetComputeRootShaderResourceView(2, mesh.indices);
            list.SetComputeRootShaderResourceView(3, instances);
            list.SetComputeRootUnorderedAccessView(4, total->GetGPUVirtualAddress());
            list.SetComputeRoot32BitConstant(5, mesh.indexCount, 0);
            list.SetComputeRootShaderResourceView(6, mesh.custom ? mesh.custom : mesh.positions);
            const uint32_t groups = (triangles + kTrianglesPerGroup - 1u) / kTrianglesPerGroup;
            list.Dispatch(std::min(groups, kMaxGroups), count, (groups + kMaxGroups - 1u) / kMaxGroups);
        }

        // Ceka zapsane pocitani na predani karte? finished() = prave se predalo.
        bool recorded() const noexcept
        {
            return pending;
        }

        void finished() noexcept
        {
            pending = false;
        }

        // Co se napocitalo od minula. Zapsane pocitani musi byt dokoncene
        // (pocitadlo si stav meni samo a mezi seznamy prikazu se vraci); na
        // precteni ceka. Kdyz to nejde, vrati nuly.
        FrameStats take(CommandQueueD3D12& commands) noexcept
        {
            FrameStats out;
            const uint64_t sent = std::exchange(submitted, 0);
            if (sent == 0)
            {
                return out;
            }
            ID3D12GraphicsCommandList* const list = commands.list();
            if (list)
            {
                list->CopyBufferRegion(download.Get(), 0, total.Get(), 0, sizeof(uint32_t));
            }
            void* mapped = nullptr;
            const D3D12_RANGE all{ 0, sizeof(uint32_t) }, nothing{ 0, 0 };
            if (FAILED(commands.submitAndWait()) || FAILED(download->Map(0, &all, &mapped)))
            {
                return out;
            }
            const uint32_t now = *static_cast<const uint32_t*>(mapped);
            download->Unmap(0, &nothing);
            out.trianglesSubmitted = sent;
            out.trianglesDrawn = now - std::exchange(lastTotal, now);   // preteceni nevadi, rozdil vyjde
            return out;
        }

    private:

        const Program* find(const Assets::VertexProgram& shader) const noexcept
        {
            for (const Program& p : programs)
            {
                if (p.shader == &shader)
                {
                    return &p;
                }
            }
            return nullptr;
        }
    };

}
