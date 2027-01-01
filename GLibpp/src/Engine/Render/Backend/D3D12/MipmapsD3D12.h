#pragma once

#include "D3D12Api.h"
#include "Mipmap.cs.hlsl.h"
#include "ResourceViewsD3D12.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <vector>

namespace GLibpp::Render
{

    // Vyroba zmensenych urovni textury na karte. Direct3D 12 ji na rozdil od
    // OpenGL nema, dela ji compute shader Shaders/Mipmap.cs.hlsl.
    // Konstruktor hazi, kdyz ovladac shader neprijme.
    class MipmapsD3D12
    {
        ID3D12Device& device;
        ComPtr<ID3D12RootSignature> root;
        ComPtr<ID3D12PipelineState> pipeline;

    public:

        // Mista v tabulce textur, ze kterych a do kterych se pocita; musi
        // vydrzet, nez karta prikazy dokonci.
        using Slots = std::vector<std::unique_ptr<ResourceViewsD3D12::Slot>>;

        explicit MipmapsD3D12(ID3D12Device& device) : device(device)
        {
            const Assets::DxilShader& shader = Assets::Hlsl::Mipmap_cs_hlsl;
            verifyD3D12(device.CreateRootSignature(0, shader.bytes, shader.size, IID_PPV_ARGS(&root)), "zmensovani textur: signatura shaderu nejde vytvorit");
            D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
            desc.pRootSignature = root.Get();
            desc.CS = { shader.bytes, shader.size };
            verifyD3D12(device.CreateComputePipelineState(&desc, IID_PPV_ARGS(&pipeline)), "zmensovani textur: shader ovladac neprijal");
        }

        MipmapsD3D12(const MipmapsD3D12&) = delete;
        MipmapsD3D12& operator=(const MipmapsD3D12&) = delete;

        // Mista pro record; hazi, kdyz v tabulce nejsou.
        static Slots reserve(ResourceViewsD3D12& views, uint32_t levels)
        {
            Slots slots;
            for (uint32_t i = 0; i < 2 * (levels - 1); ++i)
            {
                slots.push_back(std::make_unique<ResourceViewsD3D12::Slot>(views));
            }
            return slots;
        }

        // Zapise vyrobu urovni 1 az levels - 1. Textura (RGBA8 s
        // ALLOW_UNORDERED_ACCESS) ma vsechny urovne ve stavu COPY_DEST a na
        // konci ve stavu pro cteni vsemi shadery (mapu vysek cte domain shader). slots jsou z reserve.
        void record(ID3D12GraphicsCommandList& list, ID3D12Resource& texture, ResourceViewsD3D12& views, const Slots& slots,
                    uint32_t width, uint32_t height, uint32_t levels) const noexcept
        {
            constexpr D3D12_RESOURCE_STATES kRead = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
            constexpr D3D12_RESOURCE_STATES kWrite = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
            constexpr D3D12_RESOURCE_STATES kDone = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;

            ID3D12DescriptorHeap* const heaps[] = { views.heap() };
            list.SetDescriptorHeaps(1, heaps);
            list.SetComputeRootSignature(root.Get());
            list.SetPipelineState(pipeline.Get());
            for (uint32_t level = 1; level < levels; ++level)
            {
                transitionD3D12(list, texture, level == 1 ? D3D12_RESOURCE_STATE_COPY_DEST : kWrite, kRead, level - 1);
                transitionD3D12(list, texture, D3D12_RESOURCE_STATE_COPY_DEST, kWrite, level);

                const uint32_t from = slots[2 * (level - 1)]->index, to = slots[2 * (level - 1) + 1]->index;
                D3D12_SHADER_RESOURCE_VIEW_DESC read{};
                read.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                read.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                read.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                read.Texture2D.MostDetailedMip = level - 1;
                read.Texture2D.MipLevels = 1;
                device.CreateShaderResourceView(&texture, &read, views.cpu(from));
                D3D12_UNORDERED_ACCESS_VIEW_DESC write{};
                write.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                write.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
                write.Texture2D.MipSlice = level;
                device.CreateUnorderedAccessView(&texture, nullptr, &write, views.cpu(to));

                const uint32_t size[2] = { std::max(width >> level, 1u), std::max(height >> level, 1u) };
                list.SetComputeRoot32BitConstants(0, 2, size, 0);
                list.SetComputeRootDescriptorTable(1, views.gpu(from));
                list.SetComputeRootDescriptorTable(2, views.gpu(to));
                list.Dispatch((size[0] + 7) / 8, (size[1] + 7) / 8, 1);
            }
            for (uint32_t level = 0; level < levels; ++level)
            {
                transitionD3D12(list, texture, levels == 1 ? D3D12_RESOURCE_STATE_COPY_DEST : level + 1 == levels ? kWrite : kRead, kDone, level);
            }
        }
    };

}
