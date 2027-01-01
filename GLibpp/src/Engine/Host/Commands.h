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
#include <iterator>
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
    // hour", "save screenshot night"; par je jednoslovnych ("clear", "quit").
    // Vic prikazu na radku oddeluje "&&": dalsi se provede, jen kdyz se predchozi povedl.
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

    private:

        // Horni rada ceske klavesnice bez Shiftu pise misto cislic "+ěščřžýáíé".
        // Slovo slozene jen z nich (a z carky, tecky a minusu) se cte jako cislice.
        static std::string withoutCzechDigits(std::string_view word)
        {
            constexpr std::string_view kDigits[] = { "é", "+", "ě", "š", "č", "ř", "ž", "ý", "á", "í" };
            std::string digits;
            size_t position = 0;
            while (position < word.size())
            {
                const char c = word[position];
                if (c == ',' || c == '.' || c == '-')
                {
                    digits.push_back(c);
                    ++position;
                    continue;
                }
                size_t digit = 0;
                while (digit < 10 && !word.substr(position).starts_with(kDigits[digit]))
                {
                    ++digit;
                }
                if (digit == 10)
                {
                    return std::string(word);
                }
                digits.push_back(char('0' + digit));
                position += kDigits[digit].size();
            }
            return digits;
        }

    public:

        // Precte cele slovo jako cislo (desetinna tecka i carka, i cislice
        // napsane ceskou klavesnici bez Shiftu). false = slovo
        // chybi, neni cislo, do typu se nevejde nebo neni konecne; value se pak nezmeni.
        template <typename Number>
            requires std::is_arithmetic_v<Number> && (!std::same_as<Number, bool>)
        bool number(size_t index, Number& value) const
        {
            std::string word = withoutCzechDigits(text(index));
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

        // Zapnuto nebo vypnuto: on, true, 1 / off, false, 0; toggle = opak
        // toho, co je ve value. Jine slovo: false a value zustane.
        bool flag(size_t index, bool& value) const noexcept
        {
            const std::string word = withoutCzechDigits(text(index));   // i "+" a "é" misto 1 a 0
            if (word == "toggle")
            {
                value = !value;
                return true;
            }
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
        bool unsuccessful = false;

    public:

        // Prikaz se nepovedl a tady je proc. Dalsi prikazy za "&&" se neprovedou.
        void fail(std::string_view reason)
        {
            print(reason);
            unsuccessful = true;
        }

        bool failed() const noexcept
        {
            return unsuccessful;
        }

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

    // Rozdeli radek na prikazy oddelene "&&" (mimo uvozovky). Vzdy aspon jeden.
    inline std::vector<std::string> splitCommands(std::string_view line)
    {
        std::vector<std::string> commands(1);
        bool quoted = false;
        for (size_t i = 0; i < line.size(); ++i)
        {
            if (line[i] == '"')
            {
                quoted = !quoted;
            }
            if (!quoted && line.substr(i).starts_with("&&"))
            {
                commands.emplace_back();
                ++i;
                continue;
            }
            commands.back().push_back(line[i]);
        }
        return commands;
    }

    // Slovo, jak se pise v prikazu: s mezerami nebo prazdne do uvozovek.
    inline std::string quotedWord(std::string_view word)
    {
        const bool needsQuotes = word.empty() || word.find_first_of(" \t&") != std::string_view::npos;
        const std::string_view quote = needsQuotes ? "\"" : "";
        std::string whole(quote);
        whole += word;
        whole += quote;
        return whole;
    }

    // Kolik znaku (bajtu) je treba zmenit, pridat nebo ubrat, aby z a bylo b.
    inline size_t editDistance(std::string_view a, std::string_view b)
    {
        std::vector<size_t> row(b.size() + 1);
        for (size_t j = 0; j <= b.size(); ++j)
        {
            row[j] = j;
        }
        for (size_t i = 1; i <= a.size(); ++i)
        {
            size_t diagonal = row[0];
            row[0] = i;
            for (size_t j = 1; j <= b.size(); ++j)
            {
                const size_t replaced = diagonal + (a[i - 1] == b[j - 1] ? 0 : 1);
                diagonal = row[j];
                row[j] = (std::min)({ replaced, row[j] + 1, row[j - 1] + 1 });
            }
        }
        return row[b.size()];
    }

    // Kde v radku zacina rozepsane posledni slovo (i s uvozovkou); za mezerou
    // nebo v prazdnem radku jeho konec.
    inline size_t lastWordStart(std::string_view line) noexcept
    {
        size_t start = 0;
        bool quoted = false;
        for (size_t i = 0; i < line.size(); ++i)
        {
            if (line[i] == '"')
            {
                quoted = !quoted;
            }
            else if ((line[i] == ' ' || line[i] == '\t') && !quoted)
            {
                start = i + 1;
            }
            else if (line[i] == '&' && !quoted)
            {
                start = i + 1;   // za "&&" zacina dalsi prikaz i bez mezery
            }
        }
        return start;
    }

    // Radek, ve kterem rozepsane slovo nahradi word (s mezerami v uvozovkach), a mezera za nim.
    inline std::string withLastWord(std::string_view line, std::string_view word)
    {
        return std::string(line.substr(0, lastWordStart(line))) + quotedWord(word) + ' ';
    }

    // Co o prikazu vi napoveda a doplnovani.
    struct CommandInfo
    {
        std::string name;                   // slova oddelena mezerou: "save screenshot"
        std::string parameters;             // napr. "<x> <y> [jmeno]", nepovinne v hranatych zavorkach, slova k napsani bez zavorek
        std::string description;            // kratce; dalsi vety jsou videt jen v napovede
        std::vector<std::string> choices;   // co nabidnout jako prvni parametr; nic = nenabizet
        bool partOfView = true;             // nastaveni (addSetting) patri do "save view" a "reset all"
        bool listed = true;                 // ukazat v "show help" a v nabidce prvniho slova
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
        std::vector<CommandHintLine> facts;     // o prikazu, ktery uz je napsany
        std::vector<CommandHintLine> options;   // slova, kterymi jde pokracovat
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
            ShowValue note;                  // a poznamka k ni, viz addSetting
            std::string setting;             // u "set ...": jmeno nastaveni bez "set"
        };

        std::vector<Entry> entries;
        std::vector<CommandHintLine> categories;
        std::vector<CommandHintLine> keys;   // describeKey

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
                const bool hidden = words.empty() && !entry.info.listed;
                if (hidden || entry.path.size() <= words.size() || !startsWith(entry.path, words))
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

        // Moznost nejblizsi preklepu; prazdne = zadna neni dost podobna.
        static std::string nearest(std::string_view word, const std::vector<CommandHintLine>& options)
        {
            std::string best;
            size_t bestDistance = (std::min)(size_t(3), word.size());   // nejvys dva preklepy
            for (const CommandHintLine& option : options)
            {
                const size_t distance = option.text.starts_with(word) ? 1 : editDistance(word, option.text);
                if (distance < bestDistance)
                {
                    bestDistance = distance;
                    best = option.text;
                }
            }
            return best;
        }

        // Proc words neni prikaz a jak dal.
        std::string explain(const std::vector<std::string>& words) const
        {
            std::vector<std::string> known = words;
            std::vector<CommandHintLine> options = nextWords(known, {});
            while (options.empty() && !known.empty())
            {
                known.pop_back();
                options = nextWords(known, {});
            }
            std::string text;
            if (known.size() < words.size())
            {
                const std::string& unknown = words[known.size()];
                const std::string similar = nearest(unknown, options);
                text = "„" + unknown + "“ neznám" + (similar.empty() ? "" : ", nemyslíš " + similar + "?");
            }
            if (known.empty())
            {
                return text + (text.empty() ? "" : "; ") + "seznam vypíše show help";
            }
            text += text.empty() ? "pokračuj:" : "; pokračuj:";
            for (const CommandHintLine& option : options)
            {
                text += " " + option.text;
            }
            return text;
        }

        // Pro hledani v napovede: mala pismena bez ceske diakritiky.
        static std::string searchable(std::string_view text)
        {
            constexpr std::pair<std::string_view, char> kLetters[] = {
                { "á", 'a' }, { "č", 'c' }, { "ď", 'd' }, { "é", 'e' }, { "ě", 'e' }, { "í", 'i' }, { "ň", 'n' }, { "ó", 'o' },
                { "ř", 'r' }, { "š", 's' }, { "ť", 't' }, { "ú", 'u' }, { "ů", 'u' }, { "ý", 'y' }, { "ž", 'z' },
            };
            std::string result;
            for (size_t i = 0; i < text.size(); ++i)
            {
                const auto matches = [&](const auto& letter) { return text.substr(i).starts_with(letter.first); };
                const auto accented = std::find_if(std::begin(kLetters), std::end(kLetters), matches);
                if (accented != std::end(kLetters))
                {
                    result.push_back(accented->second);
                    i += accented->first.size() - 1;
                    continue;
                }
                const char character = text[i];
                const bool capital = character >= 'A' && character <= 'Z';
                result.push_back(capital ? char(character - 'A' + 'a') : character);
            }
            return result;
        }

        static void printHelp(const Entry& entry, CommandOutput& out)
        {
            const std::string parameters = entry.info.parameters.empty() ? "" : " " + entry.info.parameters;
            out.print("  " + entry.info.name + parameters + " – " + entry.info.description);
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

        // Odebere prikaz pridany pres add; false = takovy neni. I z prikazu, ktery prave bezi.
        bool remove(std::string_view name)
        {
            const auto wanted = [name](const Entry& entry) { return entry.info.name == name; };
            return std::erase_if(entries, wanted) > 0;
        }

        // Zacina nejaky prikaz nebo kategorie slovem word?
        bool isTaken(std::string_view word) const
        {
            const auto begins = [word](const Entry& entry) { return entry.path.front() == word; };
            return std::any_of(entries.begin(), entries.end(), begins);
        }

        // Zmeni nabidku parametru prikazu, treba podle souboru na disku.
        void setChoices(std::string_view name, std::vector<std::string> choices)
        {
            for (Entry& entry : entries)
            {
                if (entry.info.name == name)
                {
                    entry.info.choices = std::move(choices);
                    return;
                }
            }
        }

        // visit(name, value, partOfView) pro kazde nastaveni (addSetting) v
        // poradi pridani; "set <name> <value>" hodnotu vrati.
        template <typename Visit>
        void forEachSetting(World& world, Visit&& visit) const
        {
            for (const Entry& entry : entries)
            {
                if (!entry.setting.empty())
                {
                    visit(entry.setting, entry.current(world), entry.info.partOfView);
                }
            }
        }

        // Popis prvniho slova v napovede; "set", "show" a "save" popisuje engine.
        void describeCategory(std::string word, std::string description)
        {
            categories.push_back({ std::move(word), std::move(description) });
        }

        // Klavesa hry pro "show keys", vic jich oddeluje mezera ("W S A D").
        // Jen popis, klavesu dal cte hra sama.
        void describeKey(std::string names, std::string description)
        {
            keys.push_back({ std::move(names), std::move(description) });
        }

        const std::vector<CommandHintLine>& describedKeys() const noexcept
        {
            return keys;
        }

        // Nastaveni: prikazy "set <name> <parametry>" a "show <name>".
        //   show(world)             soucasna hodnota jako text; stejny zapis
        //                           musi prijmout set (reset, save view, copy)
        //   set(world, arguments)   zmeni ji; false = argumenty nesedi, uzivatel
        //                           dostane info.parameters
        //   note(world)             nepovinna: cim se hodnota ted neprojevi;
        //                           prazdny text = nic
        void addSetting(CommandInfo info, ShowValue show, SetValue set, ShowValue note = {})
        {
            const std::string name = info.name;
            const std::string parameters = info.parameters;
            const auto print = [name, show, note](World& world, CommandOutput& out)
            {
                out.print(name + " = " + show(world));
                const std::string remark = note ? note(world) : std::string();
                if (!remark.empty())
                {
                    out.print(remark);
                }
            };
            CommandInfo showInfo{ .name = "show " + name, .description = info.description, .listed = false };
            info.name = "set " + name;
            insert(Entry{
                .info = std::move(info),
                .handler = [print, set, parameters](World& world, const CommandArguments& arguments, CommandOutput& out)
                {
                    if (!set(world, arguments))
                    {
                        out.fail("čekám: " + parameters);
                        return;
                    }
                    print(world, out);
                },
                .current = show,
                .note = note,
                .setting = name,
            });
            insert(Entry{
                .info = std::move(showInfo),
                .handler = [print, name](World& world, const CommandArguments& arguments, CommandOutput& out)
                {
                    if (arguments.count() > 0)
                    {
                        out.fail("show jen vypisuje, změníš to takhle: set " + name + " " + std::string(arguments.text(0)));
                        return;
                    }
                    print(world, out);
                },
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
                info.parameters = "on | off | toggle";
                info.choices = { "on", "off", "toggle" };
            }
            else if constexpr (std::same_as<Value, std::string>)
            {
                info.parameters = "<text>";
            }
            else
            {
                const bool limited = std::isfinite(smallest) && std::isfinite(largest);
                info.parameters = limited ? "<" + written(Value(smallest)) + " až " + written(Value(largest)) + ">" : "<číslo>";
            }
            const auto show = [access](World& world)
            {
                const std::string text = written<Value>(access(world));
                return std::same_as<Value, std::string> ? quotedWord(text) : text;
            };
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

        // Vypise prikazy, jejichz jmeno zacina slovy beginning (prazdne =
        // vsechny); kdyz takovy neni, ty, ktere slova maji kdekoli ve jmenu nebo popisu.
        void help(const std::vector<std::string>& beginning, CommandOutput& out) const
        {
            bool found = false;
            for (const Entry& entry : entries)
            {
                if ((!entry.info.listed && beginning.empty()) || !startsWith(entry.path, beginning))
                {
                    continue;
                }
                found = true;
                printHelp(entry, out);
            }
            std::string wanted;
            for (const std::string& word : beginning)
            {
                wanted += (wanted.empty() ? "" : " ") + searchable(word);
            }
            const bool searching = !found;
            for (const Entry& entry : entries)
            {
                const std::string searched = searchable(entry.info.name + "\n" + entry.info.description);
                if (searching && entry.info.listed && searched.find(wanted) != std::string::npos)
                {
                    printHelp(entry, out);
                    found = true;
                }
            }
            if (!found)
            {
                out.fail("takový příkaz není");
            }
        }

        // Provede jeden prikaz (bez "&&"); neznamy nebo nedokonceny vypise, jak pokracovat.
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
                // preklep v delsim jmene ("set cursor positio 1 2 3") dojde do kratsiho
                const std::string similar = words.size() > entry->path.size()
                    ? nearest(words[entry->path.size()], nextWords(entry->path, {})) : std::string();
                const std::string name = entry->info.name;
                const Handler handler = entry->handler;   // prikaz smi tabulku zmenit
                words.erase(words.begin(), words.begin() + ptrdiff_t(entry->path.size()));
                handler(world, CommandArguments(std::move(words)), out);
                if (out.failed() && !similar.empty())
                {
                    out.print("nemyslíš " + name + " " + similar + "?");
                }
                return;
            }
            out.fail(explain(words));
        }

        // Napoveda k poslednimu prikazu rozepsaneho radku: jak pokracovat, a u hotoveho jmena
        // prikazu jeho parametry, popis a soucasna hodnota. Ta je i u nastaveni v nabidce.
        CommandHint hint(World& world, std::string_view line) const
        {
            std::vector<std::string> words = splitCommandLine(splitCommands(line).back());
            const bool betweenWords = lastWordStart(line) == line.size();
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
            describeCurrentValues(world, words, options);
            if (entry)
            {
                hint.facts.push_back({ entry->info.name, entry->info.parameters });
                hint.facts.push_back({ "", entry->info.description });
                if (entry->current)
                {
                    hint.facts.push_back({ "", "teď " + entry->current(world) });
                }
                const std::string remark = entry->note ? entry->note(world) : std::string();
                if (!remark.empty())
                {
                    hint.facts.push_back({ "", remark });
                }
                if (words.size() == entry->path.size())
                {
                    for (const std::string& choice : entry->info.choices)
                    {
                        if (choice.starts_with(beginning))
                        {
                            const bool isSet = entry->current && entry->current(world) == choice;
                            options.push_back({ choice, isSet ? "teď nastaveno" : "" });
                        }
                    }
                }
            }
            if (!options.empty())
            {
                hint.completed = completedLine(line, beginning, options);
            }
            hint.options = std::move(options);
            return hint;
        }

    private:

        // Pred popis nastaveni, ktere jde z nabidky rovnou vybrat, da jeho soucasnou hodnotu.
        void describeCurrentValues(World& world, const std::vector<std::string>& words, std::vector<CommandHintLine>& options) const
        {
            std::vector<std::string> whole = words;
            whole.emplace_back();
            for (CommandHintLine& option : options)
            {
                whole.back() = option.text;
                const auto named = [&whole](const Entry& entry) { return entry.path == whole; };
                const auto found = std::find_if(entries.begin(), entries.end(), named);
                if (found != entries.end() && found->current)
                {
                    const std::string separator = option.description.empty() ? "" : "; ";
                    option.description = "teď " + found->current(world) + separator + option.description;
                }
            }
        }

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
