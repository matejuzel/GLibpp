#pragma once

#include "Log.h"

#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string_view>
#include <thread>
#include <utility>

namespace GLibpp::Core
{

    // Nejdelsi radek, jaky formatLogLine vytvori (bez koncove nuly).
    inline constexpr size_t kLogLineSize = LogRecord::kTextSize + 16;

    // Z kolika bajtu ma byt znak UTF-8 podle sveho prvniho bajtu; neplatny
    // prvni bajt = 1.
    inline size_t utf8CharacterLength(unsigned char lead) noexcept
    {
        if ((lead & 0xE0) == 0xC0)
        {
            return 2;
        }
        if ((lead & 0xF0) == 0xE0)
        {
            return 3;
        }
        if ((lead & 0xF8) == 0xF0)
        {
            return 4;
        }
        return 1;
    }

    // Delka textu bez posledniho znaku UTF-8, pokud je nedokonceny (text nekdo
    // oriznul uprostred znaku). Jinak length. Ostatni chyby v UTF-8 nehleda.
    inline size_t completeUtf8Length(const char* text, size_t length) noexcept
    {
        size_t start = length;
        while (start > 0 && length - start < 3 && (static_cast<unsigned char>(text[start - 1]) & 0xC0) == 0x80)
        {
            --start;
        }
        if (start == 0)
        {
            return length;
        }
        --start;   // prvni bajt posledniho znaku
        const size_t expected = utf8CharacterLength(static_cast<unsigned char>(text[start]));
        return expected > length - start ? start : length;
    }

    // Radek, jak ho LogWriter vypise: predpona podle urovne ("chyba: ",
    // "varovani: ", "ladeni: "; info bez predpony), text a u oriznuteho "...".
    // Bez konce radku. Znak UTF-8, ktery oriznuti rozseklo, vynecha cely.
    // Zapise do out (aspon kLogLineSize + 1 znaku vcetne
    // koncove nuly) a vrati delku.
    inline size_t formatLogLine(const LogRecord& record, char* out) noexcept
    {
        const char* prefix = "";
        switch (record.level)
        {
        case LogLevel::Error:
            prefix = "chyba: ";
            break;
        case LogLevel::Warning:
            prefix = "varovani: ";
            break;
        case LogLevel::Info:
            prefix = "";
            break;
        case LogLevel::Debug:
            prefix = "ladeni: ";
            break;
        }

        // text v zaznamu je vzdy ukonceny nulou (vsnprintf), ale nespoleha se na to
        size_t textLength = 0;
        while (textLength < LogRecord::kTextSize && record.text[textLength] != '\0')
        {
            ++textLength;
        }

        size_t length = 0;
        if (record.truncated)
        {
            textLength = completeUtf8Length(record.text, textLength);
        }

        auto append = [&](const char* s, size_t n)
        {
            const size_t room = kLogLineSize - length;
            if (n > room)
            {
                n = room;
            }
            std::memcpy(out + length, s, n);
            length += n;
        };
        append(prefix, std::strlen(prefix));
        append(record.text, textLength);
        if (record.truncated)
        {
            append("...", 3);
        }
        out[length] = '\0';
        return length;
    }

    // Vlakno, ktere vypisuje hlaseni z bufferu (backlog Stabilita-2). Vznikne
    // s objektem a zanikne s nim; pri zaniku jeste vypise vse, co bylo do
    // bufferu zverejneno pred nim (i kdyz objekt zanika pri vyjimce).
    // Hostitel ho drzi po celou dobu Host::run.
    //
    // Vlakno spi, dokud neprijde hlaseni. Kazdy radek (UTF-8) preda vystupu
    // (sink) - kam se pise, je vec platformy (Platform::writeLogLine). Zahozena
    // hlaseni (plny buffer) ohlasi jednim varovanim s jejich poctem.
    //
    // Ctenar bufferu je nejvys jeden: dva LogWriter nad stejnym bufferem
    // zaroven jsou chyba programatora - v Debug assert, v Release druhy
    // LogWriter vlakno nespusti a jednou to nahlasi (vypise ho ten prvni).
    // Vznik vlakna muze vyhodit std::system_error.
    //
    // Zanik ceka, az je vse vypsane: kdyz vypis do konzole stoji (v okne
    // konzole je oznaceny text), ceka i zanik.
    class LogWriter
    {
    public:
        // Vystup jednoho radku (bez konce radku). Vola se jen z vlakna
        // LogWriter, postupne; vyjimku z nej LogWriter spolkne.
        using Sink = std::function<void(LogLevel, std::string_view line)>;

        // onThreadStart se zavola na vlakne LogWriter driv, nez neco vypise
        // (hostitel tu vlaknu snizi prioritu); vyjimku nehazi, prazdne = nic.
        LogWriter(Log::Buffer& buffer, Sink sink, std::function<void()> onThreadStart = {})
            : m_buffer(buffer)
            , m_sink(std::move(sink))
            , m_onThreadStart(std::move(onThreadStart))
        {
            m_attached = m_buffer.attachReader();
            assert(m_attached && "nad bufferem hlaseni uz bezi jiny LogWriter");
            if (!m_attached)
            {
                m_buffer.push(LogLevel::Error, "LogWriter: nad bufferem hlaseni uz bezi jiny, tento nic nevypise");
                return;
            }
            try
            {
                m_thread = std::thread([this]() { run(); });
            }
            catch (...)
            {
                m_buffer.detachReader();
                throw;
            }
        }

        ~LogWriter()
        {
            if (!m_attached)
            {
                return;
            }
            m_stop.store(true, std::memory_order_release);
            m_buffer.wake();
            m_thread.join();
            m_buffer.detachReader();
        }

        LogWriter(const LogWriter&) = delete;
        LogWriter& operator=(const LogWriter&) = delete;

    private:
        void run() noexcept
        {
            try
            {
                if (m_onThreadStart)
                {
                    m_onThreadStart();
                }
            }
            catch (...)
            {
                m_buffer.push(LogLevel::Error, "LogWriter: priprava vlakna vypisu selhala - hlaseni se vypisuji dal");
            }

            for (;;)
            {
                const uint32_t seen = m_buffer.wakeCount();
                drain();
                if (m_stop.load(std::memory_order_acquire))
                {
                    break;
                }
                m_buffer.waitForWake(seen);
            }
            // co bylo zverejneno pred zadosti o konec
            drain();
        }

        void drain() noexcept
        {
            LogRecord record;
            char line[kLogLineSize + 1];
            while (m_buffer.pop(record))
            {
                emit(record.level, line, formatLogLine(record, line));
            }

            if (const uint32_t dropped = m_buffer.takeDropped())
            {
                const int length = std::snprintf(line, sizeof(line),
                    "varovani: plny buffer hlaseni - %u hlaseni zahozeno", static_cast<unsigned>(dropped));
                emit(LogLevel::Warning, line, length > 0 ? static_cast<size_t>(length) : 0);
            }
        }

        void emit(LogLevel level, const char* line, size_t length) noexcept
        {
            try
            {
                m_sink(level, std::string_view(line, length));
            }
            catch (...) {}
        }

        Log::Buffer& m_buffer;
        Sink m_sink;
        std::function<void()> m_onThreadStart;
        bool m_attached = false;
        std::atomic<bool> m_stop{ false };
        std::thread m_thread;   // posledni: vlakno startuje, az je vse ostatni pripravene
    };

}
