#pragma once

#include "ConsoleView.h"
#include "InputState.h"
#include "Keymap.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace GLibpp::Host
{

    // Napoveda k psanemu radku; kazdy radek je "text TAB popis".
    struct ConsoleHint
    {
        std::vector<std::string> facts;     // jen k precteni, nahore
        std::vector<std::string> options;   // slova k vyberu sipkami
        std::string completion;             // co pribude za psanym radkem po Tab
    };

    // Okenko konzole bez prikazu: otevreni, psani radku, historie a vypis.
    // Nekresli (to dela Render::ConsolePanel) a prikazy nezna - hotove radky
    // vraci. Cele patri vlaknu logiky.
    class Console
    {
        static constexpr size_t kLongestLine = 500;      // bajtu; do ConsoleView se vejde vzdy
        static constexpr size_t kHistory = 64;
        static constexpr uint32_t kWheelRows = 3;
        static_assert(kLongestLine <= Render::ConsoleView::kInputBytes);

        Input::KeyMap toggleKey;
        bool opened = false;
        bool changed = true;
        std::string output;          // vypis, nejvys Render::ConsoleView::kTextBytes
        std::string line;            // psany radek
        ConsoleHint hint;            // napoveda vedle vypisu (setHint)
        static constexpr size_t kNoOption = size_t(-1);
        size_t selected = kNoOption; // index do hint.options
        size_t cursor = 0;           // bajt v line
        std::vector<std::string> history;
        size_t historyPosition = 0;  // history.size() = prave psany radek
        std::string draft;           // rozepsany radek, nez se zaclo listovat historii
        uint32_t scrolled = 0;             // radku na obrazovce, tedy po zalomeni
        uint32_t mostScrolledBefore = 0;   // z minuleho kroku

        static bool continues(char byte) noexcept
        {
            return (static_cast<unsigned char>(byte) & 0xC0) == 0x80;
        }

        size_t before(size_t position) const noexcept
        {
            while (position > 0)
            {
                --position;
                if (!continues(line[position]))
                {
                    break;
                }
            }
            return position;
        }

        size_t after(size_t position) const noexcept
        {
            while (position < line.size())
            {
                ++position;
                if (position == line.size() || !continues(line[position]))
                {
                    break;
                }
            }
            return position;
        }

        void insert(char32_t character)
        {
            char bytes[4];
            size_t length = 0;
            if (character < 0x80)
            {
                bytes[length++] = char(character);
            }
            else if (character < 0x800)
            {
                bytes[length++] = char(0xC0 | (character >> 6));
                bytes[length++] = char(0x80 | (character & 0x3F));
            }
            else if (character < 0x10000)
            {
                bytes[length++] = char(0xE0 | (character >> 12));
                bytes[length++] = char(0x80 | ((character >> 6) & 0x3F));
                bytes[length++] = char(0x80 | (character & 0x3F));
            }
            else
            {
                bytes[length++] = char(0xF0 | (character >> 18));
                bytes[length++] = char(0x80 | ((character >> 12) & 0x3F));
                bytes[length++] = char(0x80 | ((character >> 6) & 0x3F));
                bytes[length++] = char(0x80 | (character & 0x3F));
            }
            if (line.size() + length <= kLongestLine)
            {
                line.insert(cursor, bytes, length);
                cursor += length;
            }
        }

        // Radek se zmenil psanim: konci prochazeni historie i vyber z nabidky.
        void edited() noexcept
        {
            historyPosition = history.size();
            selected = kNoOption;
        }

        void replaceLine(std::string text)
        {
            line = std::move(text);
            line.resize((std::min)(line.size(), kLongestLine));
            cursor = line.size();
            edited();
        }

        // Sipka dolu: dal v historii, jinak do nabidky a po ni.
        void moveDown()
        {
            if (historyPosition < history.size())
            {
                recall(historyPosition + 1);
            }
            else if (selected == kNoOption)
            {
                selected = hint.options.empty() ? kNoOption : 0;
            }
            else if (selected + 1 < hint.options.size())
            {
                ++selected;
            }
        }

        // Sipka nahoru: po nabidce, z prvni polozky ven; mimo nabidku zpet v historii.
        void moveUp()
        {
            if (selected != kNoOption)
            {
                selected = selected == 0 ? kNoOption : selected - 1;
            }
            else if (historyPosition > 0)
            {
                recall(historyPosition - 1);
            }
        }

        // Odkud nabidku predat, aby se vybrana polozka vesla i s okolim.
        size_t firstOptionToShow() const noexcept
        {
            size_t total = 0;
            for (const std::string& fact : hint.facts)
            {
                total += fact.size() + 1;
            }
            size_t untilSelected = total;
            for (size_t i = 0; i < hint.options.size(); ++i)
            {
                total += hint.options[i].size() + 1;
                if (selected != kNoOption && i <= selected)
                {
                    untilSelected += hint.options[i].size() + 1;
                }
            }
            size_t first = 0;
            if (total > Render::ConsoleView::kHintBytes && selected != kNoOption)
            {
                while (first < selected && untilSelected > Render::ConsoleView::kHintBytes / 2)
                {
                    untilSelected -= hint.options[first].size() + 1;
                    ++first;
                }
            }
            return first;
        }

        void writeHint(Render::ConsoleView& view) const noexcept
        {
            view.hintLength = 0;
            const auto append = [&view](const std::string& text)
            {
                if (view.hintLength + text.size() + 1 > Render::ConsoleView::kHintBytes)
                {
                    return false;
                }
                std::memcpy(view.hints.data() + view.hintLength, text.data(), text.size());
                view.hintLength += uint32_t(text.size());
                view.hints[view.hintLength] = '\n';
                ++view.hintLength;
                return true;
            };
            view.factLines = 0;
            for (const std::string& fact : hint.facts)
            {
                view.factLines += append(fact) ? 1 : 0;
            }
            const size_t first = firstOptionToShow();
            view.selectedOption = -1;
            for (size_t i = first; i < hint.options.size() && append(hint.options[i]); ++i)
            {
                if (i == selected)
                {
                    view.selectedOption = int32_t(i - first);
                }
            }
        }

        void recall(size_t position)
        {
            if (historyPosition == history.size())
            {
                draft = line;
            }
            historyPosition = position;
            line = position < history.size() ? history[position] : draft;
            cursor = line.size();
        }

        // Zacatek slova pred kurzorem a konec slova za nim.
        size_t wordBefore() const noexcept
        {
            size_t position = cursor;
            while (position > 0 && line[position - 1] == ' ')
            {
                --position;
            }
            while (position > 0 && line[position - 1] != ' ')
            {
                --position;
            }
            return position;
        }

        size_t wordAfter() const noexcept
        {
            size_t position = cursor;
            while (position < line.size() && line[position] == ' ')
            {
                ++position;
            }
            while (position < line.size() && line[position] != ' ')
            {
                ++position;
            }
            return position;
        }

        void erase(size_t first, size_t last)
        {
            line.erase(first, last - first);
            cursor = first;
            edited();
        }

        void remember(const std::string& entered)
        {
            if (history.empty() || history.back() != entered)
            {
                history.push_back(entered);
            }
            if (history.size() > kHistory)
            {
                history.erase(history.begin());
            }
            historyPosition = history.size();
        }

    public:

        explicit Console(Input::KeyMap toggleKey) : toggleKey(toggleKey) {}

        bool isOpen() const noexcept
        {
            return opened;
        }

        void setOpen(bool open) noexcept
        {
            changed = changed || opened != open;
            opened = open;
            selected = kNoOption;
        }

        // Drive napsane radky, od nejstarsiho.
        void setHistory(std::vector<std::string> lines)
        {
            if (lines.size() > kHistory)
            {
                lines.erase(lines.begin(), lines.end() - ptrdiff_t(kHistory));
            }
            history = std::move(lines);
            historyPosition = history.size();
        }

        // Prida text do vypisu; nejstarsi radky vypadnou. Vypis posunuty zpet
        // zustane na tom, co ukazuje. Bez koncu radku na
        // konci se doplni.
        void print(std::string_view text)
        {
            output.append(text);
            if (!output.empty() && output.back() != '\n')
            {
                output.push_back('\n');
            }
            if (output.size() > Render::ConsoleView::kTextBytes)
            {
                const size_t excess = output.size() - Render::ConsoleView::kTextBytes;
                const size_t lineEnd = output.find('\n', excess);
                output.erase(0, lineEnd == std::string::npos ? output.size() : lineEnd + 1);
            }
            changed = true;
        }

        void clear() noexcept
        {
            output.clear();
            scrolled = 0;
            changed = true;
        }

        // Napoveda k psanemu radku. Nabidka delsi nez ConsoleView se predava
        // po castech, vybrana polozka v ni je vzdy.
        void setHint(ConsoleHint next)
        {
            if (next.completion.size() > Render::ConsoleView::kCompletionBytes)
            {
                next.completion.clear();
            }
            if (selected != kNoOption && selected >= next.options.size())
            {
                selected = kNoOption;
                changed = true;
            }
            changed = changed || next.facts != hint.facts || next.options != hint.options
                || next.completion != hint.completion;
            hint = std::move(next);
        }

        // Slovo vybrane v nabidce, prazdne = nic.
        std::string_view selectedOption() const noexcept
        {
            if (selected == kNoOption)
            {
                return {};
            }
            const std::string_view option = hint.options[selected];
            return option.substr(0, option.find('\t'));
        }

        const std::string& text() const noexcept
        {
            return output;
        }

        const std::string& input() const noexcept
        {
            return line;
        }

        // Zpracuje vstup jednoho kroku (po update). Klavesa konzole ji otevre
        // nebo zavre (jeji znak proto v konzoli napsat nejde), Esc zavre. V otevrene patri vsechen vstup ji a hre se
        // zataji, i v kroku, ve kterem se zavrela. Sipka dolu vybira z nabidky
        // (setHint). mostScrolled a pageRows rika panel (Render::ConsoleFeedback).
        // actions dostane, co se ma stat:
        //   submit(radek)          odeslany neprazdny radek
        //   complete(radek)        vrati radek po stisku Tab
        //   choose(radek, slovo)   vrati radek po Enteru nebo Tab na polozce nabidky
        //   copy()                 Ctrl+C
        template <typename Actions>
        void step(Input::InputState& in, Actions& actions, uint32_t mostScrolled, uint32_t pageRows)
        {
            const bool wasOpen = opened;
            in.text.removeKey(toggleKey);   // jeji znak nepatri do radku ani hre
            if (in.keyboard.wasPressed(toggleKey))
            {
                setOpen(!opened);
            }
            if (scrolled > 0 && mostScrolled > mostScrolledBefore)
            {
                // vypis dole pribyl: posunuty pohled zustane na tom, co ukazoval
                scrolled += mostScrolled - mostScrolledBefore;
                changed = true;
            }
            mostScrolledBefore = mostScrolled;
            if (opened && wasOpen)
            {
                edit(in, actions, mostScrolled, pageRows);
            }
            if (opened || wasOpen)
            {
                in.keyboard.hide();
                in.mouse.hide();
                in.text.hide();
            }
        }

        // Pristi takeView obsah preda, i kdyz se nezmenil (cte ho nekdo novy).
        void markChanged() noexcept
        {
            changed = true;
        }

        // Prepise view obsahem konzole; false = od minula se nic nezmenilo a view zustal.
        bool takeView(Render::ConsoleView& view) noexcept
        {
            if (!changed)
            {
                return false;
            }
            changed = false;
            view.open = opened;
            view.scrolledLines = scrolled;
            view.textLength = uint32_t(output.size());
            view.inputLength = uint32_t(line.size());
            view.cursor = uint32_t(cursor);
            writeHint(view);
            view.completionLength = cursor == line.size() ? uint32_t(hint.completion.size()) : 0;
            std::memcpy(view.completion.data(), hint.completion.data(), hint.completion.size());
            std::memcpy(view.text.data(), output.data(), output.size());
            std::memcpy(view.input.data(), line.data(), line.size());
            return true;
        }

    private:

        // Klavesa bez znaku (Input::TypedCharacter::character == 0).
        void editingKey(const Input::TypedCharacter& typed, uint32_t pageRows)
        {
            switch (typed.key)
            {
            case Input::KEY_LEFT:
                cursor = typed.control ? wordBefore() : before(cursor);
                break;
            case Input::KEY_RIGHT:
                cursor = typed.control ? wordAfter() : after(cursor);
                break;
            case Input::KEY_HOME:
                cursor = 0;
                break;
            case Input::KEY_END:
                cursor = line.size();
                break;
            case Input::KEY_DELETE:
                erase(cursor, typed.control ? wordAfter() : after(cursor));
                break;
            case Input::KEY_UP:
                moveUp();
                break;
            case Input::KEY_DOWN:
                moveDown();
                break;
            case Input::KEY_PAGE_UP:
                scrolled += pageRows;
                break;
            case Input::KEY_PAGE_DOWN:
                scrolled -= (std::min)(scrolled, pageRows);
                break;
            default:
                break;
            }
        }

        template <typename Actions>
        void enter(Actions& actions)
        {
            const std::string entered = std::move(line);
            line.clear();
            cursor = 0;
            edited();
            if (entered.find_first_not_of(" \t") != std::string::npos)
            {
                remember(entered);
                scrolled = 0;
                print("> " + entered);
                actions.submit(entered);
            }
        }

        template <typename Actions>
        void edit(Input::InputState& in, Actions& actions, uint32_t mostScrolled, uint32_t pageRows)
        {
            constexpr char32_t kCopy = 3;   // Ctrl+C
            constexpr char32_t kBackspace = 8;
            constexpr char32_t kTab = 9;
            constexpr char32_t kEnter = 13;
            constexpr char32_t kEscape = 27;
            constexpr char32_t kControlBackspace = 127;

            const std::string lineBefore = line;
            const size_t cursorBefore = cursor;
            const uint32_t scrolledBefore = scrolled;
            const size_t selectedBefore = selected;

            for (const Input::TypedCharacter& typed : in.text)
            {
                const bool confirms = typed.character == kEnter || typed.character == kTab;
                if (typed.character == kEscape)
                {
                    setOpen(false);
                    break;
                }
                if (typed.character == 0)
                {
                    editingKey(typed, pageRows);
                }
                else if (confirms && selected != kNoOption)
                {
                    replaceLine(actions.choose(line, selectedOption()));
                }
                else if (typed.character == kEnter)
                {
                    enter(actions);
                }
                else if (typed.character == kTab)
                {
                    replaceLine(actions.complete(line));
                }
                else if (typed.character == kCopy)
                {
                    actions.copy();
                }
                else if (typed.character == kBackspace)
                {
                    erase(before(cursor), cursor);
                }
                else if (typed.character == kControlBackspace)
                {
                    erase(wordBefore(), cursor);
                }
                else if (typed.character >= 0x20)
                {
                    insert(typed.character);
                    edited();
                }
            }

            const float wheel = in.mouse.wheel();
            if (wheel > 0.0f)
            {
                scrolled += kWheelRows;
            }
            if (wheel < 0.0f)
            {
                scrolled -= (std::min)(scrolled, kWheelRows);
            }
            scrolled = (std::min)(scrolled, mostScrolled);

            changed = changed || line != lineBefore || cursor != cursorBefore || scrolled != scrolledBefore
                || selected != selectedBefore;
        }
    };

}
