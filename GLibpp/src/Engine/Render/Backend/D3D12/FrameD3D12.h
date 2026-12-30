#pragma once

#include "D3D12Api.h"

namespace GLibpp::Render
{

    // Hotovy snimek na karte (PresentImage::d3d12), aby ho prezenter ukazal bez
    // kopie pres pamet procesoru. Vydava ho BackendD3D12 s FrameOutputD3D12::Card.
    //
    // Pri predani karta nic nedela. Kdo z textury cte, vrati ji do stavu state
    // a pocka na kartu, nez se vrati: backend do ni pak kresli dalsi snimek a
    // pri zmene rozmeru ji zahodi.
    struct FrameD3D12
    {
        ID3D12Device* device = nullptr;
        ID3D12Resource* texture = nullptr;   // BGRA8, jedna uroven, rozmer jako PresentImage
        D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
    };

    // Kam BackendD3D12 vydava hotovy snimek.
    enum class FrameOutputD3D12
    {
        Memory,   // precte ho do pameti procesoru: pro prezenter GDI a testy
        Card      // necha ho na karte: jen pro prezenter, ktery cte FrameD3D12
    };

}
