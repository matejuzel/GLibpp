#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace GLibpp::Core
{

    class JsonDocument;
    class JsonItems;
    class JsonMembers;

    // Jedna hodnota v precteneme dokumentu: jen ukazatel dovnitr, kopiruje se
    // zadarmo a plati, dokud zije dokument. Prazdna (nenalezena) hodnota je false.
    //
    // Funkce, ktere vraceji obsah, vyhodi std::runtime_error se souborem a radkem,
    // kdyz je hodnota jineho druhu nebo mimo meze. Na prazdne hodnote se smi volat
    // jen operator bool.
    class JsonValue
    {
    public:

        JsonValue() = default;

        explicit operator bool() const noexcept
        {
            return m_document != nullptr;
        }

        bool isNumber() const;
        bool isText() const;
        bool isArray() const;
        bool isObject() const;

        double number() const;
        float real() const;                                    // cislo, ktere se vejde do float
        float realIn(float lowest, float highest) const;       // vcetne mezi
        uint32_t wholeIn(uint32_t lowest, uint32_t highest) const;
        bool flag() const;                                     // true | false
        std::string text() const;                              // UTF-8, uz bez zpetnych lomitek
        void reals(std::span<float> out) const;                // pole presne tolika cisel

        // Hodnoty pole a cleny objektu v poradi, jak jsou v souboru.
        JsonItems items() const;
        JsonMembers members() const;

        // Clen objektu; prazdna hodnota = neni tam. Prochazi cleny od zacatku.
        JsonValue find(std::string_view name) const;
        JsonValue required(std::string_view name) const;       // chybejici = vyjimka

        // Text hodnoty tak, jak je v souboru, vcetne zapisu a komentaru uvnitr.
        std::string_view source() const;

        // Vyjimka se souborem a radkem teto hodnoty, pro kontroly volajiciho.
        std::runtime_error error(std::string_view what) const;

        const JsonDocument& document() const
        {
            return *m_document;
        }

    private:

        friend class JsonDocument;
        friend class JsonItems;
        friend class JsonMembers;

        JsonValue(const JsonDocument& document, uint32_t node)
            : m_document(&document)
            , m_node(node)
        {
        }

        const JsonDocument* m_document = nullptr;
        uint32_t m_node = 0;
    };

    // Precteny soubor JSON (RFC 8259, UTF-8). Navic smi mit komentare "//" do konce
    // radku. Drzi cely text a jedno pole uzlu, zadny uzel nema vlastni alokaci:
    // statisice cisel se ctou v desitkach milisekund. Po precteni se nemeni, cist
    // ho smi vic vlaken.
    //
    // Clen se stejnym jmenem dvakrat v jednom objektu neni chyba, find najde prvni.
    class JsonDocument
    {
    public:

        // Soubor nejde otevrit nebo neni platny JSON = std::runtime_error (jmeno
        // souboru, radek). name se objevi v hlasenich, zadna cesta byt nemusi.
        static std::shared_ptr<const JsonDocument> read(const std::filesystem::path& file);
        static std::shared_ptr<const JsonDocument> parse(std::string text, std::string name);

        JsonDocument(const JsonDocument&) = delete;
        JsonDocument& operator=(const JsonDocument&) = delete;

        JsonValue root() const
        {
            return JsonValue(*this, 0);
        }

        const std::string& name() const noexcept
        {
            return m_name;
        }

        // cely text souboru
        const std::string& text() const noexcept
        {
            return m_text;
        }

        // Text dokumentu se zmenenymi cleny korenoveho objektu: hodnotu clena, ktery
        // tam je, nahradi, ostatni prida na konec. Vsechno ostatni zustane znak po
        // znaku, i komentare a cleny, ktere program nezna. Hodnoty jsou hotovy JSON.
        std::string withMembers(const std::vector<std::pair<std::string, std::string>>& changes) const;

    private:

        friend class JsonValue;
        friend class JsonItems;
        friend class JsonMembers;
        friend class JsonParser;

        enum class Kind : uint8_t { Null, Flag, Number, Text, Array, Object };

        // Uzly jsou v poradi textu: za polem nasleduji jeho hodnoty, za objektem
        // stridave jmeno (Text) a hodnota clena.
        struct Node
        {
            double number = 0.0;      // Number; Flag: 0 nebo 1
            uint32_t begin = 0;       // useky m_text, u Text i s uvozovkami
            uint32_t end = 0;
            uint32_t next = 0;        // prvni uzel za touto hodnotou i s jejim obsahem
            Kind kind = Kind::Null;
            bool escaped = false;     // Text obsahuje zpetna lomitka
        };

        JsonDocument(std::string text, std::string name);

        std::string textOf(const Node& node) const;
        bool textEquals(const Node& node, std::string_view wanted) const;
        std::runtime_error errorAt(size_t position, std::string_view what) const;

        std::string m_text;
        std::string m_name;
        std::vector<Node> m_nodes;
    };

    // for (const JsonValue item : value.items())
    class JsonItems
    {
    public:

        class Iterator
        {
        public:

            Iterator(const JsonDocument& document, uint32_t node)
                : m_document(&document)
                , m_node(node)
            {
            }

            JsonValue operator*() const
            {
                return JsonValue(*m_document, m_node);
            }

            Iterator& operator++()
            {
                m_node = m_document->m_nodes[m_node].next;
                return *this;
            }

            bool operator==(const Iterator& other) const
            {
                return m_node == other.m_node;
            }

        private:

            const JsonDocument* m_document;
            uint32_t m_node;
        };

        explicit JsonItems(const JsonValue& array)
            : m_array(array)
        {
        }

        Iterator begin() const
        {
            return Iterator(*m_array.m_document, m_array.m_node + 1);
        }

        Iterator end() const
        {
            return Iterator(*m_array.m_document, m_array.m_document->m_nodes[m_array.m_node].next);
        }

    private:

        JsonValue m_array;
    };

    struct JsonMember
    {
        std::string name;
        JsonValue value;
    };

    // for (const JsonMember& member : value.members())
    class JsonMembers
    {
    public:

        class Iterator
        {
        public:

            Iterator(const JsonDocument& document, uint32_t node)
                : m_document(&document)
                , m_node(node)
            {
            }

            JsonMember operator*() const
            {
                return JsonMember{
                    .name = m_document->textOf(m_document->m_nodes[m_node]),
                    .value = JsonValue(*m_document, m_node + 1),
                };
            }

            Iterator& operator++()
            {
                m_node = m_document->m_nodes[m_node + 1].next;
                return *this;
            }

            bool operator==(const Iterator& other) const
            {
                return m_node == other.m_node;
            }

        private:

            const JsonDocument* m_document;
            uint32_t m_node;
        };

        explicit JsonMembers(const JsonValue& object)
            : m_object(object)
        {
        }

        Iterator begin() const
        {
            return Iterator(*m_object.m_document, m_object.m_node + 1);
        }

        Iterator end() const
        {
            return Iterator(*m_object.m_document, m_object.m_document->m_nodes[m_object.m_node].next);
        }

    private:

        JsonValue m_object;
    };

    // ---- zapis ----

    // text v uvozovkach; neplatne UTF-8 se zapise jako U+FFFD
    std::string jsonText(std::string_view text);

    // Cislo zaokrouhlene na decimals mist bez nul na konci (1.5, -0.25, 3).
    // Nekonecno a NaN JSON nezna, zapise se 0.
    std::string jsonNumber(double value, int decimals);

    // [1.5, 0, -2]
    std::string jsonNumbers(std::span<const float> values, int decimals);

}
