#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>

#pragma comment(lib, "opengl32.lib")

namespace GLibpp::Platform
{

    // Kontext OpenGL 4.6 (core) bez viditelneho okna - splnuje
    // Render::GLContext. Kresli se do textur; WGL ale kontext bez plochy
    // nejakeho okna nevytvori, proto ma vlastni, ktere se nikdy neukaze.
    //
    // Je to okno jen pro zpravy (HWND_MESSAGE): nedostava zpravy rozesilane
    // vsem oknum, takze vlakno, ktere zadne nevybira (render), nikoho nezdrzi.
    // S oknem aplikace nema nic spolecneho.
    //
    // Vznika, pouziva se i zanika na jednom vlakne; po vzniku je na nem aktivni.
    // Kdyz to nejde, konstruktor uklidi a vyhodi std::runtime_error, ktere volani
    // selhalo.
    class ContextWGL
    {
        HWND window = nullptr;
        HDC dc = nullptr;
        HGLRC context = nullptr;

    public:

        ContextWGL()
        {
            try
            {
                create();
            }
            catch (...)
            {
                release();
                throw;
            }
        }

        ~ContextWGL()
        {
            release();
        }

        ContextWGL(const ContextWGL&) = delete;
        ContextWGL& operator=(const ContextWGL&) = delete;

        // Adresa funkce OpenGL v aktivnim kontextu; nullptr = neni. Funkce verze
        // 1.1 zna jen opengl32.dll, ostatni jen ovladac (ten misto nullptr
        // nekdy vrati 1, 2, 3 nebo -1).
        static void* proc(const char* name) noexcept
        {
            const intptr_t address = reinterpret_cast<intptr_t>(wglGetProcAddress(name));
            if (address < -1 || address > 3)
            {
                return reinterpret_cast<void*>(address);
            }
            const HMODULE library = GetModuleHandleW(L"opengl32.dll");
            return library ? reinterpret_cast<void*>(GetProcAddress(library, name)) : nullptr;
        }

    private:

        void create()
        {
            // systemova trida: vlastni by se musela registrovat a rusit
            window = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 1, 1,
                HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
            if (!window)
            {
                fail("CreateWindowEx");
            }
            dc = GetDC(window);
            if (!dc)
            {
                fail("GetDC");
            }

            // Plocha okna se nepouziva, format proto jen musi umet OpenGL.
            PIXELFORMATDESCRIPTOR format{};
            format.nSize = sizeof(format);
            format.nVersion = 1;
            format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
            format.iPixelType = PFD_TYPE_RGBA;
            format.cColorBits = 32;
            const int index = ChoosePixelFormat(dc, &format);
            if (!index)
            {
                fail("ChoosePixelFormat");
            }
            if (!SetPixelFormat(dc, index, &format))
            {
                fail("SetPixelFormat");
            }

            // Kontext urcite verze umi vytvorit jen funkce, kterou ovladac
            // vyda az v aktivnim kontextu - proto napred obycejny.
            context = wglCreateContext(dc);
            if (!context)
            {
                fail("wglCreateContext");
            }
            if (!wglMakeCurrent(dc, context))
            {
                fail("wglMakeCurrent");
            }

            using CreateAttribs = HGLRC(WINAPI*)(HDC, HGLRC, const int*);
            const auto createAttribs = reinterpret_cast<CreateAttribs>(proc("wglCreateContextAttribsARB"));
            if (!createAttribs)
            {
                throw std::runtime_error("OpenGL 4.6 na tomto stroji nejde: ovladac grafiky ho nema "
                                         "(chybi wglCreateContextAttribsARB)");
            }

            // konstanty rozsireni WGL_ARB_create_context
            constexpr int kMajor = 0x2091;
            constexpr int kMinor = 0x2092;
            constexpr int kProfileMask = 0x9126;
            constexpr int kCoreProfile = 0x1;
            const int attributes[] = {
                kMajor, 4,
                kMinor, 6,
                kProfileMask, kCoreProfile,
                0,
            };
            const HGLRC modern = createAttribs(dc, nullptr, attributes);
            if (!modern)
            {
                fail("vytvoreni kontextu 4.6 (wglCreateContextAttribsARB)");
            }

            wglMakeCurrent(nullptr, nullptr);
            wglDeleteContext(context);
            context = modern;
            if (!wglMakeCurrent(dc, context))
            {
                fail("wglMakeCurrent (4.6)");
            }
        }

        void release() noexcept
        {
            if (context)
            {
                if (wglGetCurrentContext() == context)
                {
                    wglMakeCurrent(nullptr, nullptr);
                }
                wglDeleteContext(context);
            }
            if (dc)
            {
                ReleaseDC(window, dc);
            }
            if (window)
            {
                DestroyWindow(window);
            }
        }

        [[noreturn]] static void fail(const char* call)
        {
            const DWORD error = GetLastError();
            char text[160];
            std::snprintf(text, sizeof(text), "OpenGL: %s selhalo (chyba 0x%08lX)", call, error);
            throw std::runtime_error(text);
        }
    };

}
