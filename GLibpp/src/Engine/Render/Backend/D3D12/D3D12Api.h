#pragma once

// Hlavicky Direct3D 12 na jednom miste. Direct3D existuje jen na Windows a jeho
// typy jsou COM rozhrani z <d3d12.h>, takze tenhle backend - jediny v enginu -
// hlavicky Windows vidi. Vyber karty a vznik zarizeni v nem nejsou: hotove
// zarizeni dostane jako typ (D3D12Context), dodava ho Platform.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <concepts>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace GLibpp::Render
{

    template <typename T>
    using ComPtr = Microsoft::WRL::ComPtr<T>;

    // Zive spojeni s kartou, ktere backend vlastni: vznikne konstruktorem (kdyz
    // to nejde, hazi std::runtime_error) a zije dele nez vsechno, co na nem
    // backend vytvori. Zarizeni smi pouzivat vic vlaken najednou.
    template <typename T>
    concept D3D12Context = std::default_initializable<T> && requires(const T& context)
    {
        { context.device() } noexcept -> std::same_as<ID3D12Device&>;
        { context.adapterName() } noexcept -> std::same_as<const char*>;   // UTF-8, do logu
        { context.freeVideoMemory() } noexcept -> std::same_as<uint64_t>;   // bajtu; UINT64_MAX = neni zname
    };

    // Proc volani selhalo, do vyjimky nebo hlaseni.
    inline std::string failureTextD3D12(HRESULT result)
    {
        const char* reason = "";
        switch (result)
        {
        case E_OUTOFMEMORY:
            reason = "nedostatek pameti";
            break;
        case E_INVALIDARG:
            reason = "neplatny nebo prilis velky rozmer";
            break;
        case DXGI_ERROR_UNSUPPORTED:
            reason = "karta to neumi";
            break;
        case DXGI_ERROR_DEVICE_REMOVED:
            reason = "karta odpojena nebo ovladac restartovany";
            break;
        case DXGI_ERROR_DEVICE_HUNG:
            reason = "karta prestala odpovidat";
            break;
        case DXGI_ERROR_DEVICE_RESET:
            reason = "ovladac restartovany";
            break;
        case DXGI_ERROR_DRIVER_INTERNAL_ERROR:
            reason = "chyba ovladace";
            break;
        default:
            reason = "volani selhalo";
            break;
        }
        char text[96];
        std::snprintf(text, sizeof(text), "%s (0x%08lX)", reason, static_cast<unsigned long>(result));
        return text;
    }

    // Buffer v pameti karty (DEFAULT) nebo v pameti sdilene s procesorem (UPLOAD
    // procesor pise, READBACK procesor cte).
    inline HRESULT createBufferD3D12(ID3D12Device& device, D3D12_HEAP_TYPE heap, uint64_t bytes, ComPtr<ID3D12Resource>& out,
                                     D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE) noexcept
    {
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = bytes;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        desc.Flags = flags;
        const D3D12_HEAP_PROPERTIES properties{ .Type = heap };
        // stavy, ve kterych kazdy druh pameti musi vzniknout
        const D3D12_RESOURCE_STATES state = heap == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ
            : heap == D3D12_HEAP_TYPE_READBACK ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COMMON;
        return device.CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&out));
    }

    // Karta si zmenu pouziti textury (kresleni, kopie, cteni) sama nehlida.
    inline void transitionD3D12(ID3D12GraphicsCommandList& list, ID3D12Resource& resource, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to,
                                uint32_t level = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES) noexcept
    {
        D3D12_RESOURCE_BARRIER barrier{ .Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION };
        barrier.Transition = { &resource, level, from, to };
        list.ResourceBarrier(1, &barrier);
    }

    // Neuspech pri vzniku: vyjimka, ve ktere je, co se nepovedlo.
    inline void verifyD3D12(HRESULT result, const std::string& what)
    {
        if (FAILED(result)) [[unlikely]]
        {
            throw std::runtime_error("Direct3D 12: " + what + ": " + failureTextD3D12(result));
        }
    }

    // Vejde se streamovany obsah do pameti karty? Kdyz ne, vyjimka. Preplnenou pamet by
    // Windows zacaly presouvat do pameti pocitace a kresleni by stalo; radsi zustane
    // nahradni obsah. Rezerva je na targety a na ostatni programy.
    template <D3D12Context Context>
    void verifyVideoMemoryD3D12(const Context& context, uint64_t bytes, const std::string& what)
    {
        constexpr uint64_t kSpare = uint64_t(512) << 20;
        const uint64_t available = context.freeVideoMemory();
        if (available == UINT64_MAX || (available >= kSpare && available - kSpare >= bytes))
        {
            return;
        }
        throw std::runtime_error("Direct3D 12: " + what + ": na karte zbyva jen " + std::to_string(available >> 20) + " MB");
    }

}
