#pragma once

#include "Log.h"
#include "Utf8.h"
#include "SpscQueue.h"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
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

    // Jeden radek souboru s prikazy.
    struct CommandLine
    {
        uint32_t number = 0;   // od 1, pocitaji se i prazdne
        std::string text;
        bool readable = true;  // false = radek neni UTF-8 a text je prazdny
    };

    // Rozdeluje prichozi text na radky; nedopsany radek pocka na zbytek.
    class LineSplitter
    {
        std::string unfinished;
        uint32_t finished = 0;   // kolik radku uz skoncilo
        bool foundOther = false;

    public:

        // Zacne se cist jiny obsah od zacatku; nedopsany radek se zahodi.
        void reset() noexcept
        {
            unfinished.clear();
            finished = 0;
            foundOther = false;
        }

        // Byly v textu radky, ktere nejsou UTF-8? Nejspis je soubor
        // v UTF-16 (pise ho "> soubor" ve Windows PowerShellu) nebo v ANSI.
        bool notText() const noexcept
        {
            return foundOther;
        }

        // onLine(CommandLine) pro kazdy dokonceny neprazdny radek, i necitelny (readable = false); konec \r a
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
                ++finished;
                if (finished == 1 && line.starts_with("\xEF\xBB\xBF"))
                {
                    line.erase(0, 3);
                }
                if (!line.empty() && line.back() == '\r')
                {
                    line.pop_back();
                }
                const bool readable = line.find('\0') == std::string::npos && Core::isUtf8(line);
                foundOther = foundOther || !readable;
                if (!line.empty())
                {
                    onLine(CommandLine{
                        .number = finished,
                        .text = readable ? std::move(line) : std::string(),
                        .readable = readable,
                    });
                }
            }
        }
    };

    // Cte prikazy konzole ze souboru, do ktereho jiny program postupne
    // pripisuje (ConsoleSettings::commandFile): co v nem uz je, i co pribude.
    // Soubor muze vzniknout az za behu; kdyz ho nekdo prepise, cte se znovu
    // od zacatku. Prepsani se pozna podle delky a prvnich 256 bajtu, prepsani
    // tymz obsahem se tedy nepozna. Ma vlastni vlakno, aby na disk necekala
    // logika; next a answer smi volat jen jedno vlakno (logika). Posledni radek
    // se provede, az za nim bude konec radku.
    //
    // Odpovedi pise do souboru vedle, se jmenem prodlouzenym o ".answers":
    //     12: hour = 22.00
    //     12 ok
    // Kazdy radek vypisu ma pred sebou cislo radku prikazu a dvojtecku, na konci
    // je "<cislo> ok" nebo "<cislo> failed", az kdyz je prikaz opravdu hotovy
    // (snimek na disku, backend vymeneny). Soubor zacina prazdny pri startu a po prepsani souboru
    // s prikazy.
    class CommandFile
    {
        static constexpr std::chrono::milliseconds kInterval{ 100 };
        static constexpr size_t kCompared = 256;

        std::filesystem::path path;
        Core::SpscQueue<CommandLine> lines{ 256 };
        Core::SpscQueue<std::string> answers{ 256 };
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

        void writeAnswers(std::ofstream& file)
        {
            if (!file.is_open())
            {
                openAnswers(file);   // slozka mohla vzniknout az za behu
            }
            std::string answer;
            bool any = false;
            while (answers.tryPop(answer))
            {
                file << answer;
                any = true;
            }
            if (any)
            {
                file.flush();
            }
        }

        void openAnswers(std::ofstream& file) const
        {
            std::filesystem::path answersPath = path;
            answersPath += ".answers";
            file.close();
            file.clear();
            file.open(answersPath, std::ios::binary | std::ios::trunc);
        }

        void read(std::stop_token stop)
        {
            std::ofstream answersFile;
            openAnswers(answersFile);
            if (!answersFile)
            {
                Core::Log::warning("odpovedi na prikazy nejde zapisovat vedle souboru s prikazy");
            }
            bool notTextReported = false;
            LineSplitter splitter;
            std::streamoff position = 0;
            std::string beginning;   // prvni precteny kus, nejvys kCompared bajtu
            const auto pause = [&]
            {
                std::unique_lock lock(mutex);
                wake.wait_for(lock, stop, kInterval, [] { return false; });
                writeAnswers(answersFile);
            };
            while (!stop.stop_requested())
            {
                std::ifstream file(path, std::ios::binary | std::ios::ate);
                if (file && !stillStartsWith(file, position, beginning))
                {
                    position = 0;
                    beginning.clear();
                    splitter.reset();
                    openAnswers(answersFile);   // radky se cisluji znovu od 1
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
                    splitter.add(text, [&](CommandLine line)
                    {
                        while (!lines.tryPush(line) && !stop.stop_requested())
                        {
                            pause();   // logika nestiha, radek se nezahodi
                        }
                    });
                }
                if (splitter.notText() && !std::exchange(notTextReported, true))
                {
                    Core::Log::warning("soubor s prikazy neni cely v UTF-8, radky v jinem kodovani se neprovedou");
                }
                pause();
            }
            writeAnswers(answersFile);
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
        bool next(CommandLine& line) noexcept
        {
            return lines.tryPop(line);
        }

        // Odpoved k zapsani, cele radky. Kdyz disk nestiha, zahodi se a ohlasi.
        void answer(std::string text)
        {
            if (!answers.tryPush(text))
            {
                Core::Log::warning("odpoved na prikaz se nezapsala, disk nestiha");
            }
        }
    };

}
