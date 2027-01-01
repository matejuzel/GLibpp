#pragma once

#include "D3D12Api.h"
#include "Log.h"

#include <cstddef>

namespace GLibpp::Render
{

    // Co karta delala, kdyz prestala odpovidat. Windows to zaznamenavaji, jen kdyz
    // se o to rekne pred vznikem zarizeni (recordDeviceLossD3D12).

    // Zapne zaznam pro zarizeni, ktera teprve vzniknou, v celem procesu a uz natrvalo.
    // Karta si pak za kazdym prikazem pise, kam dosla, takze kresli pomaleji. false = tyto
    // Windows to neumi.
    inline bool recordDeviceLossD3D12() noexcept
    {
        ComPtr<ID3D12DeviceRemovedExtendedDataSettings> settings;
        if (FAILED(D3D12GetDebugInterface(IID_PPV_ARGS(&settings))))
        {
            return false;
        }
        settings->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
        settings->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
        return true;
    }

    inline const char* operationNameD3D12(D3D12_AUTO_BREADCRUMB_OP operation) noexcept
    {
        switch (operation)
        {
        case D3D12_AUTO_BREADCRUMB_OP_DRAWINSTANCED:
            return "DrawInstanced";
        case D3D12_AUTO_BREADCRUMB_OP_DRAWINDEXEDINSTANCED:
            return "DrawIndexedInstanced";
        case D3D12_AUTO_BREADCRUMB_OP_DISPATCH:
            return "Dispatch";
        case D3D12_AUTO_BREADCRUMB_OP_COPYBUFFERREGION:
            return "CopyBufferRegion";
        case D3D12_AUTO_BREADCRUMB_OP_COPYTEXTUREREGION:
            return "CopyTextureRegion";
        case D3D12_AUTO_BREADCRUMB_OP_COPYRESOURCE:
            return "CopyResource";
        case D3D12_AUTO_BREADCRUMB_OP_RESOLVESUBRESOURCE:
            return "ResolveSubresource";
        case D3D12_AUTO_BREADCRUMB_OP_CLEARRENDERTARGETVIEW:
            return "ClearRenderTargetView";
        case D3D12_AUTO_BREADCRUMB_OP_CLEARDEPTHSTENCILVIEW:
            return "ClearDepthStencilView";
        case D3D12_AUTO_BREADCRUMB_OP_RESOURCEBARRIER:
            return "ResourceBarrier";
        case D3D12_AUTO_BREADCRUMB_OP_PRESENT:
            return "Present";
        default:
            return "jiny prikaz";
        }
    }

    // Vypise zaznam o ztracene karte do hlaseni: kazdy seznam prikazu, ktery karta
    // zacala a nedokoncila, a pamet, na kterou sahla neplatne. Bez zaznamu nic.
    inline void reportLostDeviceD3D12(ID3D12Device& device) noexcept
    {
        constexpr uint32_t kMostLists = 8;
        constexpr uint32_t kMostAllocations = 8;
        ComPtr<ID3D12DeviceRemovedExtendedData> data;
        D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT work{};
        if (FAILED(device.QueryInterface(IID_PPV_ARGS(&data))) || FAILED(data->GetAutoBreadcrumbsOutput(&work)))
        {
            return;
        }
        uint32_t lists = 0;
        for (const D3D12_AUTO_BREADCRUMB_NODE* node = work.pHeadAutoBreadcrumbNode; node && lists < kMostLists; node = node->pNext)
        {
            const uint32_t done = node->pLastBreadcrumbValue ? *node->pLastBreadcrumbValue : 0;
            if (done == 0 || done >= node->BreadcrumbCount || !node->pCommandHistory)
            {
                continue;
            }
            ++lists;
            // jen jmeno: seznam sam uz nemusi existovat
            const wchar_t* const name = node->pCommandListDebugNameW ? node->pCommandListDebugNameW : L"beze jmena";
            Core::Log::error("Direct3D 12: karta nedokoncila seznam prikazu (%ls): hotovo %u z %u, naposledy %s, na rade %s",
                name, done, node->BreadcrumbCount, operationNameD3D12(node->pCommandHistory[done - 1]),
                operationNameD3D12(node->pCommandHistory[done]));
        }
        D3D12_DRED_PAGE_FAULT_OUTPUT fault{};
        if (FAILED(data->GetPageFaultAllocationOutput(&fault)) || fault.PageFaultVA == 0)
        {
            return;
        }
        Core::Log::error("Direct3D 12: karta sahla na neplatnou adresu 0x%llX", static_cast<unsigned long long>(fault.PageFaultVA));
        uint32_t freed = 0;
        for (const D3D12_DRED_ALLOCATION_NODE* node = fault.pHeadRecentFreedAllocationNode; node && freed < kMostAllocations; node = node->pNext)
        {
            ++freed;
            Core::Log::error("Direct3D 12: na te adrese byl nedavno uvolneny zdroj (druh %d, %s)", int(node->AllocationType),
                node->ObjectNameA ? node->ObjectNameA : "beze jmena");
        }
    }

}
