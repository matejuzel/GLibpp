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
#include <memory>
#include <string>
#include <utility>

namespace GLibpp::Render
{

    // Pixely textury v pameti, ze ktere je karta zkopiruje do urovne 0: bud
    // vsechny, nebo postupne po castech o rowsAtOnce radcich. Texel 0xAARRGGBB
    // lezi v pameti jako B, G, R, A. Konstruktor pripravi prvni cast; hazi, kdyz pamet dojde.
    class StagedPixelsD3D12
    {
        ComPtr<ID3D12Resource> upload;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
        uint8_t* mapped = nullptr;   // platny po celou dobu zivota bufferu
        uint32_t rowsAtOnce;
        uint32_t firstRow = 0;       // pripravena cast
        uint32_t rows = 0;

    public:

        StagedPixelsD3D12(ID3D12Device& device, const D3D12_RESOURCE_DESC& desc, const Assets::TextureData& data, const std::string& what, uint32_t rowsAtOnce)
            : rowsAtOnce(rowsAtOnce)
        {
            D3D12_RESOURCE_DESC part = desc;
            part.Height = std::min(rowsAtOnce, data.height);
            part.MipLevels = 1;
            UINT64 bytes = 0;
            device.GetCopyableFootprints(&part, 0, 1, 0, &layout, nullptr, nullptr, &bytes);
            verifyD3D12(createBufferD3D12(device, D3D12_HEAP_TYPE_UPLOAD, bytes, upload), what);
            void* memory = nullptr;
            const D3D12_RANGE nothing{ 0, 0 };
            verifyD3D12(upload->Map(0, &nothing, &memory), what);
            mapped = static_cast<uint8_t*>(memory);
            fill(data, 0);
        }

        // Pripravi cast od radku first misto predchozi, kterou uz karta musi mit
        // zkopirovanou. false = dal uz zadne radky nejsou.
        bool fill(const Assets::TextureData& data, uint32_t first) noexcept
        {
            firstRow = first;
            rows = std::min(rowsAtOnce, data.height - first);
            for (uint32_t y = 0; y < rows; ++y)
            {
                std::memcpy(mapped + size_t(y) * layout.Footprint.RowPitch,
                            data.pixels.data() + size_t(first + y) * data.width, size_t(data.width) * sizeof(uint32_t));
            }
            return rows > 0;
        }

        bool fillNext(const Assets::TextureData& data) noexcept
        {
            return fill(data, firstRow + rows);
        }

        // Zapise kopii pripravene casti; uroven 0 musi byt ve stavu COPY_DEST.
        void record(ID3D12GraphicsCommandList& list, ID3D12Resource& texture) const noexcept
        {
            D3D12_TEXTURE_COPY_LOCATION to{ .pResource = &texture, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX };
            D3D12_TEXTURE_COPY_LOCATION from{ .pResource = upload.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };
            from.PlacedFootprint = layout;
            const D3D12_BOX part{ .right = layout.Footprint.Width, .bottom = rows, .back = 1 };
            list.CopyTextureRegion(&to, 0, firstRow, 0, &from, &part);
        }
    };

    inline std::string textureUploadText(const Assets::TextureData& data)
    {
        return "textura " + std::to_string(data.width) + " x " + std::to_string(data.height) + " nejde nahrat";
    }

    // Jak se textura dostane na kartu.
    enum class TextureUploadD3D12
    {
        WithFrame,   // nahrani se jen zapise; kreslit s texturou jde hned po nem ve stejnem seznamu
        InParts      // jinou frontou, nez ktera kresli: po castech, mezi ktere se vejde kresleni, a pocka se na ne
    };

    // Textura na karte i se zmensenymi urovnemi, zatim bez mista v tabulce textur.
    //
    // Konstruktor hazi, kdyz na texturu nestaci pamet, je moc velka nebo neni
    // kam zapisovat (ztracena karta); nic zapsaneho pak nezbude. Data musi byt
    // platna (isValid). views je tabulka, ve ktere se urovne pocitaji; patri
    // tomu, kdo zapisuje do commands.
    struct TextureContentD3D12
    {
        // Kopie se neda prerusit: 320 MB najednou zdrzelo snimek o 30 ms (RTX 5070 Ti).
        static constexpr uint32_t kPartBytes = uint32_t(16) << 20;

        ComPtr<ID3D12Resource> texture;

        TextureContentD3D12() = default;

