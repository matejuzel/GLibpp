#pragma once

#include "Font.h"
#include "Utf8.h"
#include "Utf8Path.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#pragma comment(lib, "gdi32.lib")

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace GLibpp::Platform
{

    // Vykresli pismo nainstalovane v systemu do obrazku (GDI, vyhlazeni v
    // odstinech). Vola se jen pri nacitani (Game::setup), z libovolneho vlakna.
    struct FontRasterizerWin32
    {
        // Znaky z rozsahu (Font.h) a request.extraCharacters, ktere pismo ma.
        // Pismo, ktere v systemu neni, nulova nebo prilis velka vyska a selhani
        // GDI: std::runtime_error se jmenem pisma. Nahradni pismo, ktere by GDI
        // podstrcilo, se nepouzije.
        static Assets::FontData Load(const Assets::FontRequest& request)
        {
            if (request.pixelHeight < kSmallestHeight || request.pixelHeight > kLargestHeight)
            {
                fail(request, "vyska musi byt 4 az 256 pixelu");
            }

            const Session session(request);
            TEXTMETRICW metrics{};
            if (!GetTextMetricsW(session.dc, &metrics))
            {
                fail(request, "GDI neda jeho miry");
            }

            std::vector<GlyphImage> images;
            for (const wchar_t character : wantedCharacters(request))
            {
                if (hasGlyph(session.dc, character))
                {
                    images.push_back(glyphImage(session.dc, character, metrics.tmAscent, request));
                }
            }

            Assets::FontData font;
            font.lineHeight = float(metrics.tmHeight + metrics.tmExternalLeading);
            pack(images, font);
            return font;
        }

    private:

        static constexpr uint32_t kSmallestHeight = 4;
        static constexpr uint32_t kLargestHeight = 256;
        static constexpr uint32_t kGap = 1;   // mezera v obrazku, at se sousedni znaky pri zvetseni nemichaji

        struct GlyphImage
        {
            Assets::Glyph glyph;
            uint32_t width = 0;
            uint32_t height = 0;
            std::vector<uint8_t> coverage;   // 0..255, width * height
        };

        [[noreturn]] static void fail(const Assets::FontRequest& request, const char* reason)
        {
            throw std::runtime_error("pismo '" + request.family + "', " + std::to_string(request.pixelHeight) + " px: " + reason);
        }

        struct Session
        {
            HDC dc = nullptr;
            HFONT font = nullptr;
            HGDIOBJ before = nullptr;

            explicit Session(const Assets::FontRequest& request)
            {
                const std::wstring family = Core::pathFromUtf8(request.family).native();
                dc = CreateCompatibleDC(nullptr);
                font = CreateFontW(-int(request.pixelHeight), 0, 0, 0, request.bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE,
                                   DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                                   DEFAULT_PITCH | FF_DONTCARE, family.c_str());
                if (!dc || !font)
                {
                    release();
                    fail(request, "GDI ho nevytvori");
                }
                before = SelectObject(dc, font);

                wchar_t selected[LF_FACESIZE] = {};
                GetTextFaceW(dc, LF_FACESIZE, selected);
                if (CompareStringOrdinal(selected, -1, family.c_str(), -1, TRUE) != CSTR_EQUAL)
                {
                    release();
                    fail(request, "v systemu neni");
                }
            }

            ~Session()
            {
                release();
            }

            Session(const Session&) = delete;
            Session& operator=(const Session&) = delete;

            void release() noexcept
            {
                if (before)
                {
                    SelectObject(dc, before);
                }
                if (font)
                {
                    DeleteObject(font);
                }
                if (dc)
                {
                    DeleteDC(dc);
                }
                before = nullptr;
                font = nullptr;
                dc = nullptr;
            }
        };

        // vzestupne a bez opakovani, jak to chce FontData
        static std::vector<wchar_t> wantedCharacters(const Assets::FontRequest& request)
        {
            std::vector<wchar_t> characters;
            const auto addRange = [&characters](wchar_t first, wchar_t last)
            {
                for (uint32_t code = first; code <= last; ++code)
                {
                    characters.push_back(wchar_t(code));
                }
            };
            addRange(0x20, 0x7E);     // ASCII
            addRange(0xA0, 0x17F);    // zapadni a stredni Evropa
            for (const wchar_t typography : { L'\u2013', L'\u2014', L'\u2018', L'\u2019', L'\u201A', L'\u201C', L'\u201D', L'\u201E',
                                              L'\u2022', L'\u2026', L'\u20AC' })
            {
                characters.push_back(typography);
            }
            size_t position = 0;
            while (position < request.extraCharacters.size())
            {
                const char32_t character = Core::nextCharacter(request.extraCharacters, position);
                if (character >= 0x20 && character <= 0xFFFF)
                {
                    characters.push_back(wchar_t(character));
                }
            }
            std::sort(characters.begin(), characters.end());
            characters.erase(std::unique(characters.begin(), characters.end()), characters.end());
            return characters;
        }

        static bool hasGlyph(HDC dc, wchar_t character)
        {
            WORD index = 0xFFFF;
            const DWORD converted = GetGlyphIndicesW(dc, &character, 1, &index, GGI_MARK_NONEXISTING_GLYPHS);
            return converted == 1 && index != 0xFFFF;
        }

        static GlyphImage glyphImage(HDC dc, wchar_t character, LONG ascent, const Assets::FontRequest& request)
        {
            const FIXED one{ 0, 1 };
            const FIXED zero{ 0, 0 };
            const MAT2 identity{ one, zero, zero, one };
            GLYPHMETRICS metrics{};
            const DWORD bytes = GetGlyphOutlineW(dc, character, GGO_GRAY8_BITMAP, &metrics, 0, nullptr, &identity);
            if (bytes == GDI_ERROR)
            {
                fail(request, "znak nejde vykreslit (jen TrueType a OpenType)");
            }

            GlyphImage image;
            image.glyph.character = character;
            image.glyph.advance = float(metrics.gmCellIncX);
            if (bytes == 0)
            {
                return image;   // mezera
            }

            std::vector<uint8_t> rows(bytes);
            if (GetGlyphOutlineW(dc, character, GGO_GRAY8_BITMAP, &metrics, bytes, rows.data(), &identity) == GDI_ERROR)
            {
                fail(request, "znak nejde vykreslit");
            }
            image.width = metrics.gmBlackBoxX;
            image.height = metrics.gmBlackBoxY;
            image.glyph.left = float(metrics.gmptGlyphOrigin.x);
            image.glyph.top = float(ascent - metrics.gmptGlyphOrigin.y);
            image.glyph.width = float(image.width);
            image.glyph.height = float(image.height);
            image.coverage.resize(size_t(image.width) * image.height);
            const size_t rowBytes = bytes / image.height;   // radky jsou zarovnane na 4 bajty
            for (uint32_t y = 0; y < image.height; ++y)
            {
                for (uint32_t x = 0; x < image.width; ++x)
                {
                    const uint32_t level = rows[y * rowBytes + x];   // 0..64
                    image.coverage[size_t(y) * image.width + x] = uint8_t(level * 255 / 64);
                }
            }
            return image;
        }

        // Slozi znaky do radku jednoho obrazku a doplni jejich UV.
        static void pack(const std::vector<GlyphImage>& images, Assets::FontData& font)
        {
            uint64_t area = 0;
            uint32_t widest = 1;
            for (const GlyphImage& image : images)
            {
                area += uint64_t(image.width + kGap) * (image.height + kGap);
                widest = (std::max)(widest, image.width);
            }
            uint32_t width = 64;
            while (uint64_t(width) * width < area || width < widest + 2 * kGap)
            {
                width *= 2;
            }

            struct Place
            {
                uint32_t x = 0;
                uint32_t y = 0;
            };
            std::vector<Place> places;
            uint32_t x = kGap;
            uint32_t y = kGap;
            uint32_t rowHeight = 0;
            for (const GlyphImage& image : images)
            {
                if (x + image.width + kGap > width)
                {
                    x = kGap;
                    y += rowHeight + kGap;
                    rowHeight = 0;
                }
                places.push_back(Place{ x, y });
                x += image.width + kGap;
                rowHeight = (std::max)(rowHeight, image.height);
            }
            const uint32_t height = y + rowHeight + kGap;

            constexpr uint32_t kWhite = 0x00FFFFFFu;
            font.atlas.width = width;
            font.atlas.height = height;
            font.atlas.pixels.assign(size_t(width) * height, kWhite);
            for (size_t i = 0; i < images.size(); ++i)
            {
                const GlyphImage& image = images[i];
                const Place place = places[i];
                for (uint32_t row = 0; row < image.height; ++row)
                {
                    for (uint32_t column = 0; column < image.width; ++column)
                    {
                        const uint32_t alpha = image.coverage[size_t(row) * image.width + column];
                        font.atlas.pixels[size_t(place.y + row) * width + place.x + column] = alpha << 24 | kWhite;
                    }
                }
                Assets::Glyph glyph = image.glyph;
                glyph.u0 = float(place.x) / float(width);
                glyph.v0 = float(place.y) / float(height);
                glyph.u1 = float(place.x + image.width) / float(width);
                glyph.v1 = float(place.y + image.height) / float(height);
                font.glyphs.push_back(glyph);
            }
        }
    };

}
