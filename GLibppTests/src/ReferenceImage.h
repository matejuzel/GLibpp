#pragma once

// Referencni obrazky pro testy: ulozeni vykresleneho obrazu do PNG, nacteni
// ulozene reference a porovnani pixel po pixelu.
//
// K cemu referencni obrazek JE a k cemu NENI:
//   - je to hlidac ZMENY: kdyz se obraz sceny zmeni, test selze a clovek se
//     podiva na rozdil. Zachyti i to, na co zadna vypoctena kontrola nemyslela.
//   - neni to dukaz SPRAVNOSTI. Ulozeny obrazek jen rika "takhle to vypadalo,
//     kdyz to nekdo schvalil". Proto ma kazda scena v test_backend.cpp vedle
//     reference i kontroly spocitane z kontraktu (kde ma byt ktera plocha,
//     jakou ma mit barvu) - teprve ty rikaji, ze obraz je dobre.
//
// Reference lezi v GLibppTests/reference/<nazev>.png a jsou soucasti repa.
// Porovnava se PRESNE (barva kazdeho pixelu, bez alfy): DIB backend je
// deterministicky a sceny v testech se vyhybaji vsemu, co by zaviselo na
// stroji nebo verzi knihovny (sin/cos/tan z CRT) - viz test_backend.cpp.
//
// Kdyz porovnani selze, zapise se skutecny obraz a obraz rozdilu do
// work/test-obrazky/ (slozka je v .gitignore). Zmenena reference se prijima
// VEDOME: spustit testy s prepinacem --update-references, prohlednout si nove
// obrazky (git diff je ukaze) a commitnout je spolu se zmenou, ktera je
// zpusobila. Beh s prepinacem vzdy skonci chybou (i kdyz se zadny obrazek
// nezmenil - hlida to main.cpp), aby se nedal zamenit s uspesnym behem testu.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "ImageLoaderWin32.h" // GDI+ vcetne triku pro NOMINMAX; nacitani PNG

#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

#include "TestRunner.h"

namespace GLibppTests
{

    // Obraz jako pole 0x00RRGGBB, radky shora dolu. Alfa se zahazuje: DIB
    // framebuffer ji do okna neprenasi (GDI), takze neni soucasti obrazu.
    struct Image
    {
        uint32_t width = 0;
        uint32_t height = 0;
        std::vector<uint32_t> pixels;

        uint32_t at(int x, int y) const
        {
            return pixels[size_t(y) * width + size_t(x)];
        }

        bool sameSize(const Image& o) const
        {
            return width == o.width && height == o.height;
        }
    };

    inline constexpr uint32_t kRgbMask = 0x00FFFFFFu;

