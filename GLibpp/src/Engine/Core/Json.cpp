#include "Json.h"

#include "Utf8.h"
#include "Utf8Path.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <fstream>
#include <limits>

namespace GLibpp::Core
{

    namespace
    {

        constexpr int kDeepest = 64;   // vnoreni; hlubsi soubor je chyba, ne pretekly zasobnik

        bool isDigit(char c)
        {
            return c >= '0' && c <= '9';
        }

        // hodnota sestnactkove cislice, -1 = neni to cislice
        int hexDigit(char c)
        {
            if (isDigit(c))
            {
                return c - '0';
            }
            if (c >= 'a' && c <= 'f')
            {
                return c - 'a' + 10;
            }
            if (c >= 'A' && c <= 'F')
            {
                return c - 'A' + 10;
            }
            return -1;
        }

        // Ctyri sestnactkove cislice od position; volajici overil, ze tam jsou.
        char32_t hexUnit(std::string_view text, size_t position)
        {
            char32_t unit = 0;
            for (size_t i = 0; i < 4; ++i)
            {
                unit = unit * 16 + static_cast<char32_t>(hexDigit(text[position + i]));
            }
            return unit;
        }

        void appendUtf8(std::string& out, char32_t code)
        {
            if (code < 0x80)
            {
                out.push_back(static_cast<char>(code));
                return;
            }
            if (code < 0x800)
            {
                out.push_back(static_cast<char>(0xC0 | (code >> 6)));
                out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
                return;
            }
            if (code < 0x10000)
            {
                out.push_back(static_cast<char>(0xE0 | (code >> 12)));
                out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
                return;
            }
            out.push_back(static_cast<char>(0xF0 | (code >> 18)));
            out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
        }

        // "\u" na pozici zpetneho lomitka i s pripadnou druhou polovinou znaku;
        // posune position za ni.
        char32_t unicodeEscape(std::string_view text, size_t& position)
        {
            const char32_t unit = hexUnit(text, position + 2);
            position += 6;
            if (unit < 0xD800 || unit > 0xDFFF)
            {
                return unit;
            }
            const bool pairFollows = unit < 0xDC00 && position + 6 <= text.size()
                && text[position] == '\\' && text[position + 1] == 'u';
            const char32_t second = pairFollows ? hexUnit(text, position + 2) : 0;
            if (second < 0xDC00 || second > 0xDFFF)
            {
                return 0xFFFD;   // osamela polovina
            }
            position += 6;
            return 0x10000 + ((unit - 0xD800) << 10) + (second - 0xDC00);
        }

        char simpleEscape(char c)
        {
            switch (c)
            {
            case 'b': return '\b';
            case 'f': return '\f';
            case 'n': return '\n';
            case 'r': return '\r';
            case 't': return '\t';
            default: return c;   // uvozovky a obe lomitka
            }
        }

    }

    // Jeden pruchod textem; uzly pridava primo do dokumentu.
    class JsonParser
    {
        using Kind = JsonDocument::Kind;
        using Node = JsonDocument::Node;

    public:

        explicit JsonParser(JsonDocument& document)
            : m_document(document)
            , m_begin(document.m_text.data())
            , m_end(m_begin + document.m_text.size())
            , m_at(m_begin)
        {
        }

        void run()
        {
            if (startsWith("\xEF\xBB\xBF"))
            {
                m_at += 3;
            }
            value(0);
            skipSpace();
            if (m_at != m_end)
            {
                throw fail("za koncem hodnoty uz nic byt nesmi");
            }
        }

    private:

        std::runtime_error fail(std::string_view what) const
        {
            return m_document.errorAt(position(), what);
        }

        bool ended() const
        {
            return m_at == m_end;
        }

        size_t position() const
        {
            return static_cast<size_t>(m_at - m_begin);
        }

        // Za koncem textu nulovy znak; std::string ho za poslednim ma, takze se
        // konec nemusi hlidat zvlast.
        char peek() const
        {
            return *m_at;
        }

        bool startsWith(std::string_view expected) const
        {
            return std::string_view(m_at, static_cast<size_t>(m_end - m_at)).starts_with(expected);
        }

        void skipSpace()
        {
            const char* at = m_at;
            while (true)
            {
                while (*at == ' ' || *at == '\n' || *at == '\r' || *at == '\t')
                {
                    ++at;
                }
                if (at[0] != '/' || at[1] != '/')
                {
                    break;
                }
                at = std::find(at, m_end, '\n');
            }
            m_at = at;
        }

        // Zalozi uzel; konec a nasledujici uzel doplni finish.
        size_t start(Kind kind)
        {
            Node& node = m_document.m_nodes.emplace_back();
            node.begin = static_cast<uint32_t>(position());
            node.kind = kind;
            return m_document.m_nodes.size() - 1;
        }

