#pragma once

#include "CommandQueueD3D12.h"
#include "D3D12Api.h"
#include "MipmapsD3D12.h"
#include "ResourceViewsD3D12.h"
#include "RipMap.h"
#include "TextureData.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>

namespace GLibpp::Render {

    // Textura v pameti karty, ze ktere se jen vzorkuje, i se zmensenymi
    // urovnemi (dynamicka je nema, jeji obsah se bude menit).
    // Konstruktor data nahraje a pocka na kartu; tim dokonci i vsechno, co je
    // zapsane. Hazi, kdyz na texturu nestaci pamet nebo je moc velka. Data musi
    // byt platna (isValid).
    class TextureD3D12
    {
        ComPtr<ID3D12Resource> texture;
        ResourceViewsD3D12::Slot view;

    public:

        uint32_t slot() const noexcept { return view.index; }   // misto v tabulce textur

        TextureD3D12(ID3D12Device& device, CommandQueueD3D12& commands, ResourceViewsD3D12& views, MipmapsD3D12& mipmaps, const Assets::TextureData& data)
            : view(views)
        {
            const std::string what = "textura " + std::to_string(data.width) + " x " + std::to_string(data.height) + " nejde nahrat";
            const uint32_t largest = std::max(data.width, data.height);
            // odmitla by ji i karta, ladici vrstva by to ale brala jako chybu programu
            if (largest > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION) verifyD3D12(E_INVALIDARG, what);
            const uint32_t levels = data.dynamic ? 1u : ripLevelCount(largest);

            // Texel 0xAARRGGBB lezi v pameti jako B, G, R, A. Do BGRA8 ale
            // compute shader zapisovat nemusi umet, proto RGBA8 a slozky
            // prohodi az pohled.
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            desc.Width = data.width;
            desc.Height = data.height;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = UINT16(levels);
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.SampleDesc.Count = 1;
            if (levels > 1) desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
            const D3D12_HEAP_PROPERTIES heap{ .Type = D3D12_HEAP_TYPE_DEFAULT };
            verifyD3D12(device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&texture)), what);

            D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
            UINT64 bytes = 0;
            device.GetCopyableFootprints(&desc, 0, 1, 0, &layout, nullptr, nullptr, &bytes);
            ComPtr<ID3D12Resource> upload;
            verifyD3D12(createBufferD3D12(device, D3D12_HEAP_TYPE_UPLOAD, bytes, upload), what);
            void* mapped = nullptr;
            const D3D12_RANGE nothing{ 0, 0 };
            verifyD3D12(upload->Map(0, &nothing, &mapped), what);
            for (uint32_t y = 0; y < data.height; ++y)
                std::memcpy(static_cast<uint8_t*>(mapped) + size_t(y) * layout.Footprint.RowPitch,
                            data.pixels.data() + size_t(y) * data.width, size_t(data.width) * sizeof(uint32_t));
            upload->Unmap(0, nullptr);

            MipmapsD3D12::Slots inUse;   // do konce submitAndWait
            if (ID3D12GraphicsCommandList* const list = commands.list())
            {
                D3D12_TEXTURE_COPY_LOCATION to{ .pResource = texture.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX };
                D3D12_TEXTURE_COPY_LOCATION from{ .pResource = upload.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };
                from.PlacedFootprint = layout;
                // vyjimka jeste pred zapisem: zapsana kopie by texturu prezila
                inUse = MipmapsD3D12::reserve(views, levels);
                list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
                mipmaps.record(*list, *texture.Get(), views, inUse, data.width, data.height, levels);
            }
            verifyD3D12(commands.submitAndWait(), what);

            D3D12_SHADER_RESOURCE_VIEW_DESC read{};
            read.Format = desc.Format;
            read.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            read.Shader4ComponentMapping = D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(2, 1, 0, 3);
            read.Texture2D.MipLevels = levels;
            device.CreateShaderResourceView(texture.Get(), &read, views.cpu(view.index));
        }

        TextureD3D12(const TextureD3D12&) = delete;
        TextureD3D12& operator=(const TextureD3D12&) = delete;
    };

}
