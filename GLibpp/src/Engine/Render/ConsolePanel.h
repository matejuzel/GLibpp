#pragma once

#include "Color.h"
#include "ConsoleView.h"
#include "DrawCommand.h"
#include "DrawingState.h"
#include "Font.h"
#include "Log.h"
#include "Overlay.h"
#include "TargetHandle.h"
#include "Utf8.h"
#include "Viewport.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>

namespace GLibpp::Render
{

    // Nakresli konzoli pres horni cast hotoveho obrazu: podklad, vypis,
    // vpravo napovedu a dole radek, do ktereho se pise. Ma vlastni pamet, takze ji
    // nevytlaci hra, ktera svuj draw list zaplni. Cely objekt patri vlaknu
    // vykreslovani; alokuje jen v konstruktoru.
    class ConsolePanel
    {
        static constexpr size_t kQuads = 8192;          // na 4K pres pul obrazu s rezervou
        static constexpr size_t kCommands = 512;        // text a plochy se v nich stridaji
        static constexpr size_t kRows = 2048;           // zalomenych radku vypisu; starsi se nekresli
        static constexpr float kMargin = 8.0f;
        static constexpr float kCursorWidth = 2.0f;
        static constexpr float kHintShare = 0.42f;      // cast sirky pro napovedu
        static constexpr float kNarrow = 90.0f;         // uzsi okno (ve znacich) ma napovedu pod vypisem
        static constexpr std::string_view kPrompt = "> ";

        ConsoleSource source;
        OverlayBuffer quads{ kQuads };
        DrawList list{ kCommands };

        // Vypis rozdeleny na radky podle sirky, kruhove: posledni kRows. Pocita se jen po zmene.
        std::array<std::string_view, kRows> rows{};
        size_t rowCount = 0;
        bool overflowReported = false;
        float wrappedWidth = 0.0f;

        bool isNarrow(float width) const noexcept
        {
            return width < kNarrow * source.font->measure("0").width;
        }

        // Kde zacina sloupec napovedy; v uzkem okne vlevo.
        float hintLeft(float width) const noexcept
        {
            return isNarrow(width) ? 0.0f : std::floor(width * (1.0f - kHintShare));
        }

        float outputWidth(float width) const noexcept
        {
            return (isNarrow(width) ? width : hintLeft(width)) - 2.0f * kMargin;
        }

        // Nejdelsi zacatek textu, ktery se vejde do width.
        std::string_view fittingBeginning(std::string_view text, float width) const noexcept
        {
            size_t end = 0;
            while (end < text.size())
            {
                size_t next = end;
                Core::nextCharacter(text, next);
                if (source.font->measure(text.substr(0, next)).width > width)
                {
                    break;
                }
                end = next;
            }
            return text.substr(0, end);
        }

        void addRow(std::string_view row) noexcept
        {
            rows[rowCount % kRows] = row;
            ++rowCount;
        }

        // Rozdeli text na radky nejvys width siroke; addLine(std::string_view) pro kazdy.
        template <typename AddLine>
        void splitRows(std::string_view text, float width, AddLine&& addLine) const noexcept
        {
            size_t rowStart = 0;
            size_t wordStart = 0;   // za posledni mezerou
            size_t position = 0;
            float x = 0.0f;
            while (position < text.size())
            {
                const size_t characterStart = position;
                const char32_t character = Core::nextCharacter(text, position);
                if (character == U'\n')
                {
                    addLine(text.substr(rowStart, characterStart - rowStart));
                    rowStart = position;
                    wordStart = position;
                    x = 0.0f;
                    continue;
                }
                const float advance = source.font->measure(text.substr(characterStart, position - characterStart)).width;
                if (x + advance > width && characterStart > rowStart)
                {
                    // cele slovo na dalsi radek; slovo delsi nez radek se rozdeli
                    const size_t rowEnd = wordStart > rowStart ? wordStart : characterStart;
                    addLine(text.substr(rowStart, rowEnd - rowStart));
                    rowStart = rowEnd;
                    x = source.font->measure(text.substr(rowStart, characterStart - rowStart)).width;
                }
                x += advance;
                if (character == U' ')
                {
                    wordStart = position;
                }
            }
            if (rowStart < text.size())
            {
                addLine(text.substr(rowStart));
            }
        }

        void wrap(std::string_view text, float width) noexcept
        {
            rowCount = 0;
            wrappedWidth = width;
            splitRows(text, width, [this](std::string_view row) { addRow(row); });
        }

        float wrappedHeight(std::string_view text, float width) const noexcept
        {
            size_t count = 0;
            splitRows(text, width, [&count](std::string_view) { ++count; });
            return float((std::max)(count, size_t(1))) * source.font->lineHeight();
        }

