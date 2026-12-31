#pragma once

#include "D3D12Api.h"
#include "RenderTargetBase.h"
#include "ResourceViewsD3D12.h"
#include "RenderTargetDescriptor.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <memory>
#include <string>
#include <vector>

namespace GLibpp::Render
{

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
        ComPtr<ID3D12Resource> resolved;   // hotovy obraz barvy s vic vzorky (resolve); jinak prazdne
        std::optional<ResourceViewsD3D12::Slot> sampled;   // misto v tabulce textur; barva okna ho nema
        D3D12_CPU_DESCRIPTOR_HANDLE view{};   // RTV barvy nebo DSV hloubky
        D3D12_CPU_DESCRIPTOR_HANDLE readOnlyView{};   // jen hloubka: testuje se, nezapisuje a shader ji smi cist

        // Kopie barvy pro povrchy, ktere zkresluji obraz za sebou (Material::distortion).
        // Zaklada ji a plni backend, az kdyz takovy povrch kresli.
        std::unique_ptr<RenderTargetD3D12> behind;
        bool behindFailed = false;   // kopie nejde vytvorit; zkusi se az s novym targetem

        // Jen barva okna, kterou bude cist procesor: pamet, kam karta snimek zkopiruje a kterou procesor
        // cte, jak v ni snimek lezi, a pixely z ni (0xAARRGGBB).
        ComPtr<ID3D12Resource> download;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
        std::vector<uint32_t> readback;

