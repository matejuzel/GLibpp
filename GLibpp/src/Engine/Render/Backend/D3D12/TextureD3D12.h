#pragma once

#include "CommandQueueD3D12.h"
#include "D3D12Api.h"
#include "MipmapsD3D12.h"
#include "PreparedTexture.h"
#include "ResourceViewsD3D12.h"
#include "RipMap.h"
#include "TextureData.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace GLibpp::Render
{

    // Jedna uroven textury v pameti procesoru, radky shora; nic nevlastni.
    struct TextureLevelPixels
    {
        const uint32_t* pixels = nullptr;
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t level = 0;
    };

    // Pixely jedne urovne textury v pameti, ze ktere je karta zkopiruje: bud
    // vsechny, nebo postupne po castech o rowsAtOnce radcich. Texel 0xAARRGGBB
    // lezi v pameti jako B, G, R, A. Konstruktor pripravi prvni cast; hazi, kdyz pamet dojde.
    // Zdroj musi vydrzet do posledniho fillNext.
    class StagedPixelsD3D12
    {
        ComPtr<ID3D12Resource> upload;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
        TextureLevelPixels source;
        uint8_t* mapped = nullptr;   // platny po celou dobu zivota bufferu
        uint32_t rowsAtOnce;
        uint32_t firstRow = 0;       // pripravena cast
        uint32_t rows = 0;

    public:

        StagedPixelsD3D12(ID3D12Device& device, const D3D12_RESOURCE_DESC& desc, const TextureLevelPixels& source, const std::string& what, uint32_t rowsAtOnce)
            : source(source), rowsAtOnce(rowsAtOnce)
        {
            D3D12_RESOURCE_DESC part = desc;
            part.Width = source.width;
            part.Height = std::min(rowsAtOnce, source.height);
            part.MipLevels = 1;
            UINT64 bytes = 0;
            device.GetCopyableFootprints(&part, 0, 1, 0, &layout, nullptr, nullptr, &bytes);
            verifyD3D12(createBufferD3D12(device, D3D12_HEAP_TYPE_UPLOAD, bytes, upload), what);
            void* memory = nullptr;
            const D3D12_RANGE nothing{ 0, 0 };
            verifyD3D12(upload->Map(0, &nothing, &memory), what);
            mapped = static_cast<uint8_t*>(memory);
            fill(0);
        }

        // Pripravi dalsi cast misto predchozi, kterou uz karta musi mit
        // zkopirovanou. false = dal uz zadne radky nejsou.
        bool fillNext() noexcept
        {
            return fill(firstRow + rows);
        }

        bool isLastPart() const noexcept
        {
            return firstRow + rows == source.height;
        }

        size_t partBytes() const noexcept
        {
            return size_t(rows) * source.width * sizeof(uint32_t);
        }

        // Zapise kopii pripravene casti; uroven musi byt ve stavu COPY_DEST.
        void record(ID3D12GraphicsCommandList& list, ID3D12Resource& texture) const noexcept
        {
            D3D12_TEXTURE_COPY_LOCATION to{ .pResource = &texture, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX };
            to.SubresourceIndex = source.level;
            D3D12_TEXTURE_COPY_LOCATION from{ .pResource = upload.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };
            from.PlacedFootprint = layout;
            const D3D12_BOX part{ .right = source.width, .bottom = rows, .back = 1 };
            list.CopyTextureRegion(&to, 0, firstRow, 0, &from, &part);
        }

    private:

        bool fill(uint32_t first) noexcept
        {
            firstRow = first;
            rows = std::min(rowsAtOnce, source.height - first);
            for (uint32_t y = 0; y < rows; ++y)
            {
                std::memcpy(mapped + size_t(y) * layout.Footprint.RowPitch,
                            source.pixels + size_t(first + y) * source.width, size_t(source.width) * sizeof(uint32_t));
            }
            return rows > 0;
        }
    };

    inline std::string textureUploadText(const Assets::TextureData& data)
    {
        return "textura " + std::to_string(data.width) + " x " + std::to_string(data.height) + " nejde nahrat";
    }

    // Textura na karte i se zmensenymi urovnemi, zatim bez mista v tabulce textur.
    //
    // Konstruktory hazi, kdyz na texturu nestaci pamet, je moc velka nebo neni
    // kam zapisovat (ztracena karta). Data musi byt platna (isValid).
    struct TextureContentD3D12
    {
        // Kopie se neda prerusit: 320 MB najednou zdrzelo snimek o 30 ms (RTX 5070 Ti).
        static constexpr uint32_t kPartBytes = uint32_t(16) << 20;

        ComPtr<ID3D12Resource> texture;

        TextureContentD3D12() = default;

        // Nahrani se jen zapise; kreslit s texturou jde hned po nem ve stejnem seznamu.
        // Zmensene urovne vyrobi karta v tabulce views, ktera patri tomu, kdo zapisuje do
        // commands. Po vyjimce nic zapsaneho nezbude.
        TextureContentD3D12(ID3D12Device& device, CommandQueueD3D12& commands, ResourceViewsD3D12& views, const MipmapsD3D12& mipmaps,
                            const Assets::TextureData& data)
        {
            const std::string what = textureUploadText(data);
            const D3D12_RESOURCE_DESC desc = create(device, data, what, true);
            const uint32_t levels = desc.MipLevels;
            // vsechno, co muze selhat, jeste pred zapisem: zapsana kopie by texturu prezila
            const TextureLevelPixels all{ data.pixels.data(), data.width, data.height, 0 };
            const auto leftovers = std::make_shared<Leftovers>(StagedPixelsD3D12(device, desc, all, what, data.height), MipmapsD3D12::reserve(views, levels));
            ID3D12GraphicsCommandList* const list = commands.list();
            if (!list)
            {
                verifyD3D12(E_FAIL, what);
            }
            leftovers->pixels.record(*list, *texture.Get());
            // mapu vysek cte i domain shader
            constexpr D3D12_RESOURCE_STATES kAllShaders = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
            mipmaps.record(*list, *texture.Get(), views, leftovers->slots, data.width, data.height, levels, kAllShaders);
            commands.keep(leftovers);
        }

        // Frontou, ktera umi jen kopirovat (UploadQueueD3D12), i se zmensenymi urovnemi, ktere
        // spocital procesor. Po castech, mezi ktere se vejde kresleni; vrati se, az je textura
        // cela. Po vyjimce se commands uz nesmi pouzit.
        TextureContentD3D12(ID3D12Device& device, CommandQueueD3D12& commands, const PreparedTexture& prepared)
        {
            const Assets::TextureData& data = prepared.data;
            const std::string what = textureUploadText(data);
            const D3D12_RESOURCE_DESC desc = create(device, data, what, false);
            if (prepared.levels.empty())
            {
                throw std::runtime_error("Direct3D 12: " + what + ": chybi zmensene urovne");
            }
            const auto keptTexture = std::make_shared<ComPtr<ID3D12Resource>>(texture);
            size_t recorded = 0;
            for (uint32_t level = 0; level < desc.MipLevels; ++level)
            {
                const TextureLevelPixels source = levelOf(prepared, level);
                const uint32_t rowsAtOnce = std::max(kPartBytes / (source.width * uint32_t(sizeof(uint32_t))), 1u);
                const auto pixels = std::make_shared<StagedPixelsD3D12>(device, desc, source, what, rowsAtOnce);
                do
                {
                    ID3D12GraphicsCommandList* const list = commands.list();
                    if (!list)
                    {
                        verifyD3D12(E_FAIL, what);
                    }
                    // stav COMMON kopirovaci fronta do zapisu prevede a po provedeni vrati sama
                    pixels->record(*list, *texture.Get());
                    // kdyby karta nedokoncila kopii, drzi pamet fronta, i kdyz odsud vyletne vyjimka
                    commands.keep(pixels);
                    commands.keep(keptTexture);
                    recorded += pixels->partBytes();
                    if (!pixels->isLastPart() || recorded >= kPartBytes)
                    {
                        verifyD3D12(commands.submitAndWait(), what);
                        recorded = 0;
                    }
                }
                while (pixels->fillNext());
            }
            verifyD3D12(commands.submitAndWait(), what);
        }

    private:

        // co je potreba jen do dokonceni nahrani
        struct Leftovers
        {
            StagedPixelsD3D12 pixels;
            MipmapsD3D12::Slots slots;
        };

        // Uhlopricka tabulky urovni jsou obycejne zmensene urovne; kratsi strana zustane na jednom texelu.
        static TextureLevelPixels levelOf(const PreparedTexture& prepared, uint32_t level) noexcept
        {
            const RipLevels& levels = prepared.levels;
            const uint32_t u = std::min(level, levels.levelsU - 1);
            const uint32_t v = std::min(level, levels.levelsV - 1);
            return TextureLevelPixels{
                .pixels = levels.texels.data() + levels.offsets[size_t(v) * levels.levelsU + u],
                .width = ripLevelSize(prepared.data.width, level),
                .height = ripLevelSize(prepared.data.height, level),
                .level = level,
            };
        }

        // Prazdna textura se vsemi urovnemi. levelsOnCard = zmensene vyrobi karta
        D3D12_RESOURCE_DESC create(ID3D12Device& device, const Assets::TextureData& data, const std::string& what, bool levelsOnCard)
        {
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
            if (levelsOnCard && levels > 1)
            {
                desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
            }
            const D3D12_HEAP_PROPERTIES heap{ .Type = D3D12_HEAP_TYPE_DEFAULT };
            verifyD3D12(device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                levelsOnCard ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&texture)), what);
            return desc;
        }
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
            : view(views), content(device, commands, views, mipmaps, data)
        {
            describe(device, views);
        }

        // Prevezme texturu, kterou uz karta nahrala. Hazi, jen kdyz je tabulka plna.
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
