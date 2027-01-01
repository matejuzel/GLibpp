#pragma once

#include "PreparedTexture.h"
#include "ResourceHandles.h"

#include <utility>

namespace GLibpp::Render
{

    // Nahravani streamovanych textur mimo render vlakno (backlog Streaming-13).
    //
    // Kazdy backend ma NAHRAVAC (TextureUploaderOf<Backend>::type): objekt,
    // ktery pouziva jedine vlakno - pracovni vlakno streamovani - a z pripravene
    // textury (PreparedTexture, RAM) udela NAHRANOU texturu (Staged): obsah,
    // ktery backend pak jen zapoji. Render vlakno ji mezi snimky zapoji
    // (attachStaged), az status() rekne Ready; do te doby kresli nahradni
    // texturu a na nic neceka. Tak se nahrani na GPU (alokace, kopie stovek MB)
    // nepocita do zadneho snimku.
    //
    // Co nahravac a nahrana textura musi umet:
    //   Uploader() noexcept                      vznika na pracovnim vlakne
    //   Staged Uploader::stage(PreparedTexture&&) noexcept
    //                                            na pracovnim vlakne; selhani =
    //                                            Staged se status Failed
    //   StagedStatus Staged::status() noexcept   na render vlakne, bez cekani
    //   const char* Staged::error() const        duvod pri Failed
    //   Staged() a prirazeni presunem         (fronta, prazdny vysledek)
    //   Staged je move-only a sam uvolni, co nezapojeny drzi (i pri konci behu,
    //                                            na vlakne hostitele, po zaniku backendu)
    //   ~Uploader()                              na vlakne hostitele, az pracovni
    //                                            vlakno skoncilo - nahravac s
    //                                            kontextem vazanym na vlakno
    //                                            (OpenGL) si ho musi uklidit sam.
    //                                            Vsechny Staged, ktere backend
    //                                            neprevzal, zaniknou pred nim
    //   bool Backend::textureAttach(h, Staged&&)  render vlakno, mezi snimky
    //
    // Backend bez vlastniho nahravace dostane CpuTextureUploader: textura zustane
    // v RAM a zapojeni ji preda GuardedBackend::textureStream (kopie na render
    // vlakne, jako pred Streaming-13). Vlastni nahravac ma CUDA
    // (TextureUploaderCUDA); OpenGL by mel sdileny kontext nebo PBO, DirectX 11
    // muze texturu vytvorit primo na pracovnim vlakne.

    enum class StagedStatus { Pending, Ready, Failed };

    struct CpuStagedTexture
    {
        PreparedTexture texture;

        StagedStatus status() const noexcept
        {
            return StagedStatus::Ready;
        }

        const char* error() const noexcept
        {
            return "";
        }
    };

    struct CpuTextureUploader
    {
        CpuStagedTexture stage(PreparedTexture&& texture) noexcept
        {
            return CpuStagedTexture{ std::move(texture) };
        }
    };

    // nahravac backendu: Backend::TextureUploader, jinak CpuTextureUploader
    template <typename Backend>
    struct TextureUploaderOf
    {
        using type = CpuTextureUploader;
    };

    template <typename Backend>
        requires requires { typename Backend::TextureUploader; }
    struct TextureUploaderOf<Backend>
    {
        using type = typename Backend::TextureUploader;
    };

    // zapoji nahranou texturu do mista (render vlakno, mezi snimky); obsah,
    // ktery backend z mista vyndal, da do retired (uvolni se mimo render
    // vlakno, Chyba-23)
    template <typename Backend, typename Staged>
    bool attachStaged(Backend& backend, Assets::TextureHandle slot, Staged&& staged, PreparedTexture* /*retired*/) noexcept
    {
        return backend.textureAttach(slot, std::move(staged));
    }

    template <typename Backend>
    bool attachStaged(Backend& backend, Assets::TextureHandle slot, CpuStagedTexture&& staged, PreparedTexture* retired) noexcept
    {
        return backend.textureStream(slot, std::move(staged.texture), retired);
    }

}
