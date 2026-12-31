#pragma once

#include "ResourceHandles.h"
#include "TextureData.h"
#include "Utf8.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace GLibpp::Assets
{

    // Jake pismo si hra preje (AssetLoader::font). Pismo se vezme ze systemu a
    // vykresli do obrazku v dane velikosti; jina velikost = dalsi pismo.
    struct FontRequest
    {
        // jmeno rodiny v systemu, UTF-8: "Segoe UI", "Consolas" (stejne siroke znaky)
        std::string family = "Segoe UI";

        // velikost pisma v pixelech, 4 az 256 (jako v editoru; radek je o neco vyssi, viz Font::lineHeight)
        uint32_t pixelHeight = 18;

        bool bold = false;

        // Vzdy jsou v pismu znaky ASCII, zapadoevropske a stredoevropske
        // vcetne ceskych a bezna typografie. Co je potreba navic (azbuka,
        // sipky), se vyjmenuje tady, UTF-8; znaky nad U+FFFF nejdou.
        std::string extraCharacters;

        bool operator==(const FontRequest&) const = default;
    };

    // Jeden znak pisma: kde je v obrazku a kam se kresli. Miry v pixelech.
    struct Glyph
    {
        char32_t character = 0;
        float left = 0.0f;       // od pera k levemu okraji obrazku znaku
        float top = 0.0f;        // od horniho okraje radku
        float width = 0.0f;      // 0 = nic nekresli (mezera)
        float height = 0.0f;
        float advance = 0.0f;    // o kolik se posune pero
        float u0 = 0.0f;
        float v0 = 0.0f;
        float u1 = 0.0f;
        float v1 = 0.0f;
    };

    // Vykreslene pismo pred registraci (ResourceManager::fontRegister). Texely
    // atlasu jsou bile, tvar pisma je v alfe.
    struct FontData
    {
        TextureData atlas;
        std::vector<Glyph> glyphs;   // vzestupne podle character, zadny dvakrat, '?' musi byt mezi nimi
        float lineHeight = 0.0f;     // vzdalenost radku

        bool isValid() const noexcept
        {
            const auto notAscending = [](const Glyph& a, const Glyph& b)
            {
                return a.character >= b.character;
            };
            const auto isFallback = [](const Glyph& glyph)
            {
                return glyph.character == U'?';
            };
            return atlas.isValid() && !atlas.dynamic
                && lineHeight > 0.0f && std::isfinite(lineHeight)
                && std::adjacent_find(glyphs.begin(), glyphs.end(), notAscending) == glyphs.end()
                && std::any_of(glyphs.begin(), glyphs.end(), isFallback);
        }
    };

    struct TextSize
    {
        float width = 0.0f;
        float height = 0.0f;
    };

    // Zaregistrovane pismo. Vlastni ho ResourceManager, hra drzi ukazatel; po
    // registraci se nemeni, cist ho smi kterekoli vlakno. Nic nealokuje.
    class Font
    {
        TextureHandle image;
        std::vector<Glyph> glyphs;
        float height;
        const Glyph* fallback = nullptr;

        const Glyph* find(char32_t character) const noexcept
        {
            const auto before = [](const Glyph& glyph, char32_t wanted)
            {
                return glyph.character < wanted;
            };
            const auto it = std::lower_bound(glyphs.begin(), glyphs.end(), character, before);
            return it != glyphs.end() && it->character == character ? &*it : nullptr;
        }

    public:

        static constexpr int kTabSpaces = 4;

        // data musi byt platna (FontData::isValid), atlas = jejich zaregistrovany obrazek
        Font(TextureHandle atlas, std::vector<Glyph>&& glyphs, float lineHeight)
            : image(atlas)
            , glyphs(std::move(glyphs))
            , height(lineHeight)
        {
            fallback = find(U'?');
        }

        Font(const Font&) = delete;
        Font& operator=(const Font&) = delete;

        TextureHandle atlas() const noexcept
        {
            return image;
        }

        float lineHeight() const noexcept
        {
            return height;
        }

        // Znak, nebo otaznik, kdyz ho pismo nema.
        const Glyph& glyph(char32_t character) const noexcept
        {
            const Glyph* const found = find(character);
            return found ? *found : *fallback;
        }

        // Projde text v UTF-8 a pro kazdy viditelny znak zavola
        // place(glyph, x, y): poloha pera od leveho horniho rohu textu, bez
        // zvetseni. '\n' zacina novy radek, '\t' je kTabSpaces mezer, '\r' se
        // vynecha. Vraci rozmer textu.
        template <typename Place>
        TextSize layout(std::string_view utf8, Place&& place) const
        {
            TextSize size{ .width = 0.0f, .height = height };
            float x = 0.0f;
            float y = 0.0f;
            size_t position = 0;
            while (position < utf8.size())
            {
                const char32_t character = Core::nextCharacter(utf8, position);
                if (character == U'\n')
                {
                    x = 0.0f;
                    y += height;
                    size.height += height;
                    continue;
                }
                if (character == U'\r')
                {
                    continue;
                }
                if (character == U'\t')
                {
                    x += glyph(U' ').advance * float(kTabSpaces);
                }
                else
                {
                    const Glyph& placed = glyph(character);
                    if (placed.width > 0.0f)
                    {
                        place(placed, x, y);
                    }
                    x += placed.advance;
                }
                size.width = (std::max)(size.width, x);
            }
            return size;
        }

        // Rozmer textu v pixelech, jak ho nakresli DrawList::drawText s tymz
        // zvetsenim: na zarovnani doprava nebo na stred a na podklad.
        TextSize measure(std::string_view utf8, float scale = 1.0f) const noexcept
        {
            const TextSize size = layout(utf8, [](const Glyph&, float, float) {});
            return TextSize{ .width = size.width * scale, .height = size.height * scale };
        }
    };

}