        void finish(size_t index)
        {
            Node& node = m_document.m_nodes[index];
            node.end = static_cast<uint32_t>(position());
            node.next = static_cast<uint32_t>(m_document.m_nodes.size());
        }

        void value(int depth)
        {
            if (depth > kDeepest)
            {
                throw fail("prilis hluboke vnoreni");
            }
            skipSpace();
            const char first = peek();
            if (first == '{')
            {
                object(depth);
            }
            else if (first == '[')
            {
                array(depth);
            }
            else if (first == '"')
            {
                string();
            }
            else if (first == '-' || isDigit(first))
            {
                number();
            }
            else if (!word("true", Kind::Flag, 1.0) && !word("false", Kind::Flag, 0.0) && !word("null", Kind::Null, 0.0))
            {
                throw fail(ended() ? "soubor konci uprostred" : "cekam hodnotu");
            }
        }

        bool word(std::string_view expected, Kind kind, double number)
        {
            if (!startsWith(expected))
            {
                return false;
            }
            const size_t node = start(kind);
            m_document.m_nodes[node].number = number;
            m_at += expected.size();
            finish(node);
            return true;
        }

        // Za hodnotou: carka = true, zaviraci znak = false (a je precteny).
        bool another(char closing)
        {
            skipSpace();
            const char c = peek();
            if (c != ',' && c != closing)
            {
                throw fail(closing == '}' ? "cekam carku nebo }" : "cekam carku nebo ]");
            }
            ++m_at;
            return c == ',';
        }

        void object(int depth)
        {
            const size_t node = start(Kind::Object);
            ++m_at;
            skipSpace();
            bool more = peek() != '}';
            if (!more)
            {
                ++m_at;
            }
            while (more)
            {
                skipSpace();
                if (peek() != '"')
                {
                    throw fail("cekam jmeno v uvozovkach");
                }
                string();
                skipSpace();
                if (peek() != ':')
                {
                    throw fail("cekam dvojtecku");
                }
                ++m_at;
                value(depth + 1);
                more = another('}');
            }
            finish(node);
        }

        void array(int depth)
        {
            const size_t node = start(Kind::Array);
            ++m_at;
            skipSpace();
            bool more = peek() != ']';
            if (!more)
            {
                ++m_at;
            }
            while (more)
            {
                value(depth + 1);
                more = another(']');
            }
            finish(node);
        }

        void string()
        {
            const size_t node = start(Kind::Text);
            bool escaped = false;
            ++m_at;
            while (peek() != '"')
            {
                if (static_cast<unsigned char>(peek()) < 0x20)
                {
                    throw fail("text nema koncovou uvozovku na temze radku");
                }
                if (peek() == '\\')
                {
                    escaped = true;
                    skipEscape();
                }
                else
                {
                    ++m_at;
                }
            }
            ++m_at;
            m_document.m_nodes[node].escaped = escaped;
            finish(node);
        }

        void skipEscape()
        {
            const char kind = ended() ? '\0' : m_at[1];
            if (kind == 'u')
            {
                for (size_t i = 2; i < 6; ++i)
                {
                    if (hexDigit(m_at[i]) < 0)   // za koncem je nula, dal se nedojde
                    {
                        throw fail("za \\u patri ctyri sestnactkove cislice");
                    }
                }
                if (std::string_view(m_at + 2, 4) == "0000")
                {
                    throw fail("nulovy znak v textu byt nesmi");   // jmeno souboru by jim skoncilo
                }
                m_at += 6;
                return;
            }
            if (kind == '\0' || std::string_view("\"\\/bfnrt").find(kind) == std::string_view::npos)
            {
                throw fail("neznamy znak za zpetnym lomitkem (cesty pis s /)");
            }
            m_at += 2;
        }

        void digits()
        {
            if (!isDigit(peek()))
            {
                throw fail("neplatne cislo");
            }
            const char* at = m_at;
            while (*at >= '0' && *at <= '9')
            {
                ++at;
            }
            m_at = at;
        }

        void number()
        {
            const size_t node = start(Kind::Number);
            const char* const begin = m_at;
            if (peek() == '-')
            {
                ++m_at;
            }
            const bool startsWithZero = peek() == '0';
            const char* const firstDigit = m_at;
            digits();
            if (startsWithZero && m_at != firstDigit + 1)
            {
                throw fail("cislo nesmi zacinat nulou");
            }
            if (peek() == '.')
            {
                ++m_at;
                digits();
            }
            if (peek() == 'e' || peek() == 'E')
            {
                ++m_at;
                if (peek() == '+' || peek() == '-')
                {
                    ++m_at;
                }
                digits();
            }
            double parsed = 0.0;
            const std::from_chars_result result =
                std::from_chars(begin, m_at, parsed);
            if (result.ec != std::errc())
            {
                throw fail("cislo je mimo rozsah");
            }
            m_document.m_nodes[node].number = parsed;
            finish(node);
        }

