#pragma once

#include "D3D12Api.h"

#include <cstdint>
#include <stdexcept>
#include <vector>

namespace GLibpp::Render
{

    // Tabulka popisu textur, ze ktere shadery textury ctou (descriptor heap).
    // Karta umi mit navazanou jen jednu, proto je v backendu jedna pro vsechny;
    // kazda textura v ni ma sve misto. Misto 0 je "zadna textura", misto 1 totez
    // pro shader, ktery ceka texturu s vic vzorky (druh musi sedet, i kdyz ji necte).
    // Misto se smi vratit a prepsat, az ho karta necte (po submitAndWait).
    class ResourceViewsD3D12
    {
        ComPtr<ID3D12DescriptorHeap> table;
        ID3D12Device& device;
        std::vector<uint32_t> freeSlots;
        uint32_t step = 0;

    public:

        static constexpr uint32_t kSlots = 4096;
        static constexpr uint32_t kNone = 0;
        static constexpr uint32_t kNoneSamples = 1;

        explicit ResourceViewsD3D12(ID3D12Device& device) : device(device)
        {
            const D3D12_DESCRIPTOR_HEAP_DESC desc{ .Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = kSlots,
                                                   .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE };
            verifyD3D12(device.CreateDescriptorHeap(&desc, IID_PPV_ARGS(&table)), "tabulka textur nejde vytvorit");
            step = device.GetDescriptorHandleIncrementSize(desc.Type);
            for (uint32_t slot = kSlots - 1; slot > kNoneSamples; --slot)
            {
                freeSlots.push_back(slot);
            }

            D3D12_SHADER_RESOURCE_VIEW_DESC none{};
            none.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            none.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            none.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            none.Texture2D.MipLevels = 1;
            device.CreateShaderResourceView(nullptr, &none, cpu(kNone));

            D3D12_SHADER_RESOURCE_VIEW_DESC noneSamples{};
            noneSamples.Format = DXGI_FORMAT_R32_FLOAT;
            noneSamples.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DMS;
            noneSamples.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            device.CreateShaderResourceView(nullptr, &noneSamples, cpu(kNoneSamples));
        }

        ResourceViewsD3D12(const ResourceViewsD3D12&) = delete;
        ResourceViewsD3D12& operator=(const ResourceViewsD3D12&) = delete;

        ID3D12DescriptorHeap* heap() const noexcept
        {
            return table.Get();
        }

        D3D12_CPU_DESCRIPTOR_HANDLE cpu(uint32_t slot) const noexcept
        {
            return { table->GetCPUDescriptorHandleForHeapStart().ptr + SIZE_T(slot) * step };
        }

        D3D12_GPU_DESCRIPTOR_HANDLE gpu(uint32_t slot) const noexcept
        {
            return { table->GetGPUDescriptorHandleForHeapStart().ptr + UINT64(slot) * step };
        }

        // Jedno misto; vrati ho destruktor.
        class Slot
        {
            ResourceViewsD3D12& views;

        public:

            const uint32_t index;

            // hazi, kdyz je tabulka plna
            explicit Slot(ResourceViewsD3D12& views) : views(views), index(views.take()) {}

            // misto ve vektoru uz ma, nic nealokuje
            ~Slot()
            {
                views.freeSlots.push_back(index);
            }

            Slot(const Slot&) = delete;
            Slot& operator=(const Slot&) = delete;
        };

    private:

        uint32_t take()
        {
            if (freeSlots.empty())
            {
                throw std::runtime_error("Direct3D 12: vic textur, nez kolik jich backend unese");
            }
            const uint32_t slot = freeSlots.back();
            freeSlots.pop_back();
            return slot;
        }
    };

}
