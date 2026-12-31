#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace GLibpp::Render
{

    // Co backend OpenGL potrebuje od systemu: kontext (jadro 4.6), ktery je po
    // vzniku aktivni na vlakne, kde vznikl, a adresy funkci ovladace. Backend
    // tak nezna Windows; skutecny kontext je Platform::ContextWGL.
    //
    // Konstruktor vyhodi std::runtime_error, kdyz stroj OpenGL 4.6 neumi.
    // Zanika na temze vlakne. Backend pocita s tim, ze je na vlakne jediny:
    // samo ho pred volanimi neaktivuje. proc: adresa funkce, nullptr = ovladac ji nema.
    template <typename T>
    concept GLContext = std::default_initializable<T> && !std::copyable<T>
        && requires(const char* name)
    {
        { T::proc(name) } noexcept -> std::same_as<void*>;
    };

    // Konstanty OpenGL, ktere backend pouziva (hodnoty podle specifikace).
    // Vlastni misto <GL/gl.h>: ten je jen pro OpenGL 1.1 a potrebuje <windows.h>.
    namespace gl
    {
        inline constexpr uint32_t kNoError = 0;
        inline constexpr uint32_t kOutOfMemory = 0x0505;
        inline constexpr uint32_t kContextLost = 0x0507;
        inline constexpr uint32_t kNone = 0;
        inline constexpr uint32_t kLines = 0x0001;
        inline constexpr uint32_t kTriangles = 0x0004;
        inline constexpr uint32_t kLess = 0x0201;
        inline constexpr uint32_t kLessOrEqual = 0x0203;
        inline constexpr uint32_t kZero = 0;
        inline constexpr uint32_t kOne = 1;
        inline constexpr uint32_t kSourceAlpha = 0x0302;
        inline constexpr uint32_t kOneMinusSourceAlpha = 0x0303;
        inline constexpr uint32_t kFrontAndBack = 0x0408;
        inline constexpr uint32_t kDynamicStorageBit = 0x0100;
        inline constexpr uint32_t kBufferUpdateBarrierBit = 0x0200;
        inline constexpr uint32_t kDepthTest = 0x0B71;
        inline constexpr uint32_t kDither = 0x0BD0;
        inline constexpr uint32_t kBlend = 0x0BE2;
        inline constexpr uint32_t kCullFace = 0x0B44;
        inline constexpr uint32_t kScissorTest = 0x0C11;
        inline constexpr uint32_t kMaxTextureSize = 0x0D33;
        inline constexpr uint32_t kTexture2D = 0x0DE1;
        inline constexpr uint32_t kTexture2DMultisample = 0x9100;
        inline constexpr uint32_t kMaxColorTextureSamples = 0x910E;
        inline constexpr uint32_t kMaxDepthTextureSamples = 0x910F;
        inline constexpr uint32_t kTextureSamples = 0x9106;
        inline constexpr uint32_t kNearest = 0x2600;
        inline constexpr uint32_t kColorBufferBit = 0x4000;
        inline constexpr uint32_t kDepthBufferBit = 0x0100;
        inline constexpr uint32_t kUnsignedInt8888Rev = 0x8367;
        inline constexpr uint32_t kFloat = 0x1406;
        inline constexpr uint32_t kColor = 0x1800;
        inline constexpr uint32_t kDepth = 0x1801;
        inline constexpr uint32_t kDepthComponent = 0x1902;
        inline constexpr uint32_t kLine = 0x1B01;
        inline constexpr uint32_t kFill = 0x1B02;
        inline constexpr uint32_t kRenderer = 0x1F01;
        inline constexpr uint32_t kVersion = 0x1F02;
        inline constexpr uint32_t kLinear = 0x2601;
        inline constexpr uint32_t kLinearMipmapLinear = 0x2703;
        inline constexpr uint32_t kTextureMinFilter = 0x2801;
        inline constexpr uint32_t kTextureMaxAnisotropy = 0x84FE;
        inline constexpr uint32_t kRgba8 = 0x8058;
        inline constexpr uint32_t kBgra = 0x80E1;
        inline constexpr uint32_t kDepthComponent32F = 0x8CAC;
        inline constexpr uint32_t kReadFramebuffer = 0x8CA8;
        inline constexpr uint32_t kFramebuffer = 0x8D40;
        inline constexpr uint32_t kFragmentShader = 0x8B30;
        inline constexpr uint32_t kVertexShader = 0x8B31;
        inline constexpr uint32_t kComputeShader = 0x91B9;
        inline constexpr uint32_t kCompileStatus = 0x8B81;
        inline constexpr uint32_t kLinkStatus = 0x8B82;
        inline constexpr uint32_t kUpperLeft = 0x8CA2;
        inline constexpr uint32_t kDrawFramebuffer = 0x8CA9;
        inline constexpr uint32_t kShaderStorageBuffer = 0x90D2;
        inline constexpr uint32_t kMaxVertexShaderStorageBlocks = 0x90D6;
        inline constexpr uint32_t kMaxShaderStorageBlockSize = 0x90DE;
        inline constexpr uint32_t kNegativeOneToOne = 0x935E;
        inline constexpr uint32_t kFramebufferComplete = 0x8CD5;
        inline constexpr uint32_t kColorAttachment0 = 0x8CE0;
        inline constexpr uint32_t kDepthAttachment = 0x8D00;
    }

    // Tabulka funkci OpenGL, ktere backend vola - jmena bez predpony gl. Plati
    // jen s kontextem, ze ktereho se nacetla, a jen na jeho vlakne.
    // (Na x64 je jedina volaci konvence, APIENTRY tedy netreba.)
    struct GLApi
    {

        uint32_t (*GetError)() = nullptr;
        const unsigned char* (*GetString)(uint32_t name) = nullptr;
        void (*Disable)(uint32_t cap) = nullptr;

        void (*CreateTextures)(uint32_t target, int32_t n, uint32_t* textures) = nullptr;
        void (*TextureStorage2D)(uint32_t texture, int32_t levels, uint32_t format, int32_t width, int32_t height) = nullptr;
        void (*TextureStorage2DMultisample)(uint32_t texture, int32_t samples, uint32_t format, int32_t width, int32_t height, unsigned char fixedLocations) = nullptr;
        void (*GetTextureLevelParameteriv)(uint32_t texture, int32_t level, uint32_t name, int32_t* value) = nullptr;
        void (*TextureSubImage2D)(uint32_t texture, int32_t level, int32_t x, int32_t y, int32_t width, int32_t height,
                                  uint32_t format, uint32_t type, const void* pixels) = nullptr;
        void (*GenerateTextureMipmap)(uint32_t texture) = nullptr;
        void (*TextureParameteri)(uint32_t texture, uint32_t name, int32_t value) = nullptr;
        void (*TextureParameterf)(uint32_t texture, uint32_t name, float value) = nullptr;
        void (*BindTextureUnit)(uint32_t unit, uint32_t texture) = nullptr;
        void (*TextureBarrier)() = nullptr;
        void (*ClearTexSubImage)(uint32_t texture, int32_t level, int32_t x, int32_t y, int32_t z,
                                 int32_t width, int32_t height, int32_t depth,
                                 uint32_t format, uint32_t type, const void* data) = nullptr;
        void (*CopyImageSubData)(uint32_t source, uint32_t sourceTarget, int32_t sourceLevel, int32_t sourceX, int32_t sourceY, int32_t sourceZ,
                                 uint32_t destination, uint32_t destinationTarget, int32_t destinationLevel, int32_t destinationX, int32_t destinationY, int32_t destinationZ,
                                 int32_t width, int32_t height, int32_t depth) = nullptr;
        void (*DeleteTextures)(int32_t n, const uint32_t* textures) = nullptr;

        void (*CreateFramebuffers)(int32_t n, uint32_t* framebuffers) = nullptr;
        void (*NamedFramebufferTexture)(uint32_t framebuffer, uint32_t attachment, uint32_t texture, int32_t level) = nullptr;
        void (*NamedFramebufferDrawBuffer)(uint32_t framebuffer, uint32_t buffer) = nullptr;
        void (*NamedFramebufferReadBuffer)(uint32_t framebuffer, uint32_t buffer) = nullptr;
        uint32_t (*CheckNamedFramebufferStatus)(uint32_t framebuffer, uint32_t target) = nullptr;
        void (*ClearNamedFramebufferfv)(uint32_t framebuffer, uint32_t buffer, int32_t drawBuffer, const float* value) = nullptr;
        void (*BlitNamedFramebuffer)(uint32_t from, uint32_t to, int32_t fromX0, int32_t fromY0, int32_t fromX1, int32_t fromY1,
                                     int32_t toX0, int32_t toY0, int32_t toX1, int32_t toY1, uint32_t mask, uint32_t filter) = nullptr;
        void (*DeleteFramebuffers)(int32_t n, const uint32_t* framebuffers) = nullptr;
        void (*BindFramebuffer)(uint32_t target, uint32_t framebuffer) = nullptr;
        void (*ReadnPixels)(int32_t x, int32_t y, int32_t width, int32_t height,
                            uint32_t format, uint32_t type, int32_t size, void* data) = nullptr;

        void (*Enable)(uint32_t cap) = nullptr;
        void (*GetInteger64v)(uint32_t name, int64_t* value) = nullptr;
        void (*ClipControl)(uint32_t origin, uint32_t depth) = nullptr;
        void (*DepthFunc)(uint32_t func) = nullptr;
        void (*DepthMask)(unsigned char write) = nullptr;
        void (*BlendFuncSeparate)(uint32_t source, uint32_t destination, uint32_t sourceAlpha, uint32_t destinationAlpha) = nullptr;
        void (*Viewport)(int32_t x, int32_t y, int32_t width, int32_t height) = nullptr;
        void (*Scissor)(int32_t x, int32_t y, int32_t width, int32_t height) = nullptr;
        void (*PolygonMode)(uint32_t face, uint32_t mode) = nullptr;
        void (*DrawArrays)(uint32_t mode, int32_t first, int32_t count) = nullptr;
        void (*DrawArraysInstanced)(uint32_t mode, int32_t first, int32_t count, int32_t instances) = nullptr;
        void (*CreateBuffers)(int32_t n, uint32_t* buffers) = nullptr;
        void (*NamedBufferStorage)(uint32_t buffer, int64_t size, const void* data, uint32_t flags) = nullptr;
        void (*NamedBufferSubData)(uint32_t buffer, int64_t offset, int64_t size, const void* data) = nullptr;
        void (*GetNamedBufferSubData)(uint32_t buffer, int64_t offset, int64_t size, void* data) = nullptr;
        void (*DispatchCompute)(uint32_t groupsX, uint32_t groupsY, uint32_t groupsZ) = nullptr;
        void (*Barrier)(uint32_t bits) = nullptr;   // glMemoryBarrier; plne jmeno je makro ve <windows.h>
        void (*BindBufferBase)(uint32_t target, uint32_t index, uint32_t buffer) = nullptr;
        void (*DeleteBuffers)(int32_t n, const uint32_t* buffers) = nullptr;
        void (*CreateVertexArrays)(int32_t n, uint32_t* arrays) = nullptr;
        void (*BindVertexArray)(uint32_t array) = nullptr;
        void (*DeleteVertexArrays)(int32_t n, const uint32_t* arrays) = nullptr;
        uint32_t (*CreateShader)(uint32_t kind) = nullptr;
        void (*ShaderSource)(uint32_t shader, int32_t count, const char* const* text, const int32_t* length) = nullptr;
        void (*CompileShader)(uint32_t shader) = nullptr;
        void (*GetShaderiv)(uint32_t shader, uint32_t name, int32_t* value) = nullptr;
        void (*GetShaderInfoLog)(uint32_t shader, int32_t size, int32_t* length, char* text) = nullptr;
        void (*DeleteShader)(uint32_t shader) = nullptr;
        uint32_t (*CreateProgram)() = nullptr;
        void (*AttachShader)(uint32_t program, uint32_t shader) = nullptr;
        void (*LinkProgram)(uint32_t program) = nullptr;
        void (*GetProgramiv)(uint32_t program, uint32_t name, int32_t* value) = nullptr;
        void (*GetProgramInfoLog)(uint32_t program, int32_t size, int32_t* length, char* text) = nullptr;
        void (*UseProgram)(uint32_t program) = nullptr;
        void (*ProgramUniform4fv)(uint32_t program, int32_t location, int32_t count, const float* value) = nullptr;
        void (*DeleteProgram)(uint32_t program) = nullptr;

        // Nacte celou tabulku; chybejici funkce = std::runtime_error s jejim jmenem.
        template <typename Proc>
            requires std::is_invocable_r_v<void*, Proc, const char*>
        static GLApi load(Proc&& proc)
        {
            GLApi api;
            const auto get = [&proc]<typename F>(F& function, const char* name)
            {
                function = reinterpret_cast<F>(proc(name));
                if (!function)
                {
                    throw std::runtime_error(std::string("OpenGL: ovladac nema funkci ") + name);
                }
            };
            get(api.GetError, "glGetError");
            get(api.GetString, "glGetString");
            get(api.Disable, "glDisable");
            get(api.CreateTextures, "glCreateTextures");
            get(api.TextureStorage2D, "glTextureStorage2D");
            get(api.TextureStorage2DMultisample, "glTextureStorage2DMultisample");
            get(api.GetTextureLevelParameteriv, "glGetTextureLevelParameteriv");
            get(api.TextureSubImage2D, "glTextureSubImage2D");
            get(api.GenerateTextureMipmap, "glGenerateTextureMipmap");
            get(api.TextureParameteri, "glTextureParameteri");
            get(api.TextureParameterf, "glTextureParameterf");
            get(api.BindTextureUnit, "glBindTextureUnit");
            get(api.TextureBarrier, "glTextureBarrier");
            get(api.ClearTexSubImage, "glClearTexSubImage");
            get(api.CopyImageSubData, "glCopyImageSubData");
            get(api.DeleteTextures, "glDeleteTextures");
            get(api.CreateFramebuffers, "glCreateFramebuffers");
            get(api.NamedFramebufferTexture, "glNamedFramebufferTexture");
            get(api.NamedFramebufferDrawBuffer, "glNamedFramebufferDrawBuffer");
            get(api.NamedFramebufferReadBuffer, "glNamedFramebufferReadBuffer");
            get(api.CheckNamedFramebufferStatus, "glCheckNamedFramebufferStatus");
            get(api.ClearNamedFramebufferfv, "glClearNamedFramebufferfv");
            get(api.BlitNamedFramebuffer, "glBlitNamedFramebuffer");
            get(api.DeleteFramebuffers, "glDeleteFramebuffers");
            get(api.BindFramebuffer, "glBindFramebuffer");
            get(api.ReadnPixels, "glReadnPixels");
            get(api.Enable, "glEnable");
            get(api.GetInteger64v, "glGetInteger64v");
            get(api.ClipControl, "glClipControl");
            get(api.DepthFunc, "glDepthFunc");
            get(api.DepthMask, "glDepthMask");
            get(api.BlendFuncSeparate, "glBlendFuncSeparate");
            get(api.Viewport, "glViewport");
            get(api.Scissor, "glScissor");
            get(api.PolygonMode, "glPolygonMode");
            get(api.DrawArrays, "glDrawArrays");
            get(api.DrawArraysInstanced, "glDrawArraysInstanced");
            get(api.CreateBuffers, "glCreateBuffers");
            get(api.NamedBufferStorage, "glNamedBufferStorage");
            get(api.NamedBufferSubData, "glNamedBufferSubData");
            get(api.GetNamedBufferSubData, "glGetNamedBufferSubData");
            get(api.DispatchCompute, "glDispatchCompute");
            get(api.Barrier, "glMemoryBarrier");
            get(api.BindBufferBase, "glBindBufferBase");
            get(api.DeleteBuffers, "glDeleteBuffers");
            get(api.CreateVertexArrays, "glCreateVertexArrays");
            get(api.BindVertexArray, "glBindVertexArray");
            get(api.DeleteVertexArrays, "glDeleteVertexArrays");
            get(api.CreateShader, "glCreateShader");
            get(api.ShaderSource, "glShaderSource");
            get(api.CompileShader, "glCompileShader");
            get(api.GetShaderiv, "glGetShaderiv");
            get(api.GetShaderInfoLog, "glGetShaderInfoLog");
            get(api.DeleteShader, "glDeleteShader");
            get(api.CreateProgram, "glCreateProgram");
            get(api.AttachShader, "glAttachShader");
            get(api.LinkProgram, "glLinkProgram");
            get(api.GetProgramiv, "glGetProgramiv");
            get(api.GetProgramInfoLog, "glGetProgramInfoLog");
            get(api.UseProgram, "glUseProgram");
            get(api.ProgramUniform4fv, "glProgramUniform4fv");
            get(api.DeleteProgram, "glDeleteProgram");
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
