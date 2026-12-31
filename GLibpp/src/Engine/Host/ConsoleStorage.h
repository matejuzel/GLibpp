#pragma once

#include "CommandFile.h"
#include "Log.h"
#include "Utf8Path.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace GLibpp::Host
{

    // Co si konzole pamatuje na disku (ConsoleSettings::folder): textove soubory
    // UTF-8 s prikazy, jeden na radku. Cte a pise kratke soubory primo na
    // vlakne logiky, ale jen kdyz o to uzivatel pozada. Prazdna slozka = neuklada
    // se nic. Selhani hlasi navratova hodnota, nic nevyhazuje.
    class ConsoleStorage
    {
        std::filesystem::path folder;
        bool failureReported = false;

    public:

        explicit ConsoleStorage(std::filesystem::path folder) : folder(std::move(folder)) {}

        // Jmeno, ktere smi uzivatel dat souboru: pismena bez diakritiky, cislice, pomlcka a podtrzitko.
        static bool isFileName(std::string_view name) noexcept
        {
            for (const char c : name)
            {
                const bool letterOrDigit = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
                if (!letterOrDigit && c != '-' && c != '_')
                {
                    return false;
                }
            }
            return !name.empty();
        }

        bool enabled() const noexcept
        {
            return !folder.empty();
        }

        static void putAside(const std::filesystem::path& file)
        {
            std::error_code error;
            std::filesystem::path aside = file;
            aside += ".bak";
            for (int copy = 2; std::filesystem::exists(aside, error); ++copy)
            {
                aside = file;
                aside += "_" + std::to_string(copy) + ".bak";
            }
            std::filesystem::rename(file, aside, error);
            if (!error)
            {
                Core::Log::warning("konzole: soubor je ted %s", Core::pathToUtf8(aside).c_str());
            }
        }

        // Neprazdne radky souboru; nullopt = nejde precist, nebo neni cely v UTF-8.
        static std::optional<std::vector<std::string>> read(const std::filesystem::path& file)
        {
            std::ifstream in(file, std::ios::binary);
            if (!in)
            {
                return std::nullopt;
            }
            std::string text{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
            text += '\n';   // posledni radek ho mit nemusi
            std::vector<std::string> lines;
            LineSplitter splitter;
            splitter.add(text, [&lines](CommandLine line) { lines.push_back(std::move(line.text)); });
            if (splitter.notText())
            {
                return std::nullopt;
            }
            return lines;
        }

        std::filesystem::path path(std::string_view name) const
        {
            return folder / Core::pathFromUtf8(std::string(name));
        }

        // Chybejici soubor je prazdny. Necitelny taky, ohlasi se a dostane priponu
        // .bak, aby ho pristi save neprepsalo.
        std::vector<std::string> load(std::string_view name) const
        {
            std::error_code ignored;
            if (!enabled() || !std::filesystem::exists(path(name), ignored))
            {
                return {};
            }
            const std::optional<std::vector<std::string>> lines = read(path(name));
            if (!lines)
            {
                Core::Log::warning("konzole: soubor %s nejde precist jako UTF-8", Core::pathToUtf8(path(name)).c_str());
                putAside(path(name));
                return {};
            }
            return *lines;
        }

        // Prepise soubor (append = prida na konec); slozku zalozi.
        bool save(std::string_view name, const std::vector<std::string>& lines, bool append = false)
        {
            if (!enabled())
            {
                return false;
            }
            const std::filesystem::path file = path(name);
            std::error_code ignored;
            std::filesystem::create_directories(file.parent_path(), ignored);
            std::ofstream out(file, std::ios::binary | (append ? std::ios::app : std::ios::trunc));
            for (const std::string& line : lines)
            {
                out << line << '\n';
            }
            out.flush();
            const bool saved = bool(out);
            if (!saved && !failureReported)
            {
                Core::Log::warning("konzole: soubor %s nejde zapsat", Core::pathToUtf8(file).c_str());
            }
            failureReported = !saved;   // z rady selhani se hlasi jen prvni
            return saved;
        }

        // Jmena souboru <name>.txt v podslozce, podle abecedy.
        std::vector<std::string> names(std::string_view subfolder) const
        {
            std::vector<std::string> found;
            std::error_code error;
            if (enabled())
            {
                std::filesystem::directory_iterator entry(path(subfolder), error);
                for (; !error && entry != std::filesystem::directory_iterator(); entry.increment(error))
                {
                    if (entry->path().extension() == ".txt")
                    {
                        found.push_back(Core::pathToUtf8(entry->path().stem()));
                    }
                }
            }
            std::sort(found.begin(), found.end());
            return found;
        }
    };

}
