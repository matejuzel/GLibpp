#pragma once

#include "CommandQueueD3D12.h"
#include "D3D12Api.h"
#include "PreparedTexture.h"
#include "TextureD3D12.h"
#include "TextureUpload.h"
#include "UploadQueueD3D12.h"

#include <exception>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace GLibpp::Render
{

    // Streamovana textura nahrana mimo render vlakno (kontrakt v TextureUpload.h).
    // Karta s ni uz skoncila, na nic se neceka. Bez textury = nahrani selhalo.
    struct StagedTextureD3D12
    {
        TextureContentD3D12 content;
        std::string failure;

        StagedTextureD3D12() = default;
        StagedTextureD3D12(StagedTextureD3D12&&) noexcept = default;
        StagedTextureD3D12& operator=(StagedTextureD3D12&&) noexcept = default;

        StagedStatus status() const noexcept
        {
            return content.texture ? StagedStatus::Ready : StagedStatus::Failed;
        }

        const char* error() const noexcept
        {
            return failure.c_str();
        }
    };

    // Nahravac textur pro BackendD3D12 (backlog Streaming-19). Kopii stovek MB
    // dela karta soubezne s kreslenim frontou, ktera nic jineho neumi
    // (UploadQueueD3D12), a ceka na ni pracovni vlakno, ne render. Zmensene urovne
    // spocital uz procesor (prepareTexture).
    //
    // Context je vlastni spojeni, zarizeni ale tentyz objekt jako v backendu:
    // Direct3D 12 ma pro jednu kartu v procesu jen jedno. BackendD3D12::textureAttach
    // to overuje. Spojeni vznika s prvni texturou a po selhani znovu.
    template <D3D12Context Context>
    class TextureUploaderD3D12
    {
        struct Connection
        {
            Context context;
            std::shared_ptr<UploadQueueD3D12> queue = UploadQueueD3D12::of(context.device());
            CommandQueueD3D12 commands{ context.device(), queue->onCard(), L"nahravani textur" };
        };
        std::unique_ptr<Connection> connection;

    public:

        TextureUploaderD3D12() noexcept = default;
        TextureUploaderD3D12(const TextureUploaderD3D12&) = delete;
        TextureUploaderD3D12& operator=(const TextureUploaderD3D12&) = delete;

        // Pracovni vlakno; vrati se, az je textura na karte cela.
        StagedTextureD3D12 stage(PreparedTexture&& texture) noexcept
        {
            StagedTextureD3D12 staged;
            try
            {
                staged.content = upload(texture);
            }
            catch (const std::exception& error)
            {
                explain(staged, error.what());
            }
            catch (...)
            {
                explain(staged, "neznama vyjimka");
            }
            return staged;
        }

    private:

        TextureContentD3D12 upload(const PreparedTexture& texture)
        {
            if (!texture.data.isValid())
            {
                throw std::runtime_error("neplatna data textury");
            }
            if (!connection)
            {
                connection = std::make_unique<Connection>();
            }
            Connection& card = *connection;
            const uint64_t pixels = uint64_t(texture.data.width) * texture.data.height * sizeof(uint32_t);
            verifyVideoMemoryD3D12(card.context, pixels + pixels / 3, textureUploadText(texture.data));   // i se zmensenymi urovnemi
            return TextureContentD3D12(card.context.device(), card.commands, texture);
        }

        void explain(StagedTextureD3D12& staged, const char* reason) noexcept
        {
            connection.reset();
            try
            {
                staged.failure = reason;
            }
            catch (...)
            {
                // bez pameti i na duvod: staci, ze textura chybi
            }
        }
    };

}