    namespace detail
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
        };

        inline std::string toUtf8(const std::filesystem::path& p)
        {
            const std::u8string s = p.u8string();
            return std::string(s.begin(), s.end());
        }

        // Koren repa = nejblizsi nadrazena slozka spustitelneho souboru, ve
        // ktere lezi GLibpp.sln. Nezavisi tedy na pracovnim adresari (testy se
        // poustene z korene repa, z Visual Studia i z mutace.ps1).
        inline std::filesystem::path repoRoot()
        {
            wchar_t buffer[MAX_PATH];
            const DWORD len = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
            if (len == 0 || len >= MAX_PATH)
            {
                throw std::runtime_error("nepodarilo se zjistit cestu k testovacimu programu");
            }

            std::filesystem::path dir = std::filesystem::path(buffer).parent_path();
            for (int i = 0; i < 6 && !dir.empty(); ++i)
            {
                if (std::filesystem::exists(dir / "GLibpp.sln"))
                {
                    return dir;
                }
                if (dir == dir.parent_path())
                {
                    break;
                }
                dir = dir.parent_path();
            }
            throw std::runtime_error("koren repa (GLibpp.sln) nenalezen nad testovacim programem");
        }

    }

    inline std::filesystem::path referenceDir()
    {
        return detail::repoRoot() / "GLibppTests" / "reference";
    }

    inline std::filesystem::path failureDir()
    {
        return detail::repoRoot() / "work" / "test-obrazky";
    }

    // Ulozi obraz jako PNG (bezztratove; alfa v souboru je vzdy 255 a pri
    // porovnani se nepouziva). Vraci false, kdyz to nejde.
    inline bool savePng(const std::filesystem::path& path, const Image& image)
    {
        if (image.width == 0 || image.height == 0
            || image.pixels.size() != size_t(image.width) * image.height)
        {
            return false;
        }

        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);

        detail::GdiplusSession session;

        // PixelFormat32bppRGB: nejvyssi bajt se ignoruje, do souboru jde jen RGB.
        // Bitmap si pamet nekopiruje - image musi prezit volani Save.
        Gdiplus::Bitmap bitmap(int(image.width), int(image.height), int(image.width * 4),
                               PixelFormat32bppRGB,
                               reinterpret_cast<BYTE*>(const_cast<uint32_t*>(image.pixels.data())));
        if (bitmap.GetLastStatus() != Gdiplus::Ok)
        {
            return false;
        }

        // CLSID vestaveneho PNG kodeku GDI+ (pevna hodnota od Windows XP)
        CLSID pngEncoder;
        if (FAILED(CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}", &pngEncoder)))
        {
            return false;
        }

        return bitmap.Save(path.c_str(), &pngEncoder, nullptr) == Gdiplus::Ok;
    }

    // Nacte PNG (enginovym loaderem, tedy stejnou cestou jako textury).
    // Vraci false, kdyz soubor nejde precist.
    inline bool loadPng(const std::filesystem::path& path, Image& out)
    {
        try
        {
            const GLibpp::Assets::TextureData data =
                GLibpp::Platform::ImageLoaderWin32::Load(detail::toUtf8(path));
            out.width = data.width;
            out.height = data.height;
            out.pixels.resize(data.pixels.size());
            for (size_t i = 0; i < data.pixels.size(); ++i)
            {
                out.pixels[i] = data.pixels[i] & kRgbMask;
            }
            return true;
        }
        catch (const std::exception&)
        {
            return false;
        }
    }

    struct ImageDiff
    {
        size_t differing = 0;   // pocet pixelu, ktere se lisi
        int maxChannelDelta = 0; // nejvetsi rozdil v jednom barevnem kanalu
    };

    // Porovnani dvou stejne velkych obrazu (RGB, presne).
    inline ImageDiff diffImages(const Image& a, const Image& b)
    {
        ImageDiff d;
        for (size_t i = 0; i < a.pixels.size(); ++i)
        {
            const uint32_t pa = a.pixels[i] & kRgbMask;
            const uint32_t pb = b.pixels[i] & kRgbMask;
            if (pa == pb)
            {
                continue;
            }
            ++d.differing;
            for (int shift = 0; shift <= 16; shift += 8)
            {
                const int ca = int((pa >> shift) & 0xFF);
                const int cb = int((pb >> shift) & 0xFF);
                const int delta = ca > cb ? ca - cb : cb - ca;
                if (delta > d.maxChannelDelta)
                {
                    d.maxChannelDelta = delta;
                }
            }
        }
        return d;
    }

    // Obraz rozdilu pro cloveka: shodne pixely ztlumene do sede, rozdilne
    // sytou fialovou (v testovacich scenach se jinde nevyskytuje).
    inline Image diffPicture(const Image& actual, const Image& reference)
    {
        Image out = actual;
        for (size_t i = 0; i < out.pixels.size(); ++i)
        {
            const uint32_t p = actual.pixels[i] & kRgbMask;
            if (p != (reference.pixels[i] & kRgbMask))
            {
                out.pixels[i] = 0x00FF00FFu;
                continue;
            }
            const uint32_t gray = (((p >> 16) & 0xFF) + ((p >> 8) & 0xFF) + (p & 0xFF)) / 12u;
            out.pixels[i] = (gray << 16) | (gray << 8) | gray;
        }
        return out;
    }

    // Jedna kontrola: obraz se shoduje s ulozenou referenci GLibppTests/reference/<name>.png.
    inline void checkReference(const std::string& name, const Image& actual)
    {
        try
        {
            const std::filesystem::path refPath = referenceDir() / (name + ".png");
            const std::string label = "referencni obrazek '" + name + "'";

            Image reference;
            const bool exists = std::filesystem::exists(refPath);
            const bool loaded = exists && loadPng(refPath, reference);

            const std::filesystem::path actualPath = failureDir() / (name + "-skutecny.png");
            const std::filesystem::path diffPath = failureDir() / (name + "-rozdil.png");

            if (loaded && reference.sameSize(actual) && diffImages(actual, reference).differing == 0)
            {
                // obrazky z drivejsiho selhani uz neplati - ve slozce maji
                // zustat jen ty, ktere popisuji soucasny stav
                std::error_code ec;
                std::filesystem::remove(actualPath, ec);
                std::filesystem::remove(diffPath, ec);
                check(true, label + ": obraz se shoduje");
                return;
            }

            if (g_updateReferences)
            {
                const bool saved = savePng(refPath, actual);
                if (saved)
                {
                    // obrazky ze selhani popisovaly rozdil proti stare referenci
                    std::error_code ec;
                    std::filesystem::remove(actualPath, ec);
                    std::filesystem::remove(diffPath, ec);
                }
                check(false, label + (saved ? ": ULOZEN NOVY do " : ": NEPODARILO SE ULOZIT do ")
                    + detail::toUtf8(refPath) + " - prohledni ho a spust testy znovu bez prepinace");
                return;
            }

            // selhani: skutecny obraz (a rozdil) pro cloveka do work/test-obrazky
            savePng(actualPath, actual);
            {
                std::error_code ec;
                std::filesystem::remove(diffPath, ec);   // rozdil z minula; novy vznikne jen pri stejnem rozmeru
            }

            std::string why;
            if (!exists)
            {
                why = "reference chybi";
            }
            else if (!loaded)
            {
                why = "referenci nejde nacist";
            }
            else if (!reference.sameSize(actual))
            {
                why = "jiny rozmer (" + std::to_string(actual.width) + "x" + std::to_string(actual.height)
                    + " proti " + std::to_string(reference.width) + "x" + std::to_string(reference.height) + ")";
            }
            else
            {
                const ImageDiff d = diffImages(actual, reference);
                savePng(diffPath, diffPicture(actual, reference));
                why = "lisi se " + std::to_string(d.differing) + " pixelu z "
                    + std::to_string(actual.pixels.size()) + ", nejvetsi rozdil v kanalu "
                    + std::to_string(d.maxChannelDelta);
            }

            check(false, label + ": " + why + "; skutecny obraz: " + detail::toUtf8(actualPath)
                + " (zamerna zmena se prijima prepinacem --update-references)");
        }
        catch (const std::exception& e)
        {
            check(false, "referencni obrazek '" + name + "': " + e.what());
        }
    }

}
