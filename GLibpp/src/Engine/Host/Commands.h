#pragma once

#include "Contract.h"
#include "Log.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace GLibpp::Host
{

    // Prikazy konzole (backlog Funkce-77). Hra je zapise ve sve funkci
    // registerCommands (GameLogic.h); spousti je vlakno logiky na zacatku
    // kroku, takze smeji menit stav hry primo.

    // Prikaz se pise jako "<kategorie> <co> <parametry>": "set hour 22", "show
    // hour", "save screenshot night"; jednoslovne jsou jen "clear" a "quit".
    // Jmena jsou anglicky, popisy v reci uzivatele.

    // Slova za jmenem prikazu. Oddeluji se mezerami; slovo s mezerami patri do
    // uvozovek. Plati jen behem prikazu.
    class CommandArguments
    {
        std::vector<std::string> words;

    public:

        CommandArguments() = default;

        explicit CommandArguments(std::vector<std::string>&& words) : words(std::move(words)) {}

        size_t count() const noexcept
        {
            return words.size();
        }

        // Slovo na miste index, prazdne kdyz chybi.
        std::string_view text(size_t index) const noexcept
        {
            return index < words.size() ? std::string_view(words[index]) : std::string_view();
        }

        // Precte cele slovo jako cislo (desetinna tecka i carka). false = slovo
        // chybi, neni cislo, do typu se nevejde nebo neni konecne; value se pak nezmeni.
        template <typename Number>
            requires std::is_arithmetic_v<Number> && (!std::same_as<Number, bool>)
        bool number(size_t index, Number& value) const
        {
            std::string word(text(index));
            for (char& c : word)
            {
                c = c == ',' ? '.' : c;
            }
            const char* const first = word.data() + (word.starts_with('+') ? 1 : 0);
            const char* const last = word.data() + word.size();
            Number read{};
            const std::from_chars_result result = std::from_chars(first, last, read);
            if (first == last || result.ec != std::errc() || result.ptr != last)
            {
                return false;
            }
            if constexpr (std::is_floating_point_v<Number>)
            {
                if (!std::isfinite(read))
                {
                    return false;
                }
            }
            value = read;
            return true;
        }

        // Zapnuto nebo vypnuto: on, true, 1 / off, false, 0.
        bool flag(size_t index, bool& value) const noexcept
        {
            const std::string_view word = text(index);
            for (const std::string_view yes : { "on", "true", "1" })
            {
                if (word == yes)
                {
                    value = true;
                    return true;
                }
            }
            for (const std::string_view no : { "off", "false", "0" })
            {
                if (word == no)
                {
                    value = false;
                    return true;
                }
            }
            return false;
        }
    };

    // Kam prikaz pise odpoved.
    class CommandOutput
    {
        std::string written;

    public:

        // Jeden nebo vic radku textu v UTF-8.
        void print(std::string_view line)
        {
            written.append(line);
            written.push_back('\n');
        }

        const std::string& text() const noexcept
        {
            return written;
        }
    };

    // Rozdeli radek na slova; prvni je jmeno prikazu.
    inline std::vector<std::string> splitCommandLine(std::string_view line)
    {
        std::vector<std::string> words;
        bool inWord = false;
        bool quoted = false;
        for (const char c : line)
        {
            if (c == '"')
            {
                quoted = !quoted;
                if (!inWord)
                {
                    words.emplace_back();   // i prazdne uvozovky jsou slovo
                }
                inWord = true;
                continue;
            }
            const bool separator = (c == ' ' || c == '\t') && !quoted;
            if (separator)
            {
                inWord = false;
                continue;
            }
            if (!inWord)
            {
                words.emplace_back();
                inWord = true;
            }
            words.back().push_back(c);
        }
        return words;
    }

    // Co o prikazu vi napoveda a doplnovani.
    struct CommandInfo
    {
        std::string name;                   // slova oddelena mezerou: "save screenshot"
        std::string parameters;             // napr. "x y z", nepovinne v hranatych zavorkach
        std::string description;            // jedna veta
        std::vector<std::string> choices;   // co nabidnout jako prvni parametr; nic = nenabizet
    };

    // Jedna moznost, jak pokracovat v psani, nebo radek napovedy.
    struct CommandHintLine
    {
        std::string text;
        std::string description;
    };

    // Napoveda k rozepsanemu radku.
    struct CommandHint
    {
        std::vector<CommandHintLine> lines;
        std::string completed;   // radek po doplneni (Tab); stejny, kdyz neni co doplnit
    };

    // Prikazy hry nad jejim stavem World (Game::Simulation, jinak Game::State).
    // Plni se jednou pri startu, pak ji cte jen vlakno logiky.
    template <typename World>
    class CommandTable
    {
    public:

        // Vyjimka z techto funkci je vyjimka hry: ukonci beh jako vyjimka z update.
        using Handler = std::function<void(World& world, const CommandArguments& arguments, CommandOutput& out)>;
        using ShowValue = std::function<std::string(World& world)>;
        using SetValue = std::function<bool(World& world, const CommandArguments& arguments)>;

    private:

        struct Entry
        {
            CommandInfo info;
            std::vector<std::string> path;   // slova jmena
            Handler handler;
            ShowValue current;               // u "set ...": soucasna hodnota do napovedy
            bool listed = true;              // vypsat v "show help"?
        };

        std::vector<Entry> entries;
        std::vector<CommandHintLine> categories;

        template <typename Value>
        static std::string written(const Value& value)
        {
            if constexpr (std::same_as<Value, bool>)
            {
                return value ? "on" : "off";
            }
            else if constexpr (std::same_as<Value, std::string>)
            {
                return value;
            }
            else
            {
                char text[64];
                const std::to_chars_result result = std::to_chars(text, text + sizeof(text), value);
                return std::string(text, result.ptr);
            }
        }

        // Zacina words slovy path?
        static bool startsWith(const std::vector<std::string>& words, const std::vector<std::string>& path)
        {
            return words.size() >= path.size() && std::equal(path.begin(), path.end(), words.begin());
        }

        // Prikaz, jehoz jmenem words zacina; pri vic shodach ten s delsim jmenem.
        const Entry* entryFor(const std::vector<std::string>& words) const
        {
            const Entry* best = nullptr;
            for (const Entry& entry : entries)
            {
                if (startsWith(words, entry.path) && (!best || entry.path.size() > best->path.size()))
                {
                    best = &entry;
                }
            }
            return best;
        }

        // Slova, kterymi jde po words pokracovat a ktera zacinaji na beginning.
        std::vector<CommandHintLine> nextWords(const std::vector<std::string>& words, std::string_view beginning) const
        {
            std::vector<CommandHintLine> found;
            for (const Entry& entry : entries)
            {
                if (entry.path.size() <= words.size() || !startsWith(entry.path, words))
                {
                    continue;
                }
                const std::string& word = entry.path[words.size()];
                const auto same = [&word](const CommandHintLine& line) { return line.text == word; };
                if (!word.starts_with(beginning) || std::any_of(found.begin(), found.end(), same))
                {
                    continue;
                }
                const bool complete = entry.path.size() == words.size() + 1;
                std::string description = complete ? entry.info.description : std::string();
                if (words.empty())
                {
                    const auto category = std::find_if(categories.begin(), categories.end(), same);
                    if (category != categories.end())
                    {
                        description = category->description;
                    }
                }
                found.push_back({ word, description });
            }
            return found;
        }

        void insert(Entry entry)
        {
            entry.path = splitCommandLine(entry.info.name);
            const auto same = [&entry](const Entry& other) { return other.path == entry.path; };
            const bool taken = std::any_of(entries.begin(), entries.end(), same);
            if (entry.path.empty() || !entry.handler || taken)
            {
                Core::Log::error("konzole: prikaz '%s' nejde pridat (jmeno je prazdne nebo uz existuje, nebo chybi funkce)",
                                 entry.info.name.c_str());
                GLIBPP_CONTRACT_ASSERT(false, "neplatny prikaz konzole - viz hlaseni (Core::Log)");
                return;
            }
            entries.push_back(std::move(entry));
        }

    public:

        // Prida prikaz. Prazdne nebo uz pouzite jmeno a chybejici handler je
        // chyba programatora: v Debug assert, v Release se nahlasi a neprida.
        void add(CommandInfo info, Handler handler)
        {
            insert(Entry{ .info = std::move(info), .handler = std::move(handler) });
        }

        // Popis prvniho slova v napovede; "set", "show" a "save" popisuje engine.
        void describeCategory(std::string word, std::string description)
        {
            categories.push_back({ std::move(word), std::move(description) });
        }

        // Nastaveni: prikazy "set <name> <parametry>" a "show <name>".
        //   show(world)             soucasna hodnota jako text
        //   set(world, arguments)   zmeni ji; false = argumenty nesedi, uzivatel
        //                           dostane info.parameters
        void addSetting(CommandInfo info, ShowValue show, SetValue set)
        {
            const std::string name = info.name;
            const std::string parameters = info.parameters;
            const auto print = [name, show](World& world, CommandOutput& out)
            {
                out.print(name + " = " + show(world));
            };
            CommandInfo showInfo{ .name = "show " + name, .description = info.description };
            info.name = "set " + name;
            insert(Entry{
                .info = std::move(info),
                .handler = [print, set, parameters](World& world, const CommandArguments& arguments, CommandOutput& out)
                {
                    if (!set(world, arguments))
                    {
                        out.print("čekám: " + parameters);
                        return;
                    }
                    print(world, out);
                },
                .current = show,
            });
            insert(Entry{
                .info = std::move(showInfo),
                .handler = [print, name](World& world, const CommandArguments& arguments, CommandOutput& out)
                {
                    if (arguments.count() > 0)
                    {
                        out.print("show jen vypisuje, změníš to takhle: set " + name + " " + std::string(arguments.text(0)));
                        return;
                    }
                    print(world, out);
                },
                .listed = false,
            });
        }

        // Nastaveni, ktere je primo cislo, bool (on / off) nebo std::string:
        // access(world) na ne vrati odkaz. smallest a largest jsou povolene
        // meze cisla.
        template <typename Access>
        void addVariable(std::string name, std::string description, Access access,
                         double smallest = -std::numeric_limits<double>::infinity(),
                         double largest = std::numeric_limits<double>::infinity())
        {
            using Reference = decltype(access(std::declval<World&>()));
            using Value = std::remove_cvref_t<Reference>;
            static_assert(std::is_lvalue_reference_v<Reference>, "access musi vratit odkaz na hodnotu");
            CommandInfo info{ .name = std::move(name), .description = std::move(description) };
            if constexpr (std::same_as<Value, bool>)
            {
                info.parameters = "on | off";
                info.choices = { "on", "off" };
            }
            else if constexpr (std::same_as<Value, std::string>)
            {
                info.parameters = "text";
            }
            else
            {
                const bool limited = std::isfinite(smallest) && std::isfinite(largest);
                info.parameters = limited ? "číslo " + written(smallest) + " až " + written(largest) : "číslo";
            }
            const auto show = [access](World& world) { return written<Value>(access(world)); };
            const auto set = [access, smallest, largest](World& world, const CommandArguments& arguments)
            {
                if (arguments.count() != 1)
                {
                    return false;
                }
                Value& value = access(world);
                if constexpr (std::same_as<Value, bool>)
                {
                    return arguments.flag(0, value);
                }
                else if constexpr (std::same_as<Value, std::string>)
                {
                    value = arguments.text(0);
                    return true;
                }
                else
                {
                    Value wanted{};
                    if (!arguments.number(0, wanted) || double(wanted) < smallest || double(wanted) > largest)
                    {
                        return false;
                    }
                    value = wanted;
                    return true;
                }
            };
            addSetting(std::move(info), show, set);
        }

        // Vypise prikazy, jejichz jmeno zacina slovy beginning (prazdne = vsechny).
        void help(const std::vector<std::string>& beginning, CommandOutput& out) const
        {
            bool found = false;
            for (const Entry& entry : entries)
            {
                if ((!entry.listed && beginning.empty()) || !startsWith(entry.path, beginning))
                {
                    continue;
                }
                found = true;
                const std::string parameters = entry.info.parameters.empty() ? "" : " <" + entry.info.parameters + ">";
                out.print("  " + entry.info.name + parameters + " – " + entry.info.description);
            }
            if (!found)
            {
                out.print("takový příkaz není");
            }
        }

        // Provede radek; neznamy nebo nedokonceny vypise, jak pokracovat.
        void run(World& world, std::string_view line, CommandOutput& out) const
        {
            std::vector<std::string> words = splitCommandLine(line);
            if (words.empty())
            {
                return;
            }
            const Entry* const entry = entryFor(words);
            if (entry)
            {
                words.erase(words.begin(), words.begin() + ptrdiff_t(entry->path.size()));
                entry->handler(world, CommandArguments(std::move(words)), out);
                return;
            }
            std::string continuations;
            for (const CommandHintLine& next : nextWords(words, {}))
            {
                continuations += " " + next.text;
            }
            out.print(continuations.empty() ? "takový příkaz není, seznam vypíše show help" : "pokračuj:" + continuations);
        }

        // Napoveda k rozepsanemu radku: jak pokracovat, a u hotoveho jmena
        // prikazu jeho parametry, popis a soucasna hodnota.
        CommandHint hint(World& world, std::string_view line) const
        {
            std::vector<std::string> words = splitCommandLine(line);
            const bool betweenWords = line.empty() || line.back() == ' ' || line.back() == '\t';
            std::string beginning;   // rozepsane posledni slovo
            if (!betweenWords && !words.empty())
            {
                beginning = words.back();
                words.pop_back();
            }

            CommandHint hint;
            hint.completed = line;
            const Entry* const entry = entryFor(words);
            std::vector<CommandHintLine> options = nextWords(words, beginning);
            if (entry)
            {
                hint.lines.push_back({ entry->info.name, entry->info.parameters });
                hint.lines.push_back({ "", entry->info.description });
                if (entry->current)
                {
                    hint.lines.push_back({ "", "teď " + entry->current(world) });
                }
                if (words.size() == entry->path.size())
                {
                    for (const std::string& choice : entry->info.choices)
                    {
                        if (choice.starts_with(beginning))
                        {
                            options.push_back({ choice, "" });
                        }
                    }
                }
            }
            if (!options.empty())
            {
                hint.completed = completedLine(line, beginning, options);
            }
            hint.lines.insert(hint.lines.end(), options.begin(), options.end());
            return hint;
        }

    private:

        // Doplni rozepsane slovo, jak daleko je jednoznacne; jedinou moznost i s mezerou za ni.
        static std::string completedLine(std::string_view line, const std::string& beginning,
                                         const std::vector<CommandHintLine>& options)
        {
            std::string common = options.front().text;
            for (const CommandHintLine& option : options)
            {
                const auto difference = std::mismatch(common.begin(), common.end(), option.text.begin(), option.text.end());
                common.erase(difference.first, common.end());
            }
            // necht nezustane pul znaku UTF-8
            while (!common.empty() && options.size() > 1 && (static_cast<unsigned char>(common.back()) & 0x80) != 0)
            {
                common.pop_back();
            }
            const bool plain = line.ends_with(beginning) && common.find_first_of(" \t") == std::string::npos;
            if (!plain || common.size() < beginning.size())
            {
                return std::string(line);   // slovo v uvozovkach dopise uzivatel sam
            }
            std::string completed(line.substr(0, line.size() - beginning.size()));
            completed += common;
            if (options.size() == 1)
            {
                completed += ' ';
            }
            return completed;
        }
    };

}
