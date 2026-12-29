#pragma once

#include "GLApi.h"
#include "RipMap.h"
#include "TextureData.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <stdexcept>

namespace GLibpp::Render {

    // Textura v pameti GPU, ze ktere se vzorkuje: ARGB pixely, opakovani v obou
    // osach. Staticka ma vsechny zmensene urovne (vyrobi je karta) a filtruje
    // se anizotropne; dynamicka jen uroven 0 (TextureData::dynamic).
    // Konstruktor hazi, kdyz na texturu nestaci pamet nebo je pro kartu moc
    // velka; nic po sobe nenecha. Data musi byt platna (isValid). Zbylou chybu
    // kontextu musi volajici vyzvednout predem (jako u MeshGL); api musi
    // texturu prezit.
    class TextureGL
    {
        const GLApi& api;

        static constexpr float kAnisotropy = 16.0f;   // tolik umi kazda karta s 4.6

    public:

        uint32_t texture = 0;

        TextureGL(const GLApi& api, const Assets::TextureData& data) : api(api)
        {
            int64_t maxSize = 0;
            api.GetInteger64v(gl::kMaxTextureSize, &maxSize);
            if (int64_t(std::max(data.width, data.height)) > maxSize) fail("karta tak velkou neumi, nejvetsi strana je", data, uint32_t(maxSize));

            const int32_t width = int32_t(data.width), height = int32_t(data.height);
            const int32_t levels = data.dynamic ? 1 : int32_t(ripLevelCount(std::max(data.width, data.height)));

            api.CreateTextures(gl::kTexture2D, 1, &texture);
            api.TextureStorage2D(texture, levels, gl::kRgba8, width, height);
            api.TextureSubImage2D(texture, 0, 0, 0, width, height, gl::kBgra, gl::kUnsignedInt8888Rev, data.pixels.data());
            if (levels > 1) api.GenerateTextureMipmap(texture);
            // opakovani a linearni zvetseni jsou vychozi
            api.TextureParameteri(texture, gl::kTextureMinFilter, int32_t(gl::kLinearMipmapLinear));
            api.TextureParameterf(texture, gl::kTextureMaxAnisotropy, kAnisotropy);

            if (const uint32_t error = api.takeError(); error != gl::kNoError) {
                api.DeleteTextures(1, &texture);
                fail(error == gl::kOutOfMemory ? "nestaci pamet, chyba" : "ovladac ji odmitl, chyba", data, error);
            }
        }

        ~TextureGL() { api.DeleteTextures(1, &texture); }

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
