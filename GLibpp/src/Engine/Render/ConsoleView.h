#pragma once

#include "Font.h"
#include "ZeroAllocTripleBuffer.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <string_view>

namespace GLibpp::Render
{

    // Co z konzole (Host::Console) kreslit. Pevna pamet, aby ji vlakno logiky
    // mohlo predat vykreslovani bez alokace; texty jsou v UTF-8.
    struct ConsoleView
    {
        static constexpr size_t kTextBytes = 16 * 1024;
        static constexpr size_t kInputBytes = 1024;
        static constexpr size_t kHintBytes = 4096;
        static constexpr size_t kCompletionBytes = 128;

        bool open = false;
        uint32_t scrolledLines = 0;   // o kolik radku je vypis posunuty zpet
        uint32_t textLength = 0;
        uint32_t inputLength = 0;
        uint32_t cursor = 0;          // bajt v input, pred kterym stoji kurzor
        std::array<char, kTextBytes> text{};
        uint32_t hintLength = 0;
        uint32_t completionLength = 0;
        uint32_t factLines = 0;       // kolik prvnich radku hints neni k vyberu
        int32_t selectedOption = -1;  // vybrany radek za nimi, -1 = zadny
        std::array<char, kInputBytes> input{};
        std::array<char, kHintBytes> hints{};             // radky "text TAB popis"
        std::array<char, kCompletionBytes> completion{};  // sede za kurzorem: co by doplnil Tab

        std::string_view textView() const noexcept
        {
            return std::string_view(text.data(), textLength);
        }

        std::string_view hintView() const noexcept
        {
            return std::string_view(hints.data(), hintLength);
        }

        std::string_view completionView() const noexcept
        {
            return std::string_view(completion.data(), completionLength);
        }

        std::string_view inputView() const noexcept
        {
            return std::string_view(input.data(), inputLength);
        }
    };

    // Zapisuje jen vlakno logiky (a jen kdyz se neco zmenilo), cte jen vykreslovani.
    using ConsoleViewBuffer = Core::ZeroAllocTripleBuffer<ConsoleView>;

    // Co o vypisu vi jen panel, protoze ho zalamuje: pise vykreslovani, cte logika.
    struct ConsoleFeedback
    {
        std::atomic<uint32_t> mostScrolled{ 0 };   // o kolik radku jde vypis nejvys posunout
        std::atomic<uint32_t> pageRows{ 10 };      // radku vypisu na obrazovce
    };

    // Z ceho vykreslovani konzoli kresli; views nullptr = konzole neni.
    struct ConsoleSource
    {
        ConsoleViewBuffer* views = nullptr;
        const Assets::Font* font = nullptr;
        float height = 0.5f;          // cast vysky obrazu
        ConsoleFeedback* feedback = nullptr;   // nullptr = nikoho nezajima
    };

}
