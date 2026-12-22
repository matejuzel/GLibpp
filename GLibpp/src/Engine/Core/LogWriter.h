#pragma once

#include "Log.h"

#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <functional>
#include <io.h>
#include <string_view>
#include <thread>
#include <utility>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace GLibpp::Core {

    // Nejdelsi radek, jaky formatLogLine vytvori (bez koncove nuly).
    inline constexpr size_t kLogLineSize = LogRecord::kTextSize + 16;

    // Delka textu bez posledniho znaku UTF-8, pokud je nedokonceny (text nekdo
    // oriznul uprostred znaku). Jinak length. Ostatni chyby v UTF-8 nehleda.
    inline size_t completeUtf8Length(const char* text, size_t length) noexcept
    {
        size_t start = length;
        while (start > 0 && length - start < 3 && (static_cast<unsigned char>(text[start - 1]) & 0xC0) == 0x80) --start;
        if (start == 0) return length;
        --start;   // prvni bajt posledniho znaku
        const unsigned char lead = static_cast<unsigned char>(text[start]);
        const size_t expected = (lead & 0xE0) == 0xC0 ? 2 : (lead & 0xF0) == 0xE0 ? 3 : (lead & 0xF8) == 0xF0 ? 4 : 1;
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
        switch (record.level) {
        case LogLevel::Error:   prefix = "chyba: "; break;
        case LogLevel::Warning: prefix = "varovani: "; break;
        case LogLevel::Info:    prefix = ""; break;
        case LogLevel::Debug:   prefix = "ladeni: "; break;
        }

        // text v zaznamu je vzdy ukonceny nulou (vsnprintf), ale nespoleha se na to
        size_t textLength = 0;
        while (textLength < LogRecord::kTextSize && record.text[textLength] != '\0') ++textLength;

        size_t length = 0;
        if (record.truncated) textLength = completeUtf8Length(record.text, textLength);

        auto append = [&](const char* s, size_t n) {
            const size_t room = kLogLineSize - length;
            if (n > room) n = room;
            std::memcpy(out + length, s, n);
            length += n;
        };
        append(prefix, std::strlen(prefix));
        append(record.text, textLength);
        if (record.truncated) append("...", 3);
        out[length] = '\0';
        return length;
    }

    // Vlakno, ktere vypisuje hlaseni z bufferu (backlog Stabilita-2). Vznikne
    // s objektem a zanikne s nim; pri zaniku jeste vypise vse, co bylo do
    // bufferu zverejneno pred nim (i kdyz objekt zanika pri vyjimce).
    // Hostitel ho drzi po celou dobu Host::run.
    //
    // Vlakno ma nizkou prioritu a spi, dokud neprijde hlaseni. Kazdy radek
    // preda vystupu (sink); vychozi vystup pise chyby a varovani na stderr,
    // info a ladeni na stdout a vse i do okna Output ve Visual Studiu
    // (OutputDebugString). Hlaseni jsou v UTF-8: konzole a okno Output je
    // dostanou v UTF-16, takze diakritika nezavisi na kodove strance;
    // vystup presmerovany do souboru nebo roury zustava v UTF-8. Zahozena hlaseni (plny buffer) ohlasi jednim
    // varovanim s jejich poctem.
    //
    // Ctenar bufferu je nejvys jeden: dva LogWriter nad stejnym bufferem
    // zaroven jsou chyba programatora - v Debug assert, v Release druhy
    // LogWriter vlakno nespusti a jednou to nahlasi (vypise ho ten prvni).
    // Vznik vlakna muze vyhodit std::system_error.
    //
    // Zanik ceka, az je vse vypsane: kdyz vypis do konzole stoji (v okne
    // konzole je oznaceny text), ceka i zanik.
    class LogWriter {
    public:
        // Vystup jednoho radku (bez konce radku). Vola se jen z vlakna
        // LogWriter, postupne; vyjimku z nej LogWriter spolkne.
        using Sink = std::function<void(LogLevel, std::string_view line)>;

        explicit LogWriter(Log::Buffer& buffer = Log::buffer())
            : LogWriter(buffer, &writeToConsole)
        {
        }

        LogWriter(Log::Buffer& buffer, Sink sink)
            : m_buffer(buffer)
            , m_sink(std::move(sink))
        {
            m_attached = m_buffer.attachReader();
            assert(m_attached && "nad bufferem hlaseni uz bezi jiny LogWriter");
            if (!m_attached) {
                m_buffer.push(LogLevel::Error, "LogWriter: nad bufferem hlaseni uz bezi jiny, tento nic nevypise");
                return;
            }
            try {
                m_thread = std::thread([this]() { run(); });
            }
            catch (...) {
                m_buffer.detachReader();
                throw;
            }
        }

        ~LogWriter()
        {
            if (!m_attached) return;
            m_stop.store(true, std::memory_order_release);
            m_buffer.wake();
            m_thread.join();
            m_buffer.detachReader();
        }

        LogWriter(const LogWriter&) = delete;
        LogWriter& operator=(const LogWriter&) = delete;

        // Vychozi vystup: stderr / stdout podle urovne a okno Output ve VS.
        static void writeToConsole(LogLevel level, std::string_view line) noexcept
        {
            const bool toError = level == LogLevel::Error || level == LogLevel::Warning;
            writeToStream(toError ? stderr : stdout, line);

            wchar_t wide[kLogLineSize + 3];
            toWideLine(line, L"\n", wide);
            OutputDebugStringW(wide);
        }

        // Vypise radek (UTF-8, bez konce radku) a konec radku. Do konzole
        // primo v UTF-16, jinam bajty beze zmeny. Radek delsi nez
        // kLogLineSize se orizne.
        static void writeToStream(std::FILE* stream, std::string_view line) noexcept
        {
            std::fflush(stream);   // poradi vuci tomu, co do proudu napsal nekdo jiny

            // program bez konzole a bez presmerovani nema pod proudem soubor (zaporne cislo)
            const int file = _fileno(stream);
            const HANDLE handle = file >= 0 ? reinterpret_cast<HANDLE>(_get_osfhandle(file)) : INVALID_HANDLE_VALUE;
            DWORD mode = 0;
            if (handle != INVALID_HANDLE_VALUE && GetConsoleMode(handle, &mode)) {
                wchar_t wide[kLogLineSize + 3];
                const DWORD length = static_cast<DWORD>(toWideLine(line, L"\r\n", wide));
                DWORD written = 0;
                if (WriteConsoleW(handle, wide, length, &written, nullptr)) return;
            }

            char text[kLogLineSize + 2];
            size_t length = line.size() < kLogLineSize ? line.size() : kLogLineSize;
            std::memcpy(text, line.data(), length);
            text[length++] = '\n';
            std::fwrite(text, 1, length, stream);
            std::fflush(stream);
        }

        // Radek v UTF-16 s koncem radku ending (nejvys 2 znaky) a koncovou
        // nulou; vraci delku bez ni. Neplatne UTF-8 nahradi U+FFFD. Znaku
        // UTF-16 nikdy neni vic nez bajtu UTF-8, takze kLogLineSize + 3 staci.
        static size_t toWideLine(std::string_view line, const wchar_t* ending, wchar_t (&out)[kLogLineSize + 3]) noexcept
        {
            const size_t bytes = line.size() < kLogLineSize ? line.size() : kLogLineSize;
            size_t length = bytes == 0 ? 0 : static_cast<size_t>(MultiByteToWideChar(
                CP_UTF8, 0, line.data(), static_cast<int>(bytes), out, static_cast<int>(kLogLineSize)));
            for (size_t i = 0; i < 2 && ending[i] != L'\0'; ++i) out[length++] = ending[i];
            out[length] = L'\0';
            return length;
        }

    private:
        void run() noexcept
        {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

            for (;;) {
                const uint32_t seen = m_buffer.wakeCount();
                drain();
                if (m_stop.load(std::memory_order_acquire)) break;
                m_buffer.waitForWake(seen);
            }
            // co bylo zverejneno pred zadosti o konec
            drain();
        }

        void drain() noexcept
        {
            LogRecord record;
            char line[kLogLineSize + 1];
            while (m_buffer.pop(record)) {
                emit(record.level, line, formatLogLine(record, line));
            }

            if (const uint32_t dropped = m_buffer.takeDropped()) {
                const int length = std::snprintf(line, sizeof(line),
                    "varovani: plny buffer hlaseni - %u hlaseni zahozeno", static_cast<unsigned>(dropped));
                emit(LogLevel::Warning, line, length > 0 ? static_cast<size_t>(length) : 0);
            }
        }

        void emit(LogLevel level, const char* line, size_t length) noexcept
        {
            try { m_sink(level, std::string_view(line, length)); }
            catch (...) {}
        }

        Log::Buffer& m_buffer;
        Sink m_sink;
        bool m_attached = false;
        std::atomic<bool> m_stop{ false };
        std::thread m_thread;   // posledni: vlakno startuje, az je vse ostatni pripravene
    };

}
