#pragma once

#include "D3D12Api.h"
#include "RenderTargetBase.h"
#include "RenderTargetDescriptor.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace GLibpp::Render {

    // Target v pameti karty: textura a pohled (view), pres ktery se do ni kresli.
    // Podle popisu (isDepthFormat) barva BGRA8 - v pameti 0xAARRGGBB jako u DIB -
    // nebo hloubka ve floatu. Rozmer nemeni, pri zmene ho backend postavi znovu
    // (StableRegistry::reset). Konstruktor hazi pri nulovem nebo prilis velkem
    // rozmeru a nedostatku pameti a nic po sobe nenecha.
    //
    // Mezi volanimi backendu je textura vzdy pripravena ke kresleni (stav
    // kDrawState). Kdo ji potrebuje jinak, v temze seznamu prikazu ji vrati.
    class RenderTargetD3D12 : public RenderTargetBase
    {
    public:

        ComPtr<ID3D12Resource> texture;
        D3D12_CPU_DESCRIPTOR_HANDLE view{};   // RTV barvy nebo DSV hloubky

        // Jen barva okna: pamet, kam karta snimek zkopiruje a kterou procesor
        // cte, jak v ni snimek lezi, a pixely z ni (0xAARRGGBB).
        ComPtr<ID3D12Resource> download;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
        std::vector<uint32_t> readback;

        RenderTargetD3D12(ID3D12Device& device, const RenderTargetDescriptor& descriptor)
            : RenderTargetBase(descriptor)
        {
            constexpr uint32_t kMaxSide = D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION;
            // nulovy rozmer by karta mohla vzit jako "vsechny urovne", velky odmitne az pozdeji
            if (descriptor.width == 0 || descriptor.height == 0 || descriptor.width > kMaxSide || descriptor.height > kMaxSide)
                verify(E_INVALIDARG);

            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            desc.Width = descriptor.width;
            desc.Height = descriptor.height;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = 1;
            desc.Format = isDepth() ? kDepthFormat : kColorFormat;
            desc.SampleDesc.Count = 1;
            desc.Flags = isDepth() ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL : D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

            // mazani na tuhle hodnotu je nejrychlejsi; barvu pozadi hra meni, proto jen hloubka
            const D3D12_CLEAR_VALUE farthest{ .Format = desc.Format, .DepthStencil = { kDepthFar, 0 } };
            const D3D12_HEAP_PROPERTIES heap{ .Type = D3D12_HEAP_TYPE_DEFAULT };
            verify(device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, drawState(), isDepth() ? &farthest : nullptr, IID_PPV_ARGS(&texture)));

            const D3D12_DESCRIPTOR_HEAP_DESC views{
                .Type = isDepth() ? D3D12_DESCRIPTOR_HEAP_TYPE_DSV : D3D12_DESCRIPTOR_HEAP_TYPE_RTV, .NumDescriptors = 1 };
            verify(device.CreateDescriptorHeap(&views, IID_PPV_ARGS(&viewHeap)));
            view = viewHeap->GetCPUDescriptorHandleForHeapStart();
            if (isDepth()) device.CreateDepthStencilView(texture.Get(), nullptr, view);
            else device.CreateRenderTargetView(texture.Get(), nullptr, view);

            if (isDepth() || isShaderResource()) return;

            UINT64 bytes = 0;
            device.GetCopyableFootprints(&desc, 0, 1, 0, &layout, nullptr, nullptr, &bytes);
            verify(createBufferD3D12(device, D3D12_HEAP_TYPE_READBACK, bytes, download));
            readback.resize(size_t(descriptor.width) * descriptor.height);
        }

        RenderTargetD3D12(const RenderTargetD3D12&) = delete;
        RenderTargetD3D12& operator=(const RenderTargetD3D12&) = delete;

        static constexpr DXGI_FORMAT kColorFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
        static constexpr DXGI_FORMAT kDepthFormat = DXGI_FORMAT_D32_FLOAT;
        static constexpr float kDepthFar = 1.0f;   // Direct3D ma hloubku 0 (near) az 1 (far)

        bool isDepth() const noexcept { return isDepthFormat(descriptor.format); }

        // textura pro sampling; do okna se neposila
        bool isShaderResource() const noexcept { return descriptor.usage == TextureUsage::ShaderResource; }

        // stav, ve kterem se do textury kresli
        D3D12_RESOURCE_STATES drawState() const noexcept
        {
            return isDepth() ? D3D12_RESOURCE_STATE_DEPTH_WRITE : D3D12_RESOURCE_STATE_RENDER_TARGET;
        }

    private:

        ComPtr<ID3D12DescriptorHeap> viewHeap;   // drzi jediny pohled

        void verify(HRESULT result) const
        {
            if (FAILED(result))
                verifyD3D12(result, "target " + std::to_string(descriptor.width) + " x " + std::to_string(descriptor.height) + " nejde vytvorit");
        }
    };

}
