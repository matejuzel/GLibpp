#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstdio>
#include <stdexcept>

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")

namespace GLibpp::Platform
{

    // Spojeni s kartou pres Direct3D 12 (splnuje Render::D3D12Context). Okno
    // nepotrebuje, kresli se do textur. Vyzaduje uroven 12_0.
    //
    // kWarp = false: nejvykonnejsi karta stroje, ktera uroven 12_0 umi.
    // kWarp = true: kreslic na procesoru, ktery je soucasti Windows. Pouzivaji
    // ho testy: chova se vsude stejne, i na stroji bez karty.
    //
    // Kdyz to nejde, konstruktor vyhodi std::runtime_error.
    template <bool kWarp>
    class ContextD3D12Of
    {
        Microsoft::WRL::ComPtr<ID3D12Device> d3d;
        Microsoft::WRL::ComPtr<IDXGIAdapter3> memoryOf;   // prazdny = Windows pamet karty nesdeli
        char name[256] = "?";

    public:

        ContextD3D12Of()
        {
            Microsoft::WRL::ComPtr<IDXGIFactory6> factory;
            HRESULT result = CreateDXGIFactory2(0, IID_PPV_ARGS(&factory));
            if (FAILED(result))
            {
                fail("CreateDXGIFactory2", result);
            }

            Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
            if constexpr (kWarp)
            {
                result = factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter));
                if (SUCCEEDED(result))
                {
                    result = open(*adapter.Get());
                }
            }
            else
            {
                result = DXGI_ERROR_NOT_FOUND;   // zadna karta
                for (UINT i = 0; !d3d; ++i)
                {
                    const HRESULT found = factory->EnumAdapterByGpuPreference(i,
                        DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter));
                    if (found != S_OK)
                    {
                        break;   // dalsi karta uz neni
                    }
                    DXGI_ADAPTER_DESC1 desc{};
                    // kreslic na procesoru misto karty by byl tise pomaly
                    if (FAILED(adapter->GetDesc1(&desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
                    {
                        continue;
                    }
                    result = open(*adapter.Get());
                }
            }
            if (!d3d)
            {
                fail("D3D12CreateDevice (uroven 12_0)", result);
            }
        }

        ContextD3D12Of(const ContextD3D12Of&) = delete;
        ContextD3D12Of& operator=(const ContextD3D12Of&) = delete;

        ID3D12Device& device() const noexcept
        {
            return *d3d.Get();
        }

        const char* adapterName() const noexcept
        {
            return name;
        }

        // Kolik bajtu vlastni pameti karty si program smi jeste vzit, nez ji Windows zacnou
        // presouvat do pameti pocitace. UINT64_MAX = neni zname. Z kterehokoli vlakna.
        uint64_t freeVideoMemory() const noexcept
        {
            DXGI_QUERY_VIDEO_MEMORY_INFO info{};
            if (!memoryOf || FAILED(memoryOf->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)) || info.Budget == 0)
            {
                return UINT64_MAX;
            }
            return info.Budget > info.CurrentUsage ? info.Budget - info.CurrentUsage : 0;
        }

    private:

        HRESULT open(IDXGIAdapter1& adapter) noexcept
        {
            const HRESULT result = D3D12CreateDevice(&adapter, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&d3d));
            DXGI_ADAPTER_DESC1 desc{};
            if (SUCCEEDED(result) && SUCCEEDED(adapter.GetDesc1(&desc)))
            {
                adapter.QueryInterface(IID_PPV_ARGS(&memoryOf));
                WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, int(sizeof(name)), nullptr, nullptr);
            }
            return result;
        }

        [[noreturn]] static void fail(const char* call, HRESULT result)
        {
            char text[160];
            std::snprintf(text, sizeof(text), "Direct3D 12 na tomto stroji nejde: %s selhalo (0x%08lX)",
                call, static_cast<unsigned long>(result));
            throw std::runtime_error(text);
        }
    };

    using ContextD3D12 = ContextD3D12Of<false>;
    using ContextD3D12Warp = ContextD3D12Of<true>;

}