        // readable = barvu okna bude cist procesor
        RenderTargetD3D12(ID3D12Device& device, ResourceViewsD3D12& views, const RenderTargetDescriptor& descriptor, bool readable)
            : RenderTargetBase(descriptor)
        {
            constexpr uint32_t kMaxSide = D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION;
            // nulovy rozmer by karta mohla vzit jako "vsechny urovne", velky odmitne az pozdeji
            if (descriptor.width == 0 || descriptor.height == 0 || descriptor.width > kMaxSide || descriptor.height > kMaxSide)
            {
                verify(E_INVALIDARG);
            }

            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            desc.Width = descriptor.width;
            desc.Height = descriptor.height;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = 1;
            desc.Format = isDepth() ? DXGI_FORMAT_R32_TYPELESS : kColorFormat;   // hloubka se kresli jako D32 a cte jako R32
            desc.SampleDesc.Count = descriptor.samples;
            desc.Flags = isDepth() ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL : D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

            // mazani na tuhle hodnotu je nejrychlejsi; barvu pozadi hra meni, proto jen hloubka
            const D3D12_CLEAR_VALUE farthest{ .Format = kDepthFormat, .DepthStencil = { kDepthFar, 0 } };
            const D3D12_HEAP_PROPERTIES heap{ .Type = D3D12_HEAP_TYPE_DEFAULT };
            verify(device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, drawState(), isDepth() ? &farthest : nullptr, IID_PPV_ARGS(&texture)));
            if (isMultisampled() && !isDepth())
            {
                desc.SampleDesc.Count = 1;
                verify(device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, drawState(), nullptr, IID_PPV_ARGS(&resolved)));
            }

            const D3D12_DESCRIPTOR_HEAP_DESC drawViews{
                .Type = isDepth() ? D3D12_DESCRIPTOR_HEAP_TYPE_DSV : D3D12_DESCRIPTOR_HEAP_TYPE_RTV, .NumDescriptors = isDepth() ? 2u : 1u };
            verify(device.CreateDescriptorHeap(&drawViews, IID_PPV_ARGS(&viewHeap)));
            view = viewHeap->GetCPUDescriptorHandleForHeapStart();
            const D3D12_DEPTH_STENCIL_VIEW_DESC asDepth{ .Format = kDepthFormat, .ViewDimension = isMultisampled() ? D3D12_DSV_DIMENSION_TEXTURE2DMS : D3D12_DSV_DIMENSION_TEXTURE2D };
            if (isDepth())
            {
                device.CreateDepthStencilView(texture.Get(), &asDepth, view);
                D3D12_DEPTH_STENCIL_VIEW_DESC readOnly = asDepth;
                readOnly.Flags = D3D12_DSV_FLAG_READ_ONLY_DEPTH;
                readOnlyView = view;
                readOnlyView.ptr += device.GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
                device.CreateDepthStencilView(texture.Get(), &readOnly, readOnlyView);
            }
            else
            {
                device.CreateRenderTargetView(texture.Get(), nullptr, view);
            }

            if (isDepth() || isShaderResource())
            {
                sampled.emplace(views);
                D3D12_SHADER_RESOURCE_VIEW_DESC read{};
                read.Format = isDepth() ? DXGI_FORMAT_R32_FLOAT : kColorFormat;
                read.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                read.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                if (isMultisampled())
                {
                    read.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DMS;
                }
                else
                {
                    read.Texture2D.MipLevels = 1;
                }
                device.CreateShaderResourceView(texture.Get(), &read, views.cpu(sampled->index));
                return;
            }

            if (!readable)
            {
                return;
            }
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

        bool isDepth() const noexcept
        {
            return isDepthFormat(descriptor.format);
        }

        // textura pro sampling; do okna se neposila
        bool isShaderResource() const noexcept
        {
            return descriptor.usage == TextureUsage::ShaderResource;
        }

        bool isMultisampled() const noexcept
        {
            return descriptor.samples > 1;
        }

        // Obraz s jednim vzorkem na pixel, ktery se cte a ukazuje; mezi
        // volanimi backendu je ve stavu drawState(). Pred pouzitim resolve.
        ID3D12Resource& picture() const noexcept
        {
            return resolved ? *resolved.Get() : *texture.Get();
        }

        // Slouci vzorky barvy do textury s jednim vzorkem (stav RENDER_TARGET pred i po).
        void resolveTo(ID3D12GraphicsCommandList& list, ID3D12Resource& to) const noexcept
        {
            transitionD3D12(list, *texture.Get(), drawState(), D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
            transitionD3D12(list, to, drawState(), D3D12_RESOURCE_STATE_RESOLVE_DEST);
            list.ResolveSubresource(&to, 0, texture.Get(), 0, kColorFormat);
            transitionD3D12(list, *texture.Get(), D3D12_RESOURCE_STATE_RESOLVE_SOURCE, drawState());
            transitionD3D12(list, to, D3D12_RESOURCE_STATE_RESOLVE_DEST, drawState());
        }

        // Nejvetsi pocet vzorku, ktery karta umi pro barvu i hloubku a ktery
        // nepresahuje wanted; aspon 1.
        static uint32_t supportedSamples(ID3D12Device& device, uint32_t wanted) noexcept
        {
            const auto works = [&](DXGI_FORMAT format, uint32_t count)
            {
                D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS levels{ .Format = format, .SampleCount = count };
                return SUCCEEDED(device.CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &levels, sizeof(levels)))
                    && levels.NumQualityLevels > 0;
            };
            for (uint32_t count = 16; count > 1; count /= 2)
            {
                if (count <= wanted && works(kColorFormat, count) && works(kDepthFormat, count))
                {
                    return count;
                }
            }
            return 1;
        }

        // Stav textury mezi volanimi backendu: kresli se do ni. Jen mapa stinu
        // (hloubka s ShaderResource) se cte a kresli se do ni od shadowMapBegin do shadowMapEnd.
        D3D12_RESOURCE_STATES drawState() const noexcept
        {
            if (isDepth() && isShaderResource())
            {
                return D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            }
            return isDepth() ? D3D12_RESOURCE_STATE_DEPTH_WRITE : D3D12_RESOURCE_STATE_RENDER_TARGET;
        }

    private:

        ComPtr<ID3D12DescriptorHeap> viewHeap;   // drzi jediny pohled

        void verify(HRESULT result) const
        {
            if (FAILED(result))
            {
                verifyD3D12(result, "target " + std::to_string(descriptor.width) + " x " + std::to_string(descriptor.height) + " nejde vytvorit");
            }
        }
    };

}