        // Pravy sloupec: vlevo jak pokracovat, vpravo popisy. Vybrana polozka je
        // podbarvena; kdyz by se nevesla, zacatek nabidky se vynecha.
        void buildHints(const ConsoleView& view, float left, float upper, float right, float bottom)
        {
            const std::string_view hints = view.hintView();
            const Core::Color kSelected(70, 110, 170, 220);
            const Core::Color kBackground(30, 40, 58, 150);
            const Core::Color kName(150, 200, 255);
            const Core::Color kDescription(170, 180, 194);
            const float lineHeight = source.font->lineHeight();
            const float textLeft = left + kMargin;

            // popisy zacinaji za nejdelsim jmenem, nejdal v polovine sloupce
            float nameWidth = 0.0f;
            const auto forEachHint = [hints](auto&& visit)
            {
                size_t start = 0;
                size_t index = 0;
                while (start < hints.size())
                {
                    const size_t end = (std::min)(hints.find('\n', start), hints.size());
                    const std::string_view line = hints.substr(start, end - start);
                    const size_t tab = (std::min)(line.find('\t'), line.size());
                    start = end + 1;
                    const bool last = start >= hints.size();
                    visit(line.substr(0, tab), line.substr((std::min)(tab + 1, line.size())), last, index);
                    ++index;
                }
            };
            forEachHint([&](std::string_view name, std::string_view, bool, size_t)
            {
                nameWidth = (std::max)(nameWidth, source.font->measure(name).width);
            });
            const float gap = source.font->measure("  ").width;
            const float descriptionLeft = textLeft + (std::min)(nameWidth, (right - left) * 0.5f) + gap;

            list.drawRect({ left, upper, right - left, bottom - upper }, kBackground);
            const float descriptionWidth = right - kMargin - descriptionLeft;

            const size_t firstOption = view.factLines;
            const bool anySelected = view.selectedOption >= 0;
            const size_t selected = firstOption + size_t((std::max)(view.selectedOption, 0));
            size_t skippedEnd = firstOption;   // polozky od firstOption sem se nekresli
            if (anySelected)
            {
                float excess = upper + kMargin + lineHeight - bottom;   // radek zbude na dalsi polozky
                forEachHint([&](std::string_view, std::string_view description, bool, size_t index)
                {
                    excess += index <= selected ? wrappedHeight(description, descriptionWidth) : 0.0f;
                });
                forEachHint([&](std::string_view, std::string_view description, bool, size_t index)
                {
                    if (index >= firstOption && index < selected && excess > 0.0f)
                    {
                        excess -= wrappedHeight(description, descriptionWidth);
                        skippedEnd = index + 1;
                    }
                });
            }

            float top = upper + kMargin;
            // co se nevejde, vypise se na poslednim radku aspon jmeny
            bool full = false;
            float restLeft = textLeft;
            forEachHint([&](std::string_view name, std::string_view description, bool last, size_t index)
            {
                if (index >= firstOption && index < skippedEnd)
                {
                    return;
                }
                if (!last && !full && top + 2.0f * lineHeight > bottom)
                {
                    full = true;
                }
                if (full)
                {
                    const float width = source.font->measure(name).width;
                    const float ellipsis = source.font->measure("…").width;
                    const float needed = last ? width : width + gap + ellipsis;
                    if (restLeft + needed <= right - kMargin)
                    {
                        list.drawText(source.font, restLeft, top, name, kName);
                        restLeft += width + gap;
                    }
                    else if (restLeft < right)
                    {
                        list.drawText(source.font, restLeft, top, "…", kDescription);
                        restLeft = right;   // dalsi uz ne, dopsanim se vyber zuzi
                    }
                    return;
                }
                if (top + lineHeight > bottom)
                {
                    return;
                }
                const float rowTop = top;
                const float limit = last ? bottom : bottom - lineHeight;   // na dalsi polozky zbude radek
                if (anySelected && index == selected)
                {
                    const float wanted = wrappedHeight(description, descriptionWidth);
                    const float height = (std::max)((std::min)(wanted, limit - top), lineHeight);
                    list.drawRect({ left, top, right - left, height }, kSelected);
                }
                list.drawText(source.font, textLeft, top, name, kName);
                splitRows(description, descriptionWidth, [&](std::string_view row)
                {
                    if (top + lineHeight <= limit)
                    {
                        list.drawText(source.font, descriptionLeft, top, row, kDescription);
                    }
                    top += lineHeight;
                });
                top = (std::max)((std::min)(top, limit), rowTop + lineHeight);
            });
        }

        // Cast psaneho radku, ktera se vejde a obsahuje kurzor.
        std::string_view visibleInput(const ConsoleView& view, float width) const noexcept
        {
            std::string_view shown = view.inputView();
            size_t cursor = view.cursor;
            while (cursor > 0 && source.font->measure(shown.substr(0, cursor)).width > width)
            {
                size_t next = 0;
                Core::nextCharacter(shown, next);
                shown.remove_prefix(next);
                cursor -= (std::min)(cursor, next);
            }
            return shown;
        }