        JsonDocument& m_document;
        const char* m_begin;
        const char* m_end;
        const char* m_at;   // prave cteny znak
    };

    // ---- dokument ----

    JsonDocument::JsonDocument(std::string text, std::string name)
        : m_text(std::move(text))
        , m_name(std::move(name))
    {
        if (m_text.size() >= std::numeric_limits<uint32_t>::max())
        {
            throw std::runtime_error(m_name + ": soubor je vetsi nez 4 GB");
        }
        m_nodes.reserve(m_text.size() / 8);   // odhad: cislo a carka
        JsonParser(*this).run();
    }

    std::shared_ptr<const JsonDocument> JsonDocument::parse(std::string text, std::string name)
    {
        return std::shared_ptr<const JsonDocument>(new JsonDocument(std::move(text), std::move(name)));
    }

    std::shared_ptr<const JsonDocument> JsonDocument::read(const std::filesystem::path& file)
    {
        const std::string name = pathToUtf8(file);
        std::ifstream in(file, std::ios::binary | std::ios::ate);
        if (!in)
        {
            throw std::runtime_error("nelze otevrit " + name);
        }
        const std::streamoff size = in.tellg();
        std::string text(static_cast<size_t>(size), '\0');
        in.seekg(0);
        in.read(text.data(), size);
        if (!in)
        {
            throw std::runtime_error("nelze precist " + name);
        }
        if (!isUtf8(text))
        {
            throw std::runtime_error(name + ": soubor neni v UTF-8");
        }
        return parse(std::move(text), name);
    }

    std::string JsonDocument::textOf(const Node& node) const
    {
        const std::string_view inside = std::string_view(m_text).substr(node.begin + 1, node.end - node.begin - 2);
        if (!node.escaped)
        {
            return std::string(inside);
        }
        std::string text;
        text.reserve(inside.size());
        size_t position = 0;
        while (position < inside.size())
        {
            if (inside[position] != '\\')
            {
                text.push_back(inside[position]);
                ++position;
            }
            else if (inside[position + 1] == 'u')
            {
                appendUtf8(text, unicodeEscape(inside, position));
            }
            else
            {
                text.push_back(simpleEscape(inside[position + 1]));
                position += 2;
            }
        }
        return text;
    }

    bool JsonDocument::textEquals(const Node& node, std::string_view wanted) const
    {
        if (node.escaped)
        {
            return textOf(node) == wanted;
        }
        return std::string_view(m_text).substr(node.begin + 1, node.end - node.begin - 2) == wanted;
    }

    std::runtime_error JsonDocument::errorAt(size_t position, std::string_view what) const
    {
        size_t line = 1;
        for (size_t i = 0; i < position && i < m_text.size(); ++i)
        {
            if (m_text[i] == '\n')
            {
                ++line;
            }
        }
        return std::runtime_error(std::format("{}, radek {}: {}", m_name, line, what));
    }

    std::string JsonDocument::withMembers(const std::vector<std::pair<std::string, std::string>>& changes) const
    {
        const JsonValue object = root();
        std::string out;
        size_t copied = 0;                               // kolik puvodniho textu uz je v out
        size_t lastEnd = m_nodes[0].begin + size_t(1);   // za poslednim clenem, v prazdnem objektu za {
        bool hasMember = false;
        std::vector<bool> replaced(changes.size(), false);
        for (const JsonMember& member : object.members())
        {
            const Node& node = m_nodes[member.value.m_node];
            for (size_t i = 0; i < changes.size(); ++i)
            {
                if (!replaced[i] && changes[i].first == member.name)
                {
                    out.append(m_text, copied, node.begin - copied);
                    out += changes[i].second;
                    copied = node.end;
                    replaced[i] = true;
                    break;
                }
            }
            lastEnd = node.end;
            hasMember = true;
        }
        out.append(m_text, copied, lastEnd - copied);
        for (size_t i = 0; i < changes.size(); ++i)
        {
            if (!replaced[i])
            {
                out += hasMember ? ",\n  " : "\n  ";
                out += jsonText(changes[i].first) + ": " + changes[i].second;
                hasMember = true;
            }
        }
        out.append(m_text, lastEnd);
        return out;
    }

    // ---- hodnota ----

    std::runtime_error JsonValue::error(std::string_view what) const
    {
        return m_document->errorAt(m_document->m_nodes[m_node].begin, what);
    }

    bool JsonValue::isNumber() const
    {
        return m_document->m_nodes[m_node].kind == JsonDocument::Kind::Number;
    }

