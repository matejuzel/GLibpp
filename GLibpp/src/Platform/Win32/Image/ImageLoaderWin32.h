#pragma once

#include "TextureData.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

// gdiplus.h pouziva min/max bez kvalifikace - s NOMINMAX (testy) by se
// nerozbalila makra, proto se mu dodaji std varianty
#include <algorithm>
namespace Gdiplus
{
    using std::min;
    using std::max;
}
#include <objidl.h>
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")

#include <stdexcept>
#include <string>

namespace GLibpp::Platform
{

    // Nacteni obrazku ze souboru do kanonickych ARGB dat pres GDI+.
    // GDI+ je soucast Windows (zadna externi zavislost - stejna filozofie jako
    // DIB/DWM) a dekoduje JPEG, PNG, BMP i GIF. Kazde volani si GDI+ spusti
    // a zase ukonci (cena se nemerila; vola se jen pri nacitani, nikdy ze
    // snimku).
    struct ImageLoaderWin32
    {

        // Nacte obrazek do TextureData (ARGB 0xAARRGGBB, radky shora dolu,
        // dynamic = false); vysledek splnuje TextureData::isValid. Cesta je v
        // UTF-8. Pruhlednost zustane v alfe (u formatu bez ni 0xFF); u GIF se
        // bere prvni snimek.
        // Volaji ho hra v Game::setup (vlakno logiky) i pracovni vlakno
        // streamovanych textur za behu (Host.h, TextureStreaming) - smi se
        // volat z libovolneho vlakna. Soubezna volani se nezkousela: kazde
        // volani spousti a ukoncuje GDI+, jehoz stav je pro proces spolecny
        // (dnes soubezne nevola nikdo - setup skonci driv, nez hra muze o
        // streaming pozadat, a pracovni vlakno je jedno).
        // Selhani (soubor chybi, neni obrazek, nulovy rozmer, GDI+ se
        // nespusti): std::runtime_error s cestou. Pri setup je to chyba
        // prostredi pri startu; streaming ji chyta a hlasi jako selhani za
        // behu (misto zustane na nahradni texture).
        static Assets::TextureData Load(const std::string& path)
        {
            struct GdiplusSession
            {
                ULONG_PTR token = 0;
                GdiplusSession()
                {
                    Gdiplus::GdiplusStartupInput input;
                    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok)
                    {
                        throw std::runtime_error("GdiplusStartup selhal");
                    }
                }

                ~GdiplusSession()
                {
                    Gdiplus::GdiplusShutdown(token);
                }
            } session;

            Gdiplus::Bitmap bitmap(toWide(path).c_str());
            if (bitmap.GetLastStatus() != Gdiplus::Ok)
            {
                throw std::runtime_error("Nepodarilo se nacist texturu: " + path);
            }

            Assets::TextureData tex;
            tex.width = bitmap.GetWidth();
            tex.height = bitmap.GetHeight();
            if (tex.width == 0 || tex.height == 0)
            {
                throw std::runtime_error("Textura ma nulovy rozmer: " + path);
            }

            tex.pixels.resize(size_t(tex.width) * tex.height);

            // LockBits s UserInputBuf prekonvertuje pixely primo do naseho bufferu;
            // PixelFormat32bppARGB = 0xAARRGGBB v little-endian DWORDu - presne
            // layout Color::toRGBA() i DIB framebufferu
            Gdiplus::Rect rect(0, 0, int(tex.width), int(tex.height));
            Gdiplus::BitmapData data{};
            data.Width = tex.width;
            data.Height = tex.height;
            data.Stride = int(tex.width * 4);
            data.PixelFormat = PixelFormat32bppARGB;
            data.Scan0 = tex.pixels.data();

            if (bitmap.LockBits(&rect,
                    Gdiplus::ImageLockModeRead | Gdiplus::ImageLockModeUserInputBuf,
                    PixelFormat32bppARGB, &data) != Gdiplus::Ok)
            {
                throw std::runtime_error("Nepodarilo se precist pixely textury: " + path);
            }

            bitmap.UnlockBits(&data);

            return tex;
        }

    private:

        static std::wstring toWide(const std::string& utf8)
        {
            if (utf8.empty())
            {
                return {};
            }
            const int length = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), int(utf8.size()), nullptr, 0);
            std::wstring wide(size_t(length), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), int(utf8.size()), wide.data(), length);
            return wide;
        }
    };

}
