#pragma once

#include "Log.h"
#include "SpscQueue.h"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <fstream>
#include <ios>
#include <mutex>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace GLibpp::Host
{

    // Rozdeluje prichozi text na radky; nedopsany radek pocka na zbytek.
    class LineSplitter
    {
        std::string unfinished;
        bool firstLine = true;

    public:

        // Zacne se cist jiny obsah od zacatku; nedopsany radek se zahodi.
        void reset() noexcept
        {
            unfinished.clear();
            firstLine = true;
        }

        // onLine(std::string) pro kazdy dokonceny neprazdny radek; konec \r a
        // znacka UTF-8 na zacatku (pridava ji treba Poznamkovy blok) se odriznou.
        template <typename OnLine>
        void add(std::string_view text, OnLine&& onLine)
        {
            for (const char c : text)
            {
                if (c != '\n')
                {
                    unfinished.push_back(c);
                    continue;
                }
                std::string line = std::exchange(unfinished, std::string());
                if (std::exchange(firstLine, false) && line.starts_with("\xEF\xBB\xBF"))
                {
                    line.erase(0, 3);
                }
                if (!line.empty() && line.back() == '\r')
                {
                    line.pop_back();
                }
                if (!line.empty())
                {
                    onLine(std::move(line));
                }
            }
        }
    };

    // Cte prikazy konzole ze souboru, do ktereho jiny program postupne
    // pripisuje (ConsoleSettings::commandFile): co v nem uz je, i co pribude.
    // Soubor muze vzniknout az za behu; kdyz ho nekdo prepise, cte se znovu
    // od zacatku. Prepsani se pozna podle delky a prvnich 256 bajtu, prepsani
    // tymz obsahem se tedy nepozna. Ma vlastni vlakno, aby na disk necekala
    // logika; next smi volat jen jedno vlakno (logika).
    class CommandFile
    {
        static constexpr std::chrono::milliseconds kInterval{ 100 };
        static constexpr size_t kCompared = 256;

        std::filesystem::path path;
        Core::SpscQueue<std::string> lines{ 256 };
        std::mutex mutex;                 // jen pro spanek vlakna
        std::condition_variable_any wake;
        std::jthread thread;              // posledni: konci a pripoji se jako prvni

        // Je to porad ten soubor, ze ktereho se precetlo position bajtu?
        static bool stillStartsWith(std::ifstream& file, std::streamoff position, const std::string& beginning)
        {
            if (std::streamoff(file.tellg()) < position)
            {
                return false;
            }
            char now[kCompared];
            file.seekg(0);
            file.read(now, std::streamsize(beginning.size()));
            return std::string_view(now, size_t(file.gcount())) == beginning;
        }

        void read(std::stop_token stop)
        {
            LineSplitter splitter;
            std::streamoff position = 0;
            std::string beginning;   // prvni precteny kus, nejvys kCompared bajtu
            const auto pause = [&]
            {
                std::unique_lock lock(mutex);
                wake.wait_for(lock, stop, kInterval, [] { return false; });
            };
            while (!stop.stop_requested())
            {
                std::ifstream file(path, std::ios::binary | std::ios::ate);
                if (file && !stillStartsWith(file, position, beginning))
                {
                    position = 0;
                    beginning.clear();
                    splitter.reset();
                }
                file.seekg(position);
                char block[4096];
                while (file && !stop.stop_requested())
                {
                    file.read(block, sizeof(block));
                    const std::streamsize count = file.gcount();
                    const std::string_view text(block, size_t(count));
                    beginning += text.substr(0, kCompared - beginning.size());
                    position += count;
                    splitter.add(text, [&](std::string line)
                    {
                        while (!lines.tryPush(line) && !stop.stop_requested())
                        {
                            pause();   // logika nestiha, radek se nezahodi
                        }
                    });
                }
                pause();
            }
        }

    public:

        explicit CommandFile(std::filesystem::path file)
            : path(std::move(file))
            , thread([this](std::stop_token stop)
            {
                try
                {
                    read(stop);
                }
                catch (const std::exception& error)
                {
                    Core::Log::error("soubor s prikazy se prestal cist: %s", error.what());
                }
            })
        {
        }

        CommandFile(const CommandFile&) = delete;
        CommandFile& operator=(const CommandFile&) = delete;

        // Dalsi radek v poradi; false = zadny neceka.
        bool next(std::string& line) noexcept
        {
            return lines.tryPop(line);
        }
    };

}