        void build(const ConsoleView& view, const Viewport& area, double now)
        {
            const Core::Color kBackground(12, 16, 24, 215);
            const Core::Color kEdge(90, 140, 200);
            const Core::Color kText(214, 220, 228);
            const Core::Color kInput(255, 255, 255);

            const float lineHeight = source.font->lineHeight();
            const float width = float(area.width);
            const float height = std::floor((std::max)(float(area.height) * source.height, 2.0f * lineHeight + 2.0f * kMargin));
            list.drawRect({ 0.0f, 0.0f, width, height }, kBackground);
            list.drawRect({ 0.0f, height, width, 1.0f }, kEdge);

            const float panelBottom = height - 2.0f * kMargin - lineHeight;
            const float hintTop = isNarrow(width) ? std::floor(panelBottom * 0.5f) : 0.0f;
            buildHints(view, hintLeft(width), hintTop, width, panelBottom);

            // psany radek dole
            const float inputTop = height - kMargin - lineHeight;
            const float promptWidth = source.font->measure(kPrompt).width;
            const float inputLeft = kMargin + promptWidth;
            const std::string_view input = visibleInput(view, width - inputLeft - kMargin);
            list.drawText(source.font, kMargin, inputTop, kPrompt, kEdge);
            list.drawText(source.font, inputLeft, inputTop, input, kInput);
            const Core::Color kCompletion(120, 132, 150);
            const float inputWidth = source.font->measure(input).width;
            list.drawText(source.font, inputLeft + inputWidth, inputTop,
                fittingBeginning(view.completionView(), width - kMargin - inputLeft - inputWidth), kCompletion);
            const bool cursorShown = std::fmod(now, 1.0) < 0.6;
            if (cursorShown)
            {
                const size_t skipped = view.inputLength - input.size();
                const float cursorX = inputLeft + source.font->measure(input.substr(0, view.cursor - skipped)).width;
                list.drawRect({ cursorX, inputTop, kCursorWidth, lineHeight }, kInput);
            }

            // vypis nad nim, zdola nahoru
            const size_t kept = (std::min)(rowCount, kRows);
            const float outputBottom = isNarrow(width) ? hintTop : inputTop;
            const size_t fitting = size_t((std::max)((outputBottom - kMargin) / lineHeight, 0.0f));
            const size_t mostScrolled = kept > fitting ? kept - fitting : 0;
            if (source.feedback)
            {
                source.feedback->mostScrolled = uint32_t(mostScrolled);
                source.feedback->pageRows = uint32_t((std::max)(fitting, size_t(2)) - 1);
            }
            const size_t scrolled = (std::min)(size_t(view.scrolledLines), mostScrolled);
            const size_t shown = (std::min)(fitting, kept - scrolled);
            for (size_t i = 0; i < shown; ++i)
            {
                const size_t row = rowCount - scrolled - 1 - i;
                const float top = outputBottom - float(i + 1) * lineHeight;
                list.drawText(source.font, kMargin, top, rows[row % kRows], kText);
            }
        }

    public:

        // source.views a source.font musi panel prezit.
        explicit ConsolePanel(const ConsoleSource& source) : source(source)
        {
            list.useOverlay(&quads);
        }

        ConsolePanel(const ConsolePanel&) = delete;
        ConsolePanel& operator=(const ConsolePanel&) = delete;

        // Nakresli otevrenou konzoli do target; zavrena nestoji nic nez dotaz.
        // Vraci, jestli je otevrena.
        // now = hodiny vykreslovani v sekundach (blikani kurzoru).
        template <typename Backend>
        bool draw(Backend& backend, TargetHandle target, const Viewport& area, double now)
        {
            const bool changed = source.views->update_reader();
            const ConsoleView& view = source.views->get_read_buffer();
            if (!view.open)
            {
                return false;
            }
            const float width = outputWidth(float(area.width));
            if (changed || width != wrappedWidth)
            {
                wrap(view.textView(), width);
            }

            list.reset();
            build(view, area, now);

            if (quads.dropped() > 0 && !std::exchange(overflowReported, true)) [[unlikely]]
            {
                Core::Log::warning("konzole: cely text se nevesel do %u znaku, zbytek chybi", unsigned(kQuads));
            }

            DrawingState state = backend.createDrawingState();
            state.framebufferHandle = target;
            state.setViewport(area);
            for (const DrawCommand& command : list)
            {
                state.texture = command.quads.texture;
                backend.drawQuads(state, command.quads.first, command.quads.count);
            }
            return true;
        }
    };

}