    bool JsonValue::isText() const
    {
        return m_document->m_nodes[m_node].kind == JsonDocument::Kind::Text;
    }

    bool JsonValue::isArray() const
    {
        return m_document->m_nodes[m_node].kind == JsonDocument::Kind::Array;
    }

    bool JsonValue::isObject() const
    {
        return m_document->m_nodes[m_node].kind == JsonDocument::Kind::Object;
    }

    double JsonValue::number() const
    {
        if (!isNumber())
        {
            throw error("cekam cislo");
        }
        return m_document->m_nodes[m_node].number;
    }

    float JsonValue::real() const
    {
        const double value = number();
        if (std::fabs(value) > std::numeric_limits<float>::max())
        {
            throw error("cislo je mimo rozsah");
        }
        return static_cast<float>(value);
    }

    float JsonValue::realIn(float lowest, float highest) const
    {
        const float value = real();
        if (value < lowest || value > highest)
        {
            throw error(std::format("cekam cislo od {} do {}", lowest, highest));
        }
        return value;
    }

    uint32_t JsonValue::wholeIn(uint32_t lowest, uint32_t highest) const
    {
        const double value = number();
        if (value < double(lowest) || value > double(highest) || value != std::floor(value))
        {
            throw error(std::format("cekam cele cislo od {} do {}", lowest, highest));
        }
        return static_cast<uint32_t>(value);
    }

    bool JsonValue::flag() const
    {
        const JsonDocument::Node& node = m_document->m_nodes[m_node];
        if (node.kind != JsonDocument::Kind::Flag)
        {
            throw error("cekam true nebo false");
        }
        return node.number != 0.0;
    }

    std::string JsonValue::text() const
    {
        if (!isText())
        {
            throw error("cekam text v uvozovkach");
        }
        return m_document->textOf(m_document->m_nodes[m_node]);
    }

    void JsonValue::reals(std::span<float> out) const
    {
        size_t count = 0;
        for (const JsonValue item : items())
        {
            if (count < out.size())
            {
                out[count] = item.real();
            }
            ++count;
        }
        if (count != out.size())
        {
            throw error(std::format("cekam {} cisel v []", out.size()));
        }
    }

    JsonItems JsonValue::items() const
    {
        if (!isArray())
        {
            throw error("cekam seznam v []");
        }
        return JsonItems(*this);
    }

    JsonMembers JsonValue::members() const
    {
        if (!isObject())
        {
            throw error("cekam objekt v {}");
        }
        return JsonMembers(*this);
    }

    JsonValue JsonValue::find(std::string_view name) const
    {
        if (!isObject())
        {
            throw error("cekam objekt v {}");
        }
        const std::vector<JsonDocument::Node>& nodes = m_document->m_nodes;
        uint32_t key = m_node + 1;
        while (key != nodes[m_node].next)
        {
            if (m_document->textEquals(nodes[key], name))
            {
                return JsonValue(*m_document, key + 1);
            }
            key = nodes[key + 1].next;
        }
        return JsonValue();
    }

    JsonValue JsonValue::required(std::string_view name) const
    {
        const JsonValue found = find(name);
        if (!found)
        {
            throw error(std::format("chybi \"{}\"", name));
        }
        return found;
    }

    std::string_view JsonValue::source() const
    {
        const JsonDocument::Node& node = m_document->m_nodes[m_node];
        return std::string_view(m_document->m_text).substr(node.begin, node.end - node.begin);
    }

    // ---- zapis ----

    std::string jsonText(std::string_view text)
    {
        std::string out = "\"";
        size_t position = 0;
        while (position < text.size())
        {
            const char32_t code = nextCharacter(text, position);
            if (code == '"' || code == '\\')
            {
                out.push_back('\\');
                out.push_back(static_cast<char>(code));
            }
            else if (code < 0x20)
            {
                out += std::format("\\u{:04x}", static_cast<uint32_t>(code));
            }
            else
            {
                appendUtf8(out, code);
            }
        }
        out.push_back('"');
        return out;
    }

    std::string jsonNumber(double value, int decimals)
    {
        if (!std::isfinite(value))
        {
            return "0";
        }
        std::string text = std::format("{:.{}f}", value, decimals);
        if (text.find('.') != std::string::npos)
        {
            text.erase(text.find_last_not_of('0') + 1);
            if (text.back() == '.')
            {
                text.pop_back();
            }
        }
        return text == "-0" ? "0" : text;
    }

    std::string jsonNumbers(std::span<const float> values, int decimals)
    {
        std::string text = "[";
        for (const float value : values)
        {
            if (text.size() > 1)
            {
                text += ", ";
            }
            text += jsonNumber(value, decimals);
        }
        return text + "]";
    }

}
