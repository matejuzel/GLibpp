#pragma once

#include "GLApi.h"
#include "RipMap.h"
#include "TextureData.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <stdexcept>

namespace GLibpp::Render
{

    // Vyhodi vyjimku, kdyz je textura pro kartu moc velka.
    inline void checkTextureSizeGL(const GLApi& api, uint32_t width, uint32_t height)
    {
        int64_t largest = 0;
        api.GetInteger64v(gl::kMaxTextureSize, &largest);
        if (int64_t(std::max(width, height)) <= largest)
        {
            return;
        }
        char text[128];
        std::snprintf(text, sizeof(text), "OpenGL: textura %u x %u nejde nahrat: karta tak velkou neumi, nejvetsi strana je %u",
                      static_cast<unsigned>(width), static_cast<unsigned>(height), static_cast<unsigned>(largest));
        throw std::runtime_error(text);
    }

    // Prepise uroven 0 textury pixely data (ARGB); rozmer musi sedet.
    inline void uploadPixelsGL(const GLApi& api, uint32_t texture, const Assets::TextureData& data) noexcept
    {
        api.TextureSubImage2D(texture, 0, 0, 0, int32_t(data.width), int32_t(data.height), gl::kBgra, gl::kUnsignedInt8888Rev, data.pixels.data());
    }

    // Textura v pameti GPU, ze ktere se jen vzorkuje (staticka nebo
    // streamovana): ma vsechny zmensene urovne, vyrobi je karta. Textura, do
    // ktere se i kresli, je RenderTargetGL.
    // Konstruktor hazi, kdyz na texturu nestaci pamet nebo je pro kartu moc
    // velka; nic po sobe nenecha. Data musi byt platna (isValid). Zbylou chybu
    // kontextu musi volajici vyzvednout predem (jako u MeshGL); api musi
    // texturu prezit.
    class TextureGL
    {
        const GLApi& api;

    public:

        uint32_t texture = 0;

        TextureGL(const GLApi& api, const Assets::TextureData& data) : api(api)
        {
            checkTextureSizeGL(api, data.width, data.height);

            api.CreateTextures(gl::kTexture2D, 1, &texture);
            api.TextureStorage2D(texture, int32_t(ripLevelCount(std::max(data.width, data.height))), gl::kRgba8, int32_t(data.width), int32_t(data.height));
            uploadPixelsGL(api, texture, data);
            api.GenerateTextureMipmap(texture);
            // opakovani a linearni zvetseni jsou vychozi
            api.TextureParameteri(texture, gl::kTextureMinFilter, int32_t(gl::kLinearMipmapLinear));
            api.TextureParameterf(texture, gl::kTextureMaxAnisotropy, 16.0f);   // vic, nez karta umi, si orizne ovladac

            if (const uint32_t error = api.takeError(); error != gl::kNoError)
            {
                api.DeleteTextures(1, &texture);
                fail(error == gl::kOutOfMemory ? "nestaci pamet, chyba" : "ovladac ji odmitl, chyba", data, error);
            }
        }

        ~TextureGL()
        {
            api.DeleteTextures(1, &texture);
        }

        TextureGL(const TextureGL&) = delete;
        TextureGL& operator=(const TextureGL&) = delete;

    private:

        [[noreturn]] static void fail(const char* reason, const Assets::TextureData& data, uint32_t number)
        {
            char text[128];
            std::snprintf(text, sizeof(text), "OpenGL: textura %u x %u nejde nahrat: %s %u",
                          static_cast<unsigned>(data.width), static_cast<unsigned>(data.height), reason, static_cast<unsigned>(number));
            throw std::runtime_error(text);
        }
    };

}
