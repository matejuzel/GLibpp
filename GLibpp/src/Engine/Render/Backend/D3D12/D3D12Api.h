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
#include <cstdio>
#include <stdexcept>
#include <string>

namespace GLibpp::Render {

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
    };

    // Proc volani selhalo, do vyjimky nebo hlaseni.
    inline std::string failureTextD3D12(HRESULT result)
    {
        const char* reason = "";
        switch (result)
        {
        case E_OUTOFMEMORY:                    reason = "nedostatek pameti"; break;
        case E_INVALIDARG:                     reason = "neplatny nebo prilis velky rozmer"; break;
        case DXGI_ERROR_UNSUPPORTED:           reason = "karta to neumi"; break;
        case DXGI_ERROR_DEVICE_REMOVED:        reason = "karta odpojena nebo ovladac restartovany"; break;
        case DXGI_ERROR_DEVICE_HUNG:           reason = "karta prestala odpovidat"; break;
        case DXGI_ERROR_DEVICE_RESET:          reason = "ovladac restartovany"; break;
        case DXGI_ERROR_DRIVER_INTERNAL_ERROR: reason = "chyba ovladace"; break;
        default:                               reason = "volani selhalo"; break;
        }
        char text[96];
        std::snprintf(text, sizeof(text), "%s (0x%08lX)", reason, static_cast<unsigned long>(result));
        return text;
    }

    // Neuspech pri vzniku: vyjimka, ve ktere je, co se nepovedlo.
    inline void verifyD3D12(HRESULT result, const std::string& what)
    {
        if (FAILED(result)) [[unlikely]] throw std::runtime_error("Direct3D 12: " + what + ": " + failureTextD3D12(result));
    }

}
