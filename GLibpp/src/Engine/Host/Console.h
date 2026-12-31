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

    // Okenko konzole bez prikazu: otevreni, psani radku, historie a vypis.
    // Nekresli (to dela Render::ConsolePanel) a prikazy nezna - hotove radky
    // vraci. Cele patri vlaknu logiky.
    class Console
    {
        static constexpr size_t kLongestLine = 500;      // bajtu; do ConsoleView se vejde vzdy
        static constexpr size_t kHistory = 64;
        static constexpr uint32_t kPageRows = 10;
        static constexpr uint32_t kWheelRows = 3;
        static_assert(kLongestLine <= Render::ConsoleView::kInputBytes);

        Input::KeyMap toggleKey;
        bool opened = false;
        bool changed = true;
        std::string output;          // vypis, nejvys Render::ConsoleView::kTextBytes
        std::string line;            // psany radek
        std::string hints;           // napoveda vedle vypisu (setHint)
        std::string completion;      // co by doplnil Tab
        size_t cursor = 0;           // bajt v line
        std::vector<std::string> history;
        size_t historyPosition = 0;  // history.size() = prave psany radek
        uint32_t scrolled = 0;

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

        void recall(size_t position)
        {
            historyPosition = position;
            line = position < history.size() ? history[position] : std::string();
            cursor = line.size();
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
        }

        // Prida text do vypisu; nejstarsi radky vypadnou. Bez koncu radku na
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
            scrolled = 0;
            changed = true;
        }

        void clear() noexcept
        {
            output.clear();
            scrolled = 0;
            changed = true;
        }

        // Napoveda k psanemu radku: lines = radky "text TAB popis", completion
        // = co by pridal Tab. Co se nevejde do ConsoleView, chybi.
        void setHint(std::string lines, std::string added)
        {
            if (lines.size() > Render::ConsoleView::kHintBytes)
            {
                lines.resize(lines.rfind('\n', Render::ConsoleView::kHintBytes - 1) + 1);
            }
            if (added.size() > Render::ConsoleView::kCompletionBytes)
            {
                added.clear();
            }
            changed = changed || lines != hints || added != completion;
            hints = std::move(lines);
            completion = std::move(added);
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
        // zataji, i v kroku, ve kterem se zavrela. submit(radek) dostane kazdy
        // odeslany neprazdny radek; complete(radek) vrati radek po stisku Tab.
        template <typename Submit, typename Complete>
        void step(Input::InputState& in, Submit&& submit, Complete&& complete)
        {
            const bool wasOpen = opened;
            in.text.removeKey(toggleKey);   // jeji znak nepatri do radku ani hre
            if (in.keyboard.wasPressed(toggleKey))
            {
                setOpen(!opened);
            }
            if (opened && wasOpen)
            {
                edit(in, submit, complete);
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
            view.hintLength = uint32_t(hints.size());
            view.completionLength = cursor == line.size() ? uint32_t(completion.size()) : 0;
            std::memcpy(view.hints.data(), hints.data(), hints.size());
            std::memcpy(view.completion.data(), completion.data(), completion.size());
            std::memcpy(view.text.data(), output.data(), output.size());
            std::memcpy(view.input.data(), line.data(), line.size());
            return true;
        }

    private:

        template <typename Submit, typename Complete>
        void edit(Input::InputState& in, Submit& submit, Complete& complete)
        {
            constexpr char32_t kBackspace = 8;
            constexpr char32_t kTab = 9;
            constexpr char32_t kEnter = 13;
            constexpr char32_t kEscape = 27;

            const std::string lineBefore = line;
            const size_t cursorBefore = cursor;
            const uint32_t scrolledBefore = scrolled;

            for (const Input::TypedCharacter& typed : in.text)
            {
                if (typed.character == kEscape)
                {
                    setOpen(false);
                    break;
                }
                if (typed.character == kEnter)
                {
                    const std::string entered = std::move(line);
                    line.clear();
                    cursor = 0;
                    if (entered.find_first_not_of(" \t") != std::string::npos)
                    {
                        remember(entered);
                        print("> " + entered);
                        submit(std::string_view(entered));
                    }
                }
                else if (typed.character == kTab)
                {
                    line = complete(std::string_view(line));
                    line.resize((std::min)(line.size(), kLongestLine));
                    cursor = line.size();
                }
                else if (typed.character == kBackspace)
                {
                    const size_t start = before(cursor);
                    line.erase(start, cursor - start);
                    cursor = start;
                }
                else if (typed.character >= 0x20 && typed.character != 0x7F)
                {
                    insert(typed.character);
                }
            }

            const Input::Keyboard& keys = in.keyboard;
            if (keys.wasPressed(Input::KEY_LEFT))
            {
                cursor = before(cursor);
            }
            if (keys.wasPressed(Input::KEY_RIGHT))
            {
                cursor = after(cursor);
            }
            if (keys.wasPressed(Input::KEY_UP) && historyPosition > 0)
            {
                recall(historyPosition - 1);
            }
            if (keys.wasPressed(Input::KEY_DOWN) && historyPosition < history.size())
            {
                recall(historyPosition + 1);
            }

            const float wheel = in.mouse.wheel();
            if (keys.wasPressed(Input::KEY_PAGE_UP))
            {
                scrolled += kPageRows;
            }
            if (wheel > 0.0f)
            {
                scrolled += kWheelRows;
            }
            if (keys.wasPressed(Input::KEY_PAGE_DOWN))
            {
                scrolled -= (std::min)(scrolled, kPageRows);
            }
            if (wheel < 0.0f)
            {
                scrolled -= (std::min)(scrolled, kWheelRows);
            }
            // vic radku, nez vypis ma, nema smysl; kolik se jich vejde, vi jen panel
            const uint32_t mostRows = uint32_t(std::count(output.begin(), output.end(), '\n'));
            scrolled = (std::min)(scrolled, mostRows);

            changed = changed || line != lineBefore || cursor != cursorBefore || scrolled != scrolledBefore;
        }
    };

}
