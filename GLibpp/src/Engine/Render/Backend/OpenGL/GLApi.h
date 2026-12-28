#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace GLibpp::Render {

    // Co backend OpenGL potrebuje od systemu: kontext (jadro 4.6), ktery je po
    // vzniku aktivni na vlakne, kde vznikl, a adresy funkci ovladace. Backend
    // tak nezna Windows; skutecny kontext je Platform::ContextWGL.
    //
    // Konstruktor vyhodi std::runtime_error, kdyz stroj OpenGL 4.6 neumi.
    // Zanika na temze vlakne. Zarizeni pocita s tim, ze je na vlakne jediny:
    // samo ho pred volanimi neaktivuje. proc: adresa funkce, nullptr = ovladac ji nema.
    template <typename T>
    concept GLContext = std::default_initializable<T> && !std::copyable<T>
        && requires(const char* name)
    {
        { T::proc(name) } noexcept -> std::same_as<void*>;
    };

    // Konstanty OpenGL, ktere backend pouziva (hodnoty podle specifikace).
    // Vlastni misto <GL/gl.h>: ten je jen pro OpenGL 1.1 a potrebuje <windows.h>.
    namespace gl {
        inline constexpr uint32_t kNoError = 0;
        inline constexpr uint32_t kOutOfMemory = 0x0505;
        inline constexpr uint32_t kContextLost = 0x0507;
        inline constexpr uint32_t kNone = 0;
        inline constexpr uint32_t kDither = 0x0BD0;
        inline constexpr uint32_t kTexture2D = 0x0DE1;
        inline constexpr uint32_t kUnsignedInt8888Rev = 0x8367;
        inline constexpr uint32_t kFloat = 0x1406;
        inline constexpr uint32_t kColor = 0x1800;
        inline constexpr uint32_t kDepth = 0x1801;
        inline constexpr uint32_t kDepthComponent = 0x1902;
        inline constexpr uint32_t kRenderer = 0x1F01;
        inline constexpr uint32_t kVersion = 0x1F02;
        inline constexpr uint32_t kRgba8 = 0x8058;
        inline constexpr uint32_t kBgra = 0x80E1;
        inline constexpr uint32_t kDepthComponent32F = 0x8CAC;
        inline constexpr uint32_t kReadFramebuffer = 0x8CA8;
        inline constexpr uint32_t kFramebuffer = 0x8D40;
        inline constexpr uint32_t kFramebufferComplete = 0x8CD5;
        inline constexpr uint32_t kColorAttachment0 = 0x8CE0;
        inline constexpr uint32_t kDepthAttachment = 0x8D00;
    }

    // Tabulka funkci OpenGL, ktere backend vola - jmena bez predpony gl. Plati
    // jen s kontextem, ze ktereho se nacetla, a jen na jeho vlakne.
    // (Na x64 je jedina volaci konvence, APIENTRY tedy netreba.)
    struct GLApi {

        uint32_t (*GetError)() = nullptr;
        const unsigned char* (*GetString)(uint32_t name) = nullptr;
        void (*Disable)(uint32_t cap) = nullptr;

        void (*CreateTextures)(uint32_t target, int32_t n, uint32_t* textures) = nullptr;
        void (*TextureStorage2D)(uint32_t texture, int32_t levels, uint32_t format, int32_t width, int32_t height) = nullptr;
        void (*DeleteTextures)(int32_t n, const uint32_t* textures) = nullptr;

        void (*CreateFramebuffers)(int32_t n, uint32_t* framebuffers) = nullptr;
        void (*NamedFramebufferTexture)(uint32_t framebuffer, uint32_t attachment, uint32_t texture, int32_t level) = nullptr;
        void (*NamedFramebufferDrawBuffer)(uint32_t framebuffer, uint32_t buffer) = nullptr;
        void (*NamedFramebufferReadBuffer)(uint32_t framebuffer, uint32_t buffer) = nullptr;
        uint32_t (*CheckNamedFramebufferStatus)(uint32_t framebuffer, uint32_t target) = nullptr;
        void (*ClearNamedFramebufferfv)(uint32_t framebuffer, uint32_t buffer, int32_t drawBuffer, const float* value) = nullptr;
        void (*DeleteFramebuffers)(int32_t n, const uint32_t* framebuffers) = nullptr;
        void (*BindFramebuffer)(uint32_t target, uint32_t framebuffer) = nullptr;
        void (*ReadnPixels)(int32_t x, int32_t y, int32_t width, int32_t height,
                            uint32_t format, uint32_t type, int32_t size, void* data) = nullptr;

        // Nacte celou tabulku; chybejici funkce = std::runtime_error s jejim jmenem.
        template <typename Proc>
            requires std::is_invocable_r_v<void*, Proc, const char*>
        static GLApi load(Proc&& proc)
        {
            GLApi api;
            const auto get = [&proc]<typename F>(F& function, const char* name) {
                function = reinterpret_cast<F>(proc(name));
                if (!function) throw std::runtime_error(std::string("OpenGL: ovladac nema funkci ") + name);
            };
            get(api.GetError, "glGetError");
            get(api.GetString, "glGetString");
            get(api.Disable, "glDisable");
            get(api.CreateTextures, "glCreateTextures");
            get(api.TextureStorage2D, "glTextureStorage2D");
            get(api.DeleteTextures, "glDeleteTextures");
            get(api.CreateFramebuffers, "glCreateFramebuffers");
            get(api.NamedFramebufferTexture, "glNamedFramebufferTexture");
            get(api.NamedFramebufferDrawBuffer, "glNamedFramebufferDrawBuffer");
            get(api.NamedFramebufferReadBuffer, "glNamedFramebufferReadBuffer");
            get(api.CheckNamedFramebufferStatus, "glCheckNamedFramebufferStatus");
            get(api.ClearNamedFramebufferfv, "glClearNamedFramebufferfv");
            get(api.DeleteFramebuffers, "glDeleteFramebuffers");
            get(api.BindFramebuffer, "glBindFramebuffer");
            get(api.ReadnPixels, "glReadnPixels");
            return api;
        }

        // Vyzvedne prvni chybu od minula a zbyle zahodi; kNoError = zadna.
        // Pocet cteni je omezeny: ztraceny kontext muze hlasit chybu porad.
        uint32_t takeError() const noexcept
        {
            const uint32_t first = GetError();
            for (int i = 0; i < 16 && first != gl::kNoError && GetError() != gl::kNoError; ++i) {}
            return first;
        }
    };

}