        TextureContentD3D12(ID3D12Device& device, CommandQueueD3D12& commands, ResourceViewsD3D12& views, const MipmapsD3D12& mipmaps,
                            const Assets::TextureData& data, TextureUploadD3D12 upload)
        {
            const std::string what = textureUploadText(data);
            const uint32_t largest = std::max(data.width, data.height);
            // odmitla by ji i karta, ladici vrstva by to ale brala jako chybu programu
            if (largest > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION)
            {
                verifyD3D12(E_INVALIDARG, what);
            }
            const uint32_t levels = ripLevelCount(largest);

            // Do BGRA8 compute shader zapisovat nemusi umet, proto RGBA8 a
            // slozky prohodi az pohled.
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            desc.Width = data.width;
            desc.Height = data.height;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = UINT16(levels);
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.SampleDesc.Count = 1;
            if (levels > 1)
            {
                desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
            }
            const D3D12_HEAP_PROPERTIES heap{ .Type = D3D12_HEAP_TYPE_DEFAULT };
            verifyD3D12(device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&texture)), what);

            const bool inParts = upload == TextureUploadD3D12::InParts;
            const uint32_t rowsAtOnce = inParts ? std::max(kPartBytes / (data.width * uint32_t(sizeof(uint32_t))), 1u) : data.height;
            // vsechno, co muze selhat, jeste pred zapisem: zapsana kopie by texturu prezila
            const auto leftovers = std::make_shared<Leftovers>(StagedPixelsD3D12(device, desc, data, what, rowsAtOnce), MipmapsD3D12::reserve(views, levels));
            ID3D12GraphicsCommandList* const list = commands.list();
            if (!list)
            {
                verifyD3D12(E_FAIL, what);
            }
            leftovers->pixels.record(*list, *texture.Get());
            if (!inParts)
            {
                // mapu vysek cte i domain shader
                constexpr D3D12_RESOURCE_STATES kAllShaders = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
                mipmaps.record(*list, *texture.Get(), views, leftovers->slots, data.width, data.height, levels, kAllShaders);
                commands.keep(leftovers);
                return;
            }
            verifyD3D12(commands.submitAndWait(), what);
            while (leftovers->pixels.fillNext(data))
            {
                leftovers->pixels.record(*list, *texture.Get());
                verifyD3D12(commands.submitAndWait(), what);
            }
            // do cteni ji ze stavu COMMON prevede kreslici fronta sama
            mipmaps.record(*list, *texture.Get(), views, leftovers->slots, data.width, data.height, levels, D3D12_RESOURCE_STATE_COMMON);
            verifyD3D12(commands.submitAndWait(), what);
        }

    private:

        // co je potreba jen do dokonceni nahrani
        struct Leftovers
        {
            StagedPixelsD3D12 pixels;
            MipmapsD3D12::Slots slots;
        };
    };

    // Textura v pameti karty, ze ktere se jen vzorkuje (staticka nebo
    // streamovana). Textura, do ktere se i kresli, je RenderTargetD3D12.
    // Zaniknout smi, az karta dokonci prikazy, ktere s ni kresli (CommandQueueD3D12::keep).
    class TextureD3D12
    {
        ResourceViewsD3D12::Slot view;   // driv nez obsah: plna tabulka nic zapsaneho nenecha
        TextureContentD3D12 content;

    public:

        // misto v tabulce textur
        uint32_t slot() const noexcept
        {
            return view.index;
        }

        // Nahrani zapise do seznamu prikazu, kreslit jde hned po nem. Hazi jako TextureContentD3D12.
        TextureD3D12(ID3D12Device& device, CommandQueueD3D12& commands, ResourceViewsD3D12& views, const MipmapsD3D12& mipmaps, const Assets::TextureData& data)
            : view(views), content(device, commands, views, mipmaps, data, TextureUploadD3D12::WithFrame)
        {
            describe(device, views);
        }

        // Prevezme texturu, kterou uz karta nahrala (InParts). Hazi, jen kdyz je tabulka plna.
        TextureD3D12(ID3D12Device& device, ResourceViewsD3D12& views, TextureContentD3D12&& uploaded)
            : view(views), content(std::move(uploaded))
        {
            describe(device, views);
        }

        TextureD3D12(const TextureD3D12&) = delete;
        TextureD3D12& operator=(const TextureD3D12&) = delete;

    private:

        void describe(ID3D12Device& device, ResourceViewsD3D12& views) const noexcept
        {
            D3D12_SHADER_RESOURCE_VIEW_DESC read{};
            read.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            read.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            read.Shader4ComponentMapping = D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(2, 1, 0, 3);
            read.Texture2D.MipLevels = UINT(-1);   // vsechny
            device.CreateShaderResourceView(content.texture.Get(), &read, views.cpu(view.index));
        }
    };

}
