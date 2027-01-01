#pragma once

#include "Log.h"
#include "SpscQueue.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace GLibpp::Host
{

    // Varovani a chyby pro prikaz konzole show log. Radky pridava vlakno
    // vypisu hlaseni (Core::LogWriter), vybira je vlakno logiky. Nikdo na
    // nikoho neceka: co se nevejde, se zahodi a spocita.
    class ConsoleLog
    {
        static constexpr size_t kCapacity = 256;

        Core::SpscQueue<std::string> lines{ kCapacity };
        std::atomic<uint32_t> missedLines{ 0 };

    public:

        void add(Core::LogLevel level, std::string_view line)
        {
            if (level != Core::LogLevel::Error && level != Core::LogLevel::Warning)
            {
                return;
            }
            if (lines.full() || !lines.tryPush(std::string(line)))
            {
                missedLines.fetch_add(1, std::memory_order_relaxed);
            }
        }

        // false = zadny dalsi radek neceka
        bool next(std::string& line) noexcept
        {
            return lines.tryPop(line);
        }

        // kolik se jich od zacatku neveslo
        uint32_t missed() const noexcept
        {
            return missedLines.load(std::memory_order_relaxed);
        }
    };

}
