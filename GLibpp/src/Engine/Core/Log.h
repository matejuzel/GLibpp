#pragma once

#include <array>
#include <atomic>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace GLibpp::Core
{

    // Uroven hlaseni (backlog Stabilita-2). Chyba a varovani jdou na chybovy
    // vystup, info a ladeni na standardni (LogWriter).
    enum class LogLevel : uint8_t { Error, Warning, Info, Debug };

    // Jedno hlaseni: uroven a hotovy text (bez konce radku).
    struct LogRecord
    {
        static constexpr size_t kTextSize = 240;   // vcetne koncove nuly

        LogLevel level = LogLevel::Info;
        bool truncated = false;   // text byl delsi a je oriznuty na kTextSize - 1 znaku
        char text[kTextSize] = {};
    };

    // Ohraniceny buffer hlaseni: zapisovat do nej smi soucasne libovolne mnoho
    // vlaken, cist jedine (LogWriter).
    //
    // Zapis (push) nikdy neceka na jine vlakno a nesaha na konzoli: zabere si
    // misto (CAS; pri soupereni nekolik pokusu, ale nikdy neceka, az jine
    // vlakno neco dokonci), naformatuje do nej text (vsnprintf) a zverejni
    // ho; pak probudi ctenare (atomic notify = WakeByAddressSingle, kratke
    // volani systemu, ktere neceka). Pro bezne formaty nealokuje; vsnprintf
    // v CRT si haldu bere jen u extremnich (%f s obri presnosti ci cislem).
    // Je-li buffer plny, hlaseni zahodi, zapocita ho (takeDropped) a vrati
    // false.
    //
    // Pretekani poradovych cisel (uint32) je v poradku: pocita se modulo
    // 2^32, kapacita je mocnina dvou (deli 2^32) a rozdil jako int32 staci
    // pro kapacitu pod 2^31. Overeno uvahou, ne testem (test zacina od nuly).
    //
    // Cteni (pop) vraci hlaseni v poradi, v jakem si zapisy zabraly misto.
    // Zapis, ktery misto zabral a jeste ho nezverejnil, zdrzi cteni vsech
    // dalsich, dokud ho nedokonci - ceka ctenar, nikdy zapisovatel.
    //
    // Vsechny cleny zacinaji nulou, takze instance muze vzniknout uz pri
    // prekladu (constinit, viz Log) a psat se do ni da kdykoli, i pred main.
    // Proto se v kazdem miste uklada poradove cislo zmensene o index mista:
    // nula pak znamena "volne pro prvni kolo".
    template <size_t Capacity>
    class LogBuffer
    {
        static_assert(Capacity >= 2 && (Capacity & (Capacity - 1)) == 0, "kapacita musi byt mocnina dvou");
        static constexpr uint32_t kMask = static_cast<uint32_t>(Capacity - 1);

    public:
        static constexpr size_t kCapacity = Capacity;

        constexpr LogBuffer() noexcept = default;

        LogBuffer(const LogBuffer&) = delete;
        LogBuffer& operator=(const LogBuffer&) = delete;

        // --- libovolne vlakno ---

        // format je printf; text delsi nez LogRecord::kTextSize - 1 se orizne.
        bool push(LogLevel level, const char* format, ...) noexcept
        {
            va_list args;
            va_start(args, format);
            const bool stored = pushV(level, format, args);
            va_end(args);
            return stored;
        }

        bool pushV(LogLevel level, const char* format, va_list args) noexcept
        {
            uint32_t pos = m_writePos.load(std::memory_order_relaxed);
            Slot* slot = nullptr;
            for (;;)
            {
                slot = &m_slots[pos & kMask];
                const uint32_t seq = slot->seq.load(std::memory_order_acquire) + (pos & kMask);
                const int32_t diff = static_cast<int32_t>(seq - pos);
                if (diff == 0)
                {
                    // misto je volne pro pos - zabrat ho
                    if (m_writePos.compare_exchange_weak(pos, pos + 1, std::memory_order_relaxed))
                    {
                        break;
                    }
                }
                else if (diff < 0)
                {
                    // v miste je jeste neprectene hlaseni z minuleho kola: plno
                    m_dropped.fetch_add(1, std::memory_order_relaxed);
                    return false;
                }
                else
                {
                    // pos uz zabral jiny zapis
                    pos = m_writePos.load(std::memory_order_relaxed);
                }
            }

            LogRecord& record = slot->record;
            record.level = level;
            const int length = std::vsnprintf(record.text, LogRecord::kTextSize, format ? format : "", args);
            if (length < 0)
            {
                std::snprintf(record.text, LogRecord::kTextSize, "(hlaseni nejde naformatovat: %s)",
                    format ? format : "");
                record.truncated = false;
            }
            else
            {
                record.truncated = static_cast<size_t>(length) >= LogRecord::kTextSize;
            }

            slot->seq.store(pos + 1 - (pos & kMask), std::memory_order_release);
            wake();
            return true;
        }

        // Kolik hlaseni od minuleho volani zahodil plny buffer; vynuluje.
        uint32_t takeDropped() noexcept
        {
            return m_dropped.exchange(0, std::memory_order_relaxed);
        }

        // Probudi ctenare cekajiciho ve waitForWake (dela to i kazdy zapis).
        void wake() noexcept
        {
            m_wake.fetch_add(1, std::memory_order_release);
            m_wake.notify_one();
        }

        // --- jen ctenar ---

        // Nejstarsi zverejnene hlaseni; false, kdyz zadne neni (nebo kdyz to
        // nejstarsi jeste neni dopsane).
        bool pop(LogRecord& out) noexcept
        {
            Slot& slot = m_slots[m_readPos & kMask];
            const uint32_t seq = slot.seq.load(std::memory_order_acquire) + (m_readPos & kMask);
            if (seq != m_readPos + 1)
            {
                return false;
            }

            out = slot.record;
            // misto je volne pro zapis o kolo dal
            const uint32_t nextRound = m_readPos + static_cast<uint32_t>(Capacity);
            slot.seq.store(nextRound - (m_readPos & kMask), std::memory_order_release);
            ++m_readPos;
            return true;
        }

        // Cekani na nova hlaseni bez ztraty probuzeni: ctenar si precte
        // wakeCount(), vyprazdni buffer a zavola waitForWake s prectenou
        // hodnotou - ta se vrati hned, kdyz mezitim neco prislo nebo nekdo
        // zavolal wake().
        uint32_t wakeCount() const noexcept
        {
            return m_wake.load(std::memory_order_acquire);
        }

        void waitForWake(uint32_t seen) const noexcept
        {
            m_wake.wait(seen, std::memory_order_acquire);
        }

        // Ctenar je nejvys jeden: attachReader vraci false, kdyz uz jeden je.
        bool attachReader() noexcept
        {
            return !m_hasReader.exchange(true, std::memory_order_acq_rel);
        }

        void detachReader() noexcept
        {
            m_hasReader.store(false, std::memory_order_release);
        }

    private:
        struct Slot
        {
            std::atomic<uint32_t> seq{ 0 };   // poradove cislo zmensene o index mista
            LogRecord record{};
        };

        std::array<Slot, Capacity> m_slots{};
        alignas(64) std::atomic<uint32_t> m_writePos{ 0 };
        alignas(64) uint32_t m_readPos = 0;
        alignas(64) std::atomic<uint32_t> m_wake{ 0 };
        std::atomic<uint32_t> m_dropped{ 0 };
        std::atomic<bool> m_hasReader{ false };
    };

    // Hlaseni enginu: jediny zpusob, jak engine neco vypisuje (pravidla v
    // CLAUDE.md, oddil "Errors and reporting"). Volat jde z libovolneho vlakna
    // a kdykoli; volani jen zapise do bufferu (LogBuffer::push), nic
    // nevypisuje. Vypisuje LogWriter - hostitel ho drzi po celou dobu
    // Host::run. Co se zapise mimo nej, zustane v bufferu, dokud nejaky
    // nevznikne (po zaplneni se dalsi hlaseni zahazuji).
    //
    // Hlaseni, ktere se muze opakovat kazdy snimek nebo krok, musi volajici
    // sam omezit (napr. jednou za sekundu).
    class Log
    {
    public:
        static constexpr size_t kCapacity = 512;
        using Buffer = LogBuffer<kCapacity>;

        static Buffer& buffer() noexcept
        {
            return s_buffer;
        }

        static void error(const char* format, ...) noexcept
        {
            va_list args;
            va_start(args, format);
            s_buffer.pushV(LogLevel::Error, format, args);
            va_end(args);
        }

        static void warning(const char* format, ...) noexcept
        {
            va_list args;
            va_start(args, format);
            s_buffer.pushV(LogLevel::Warning, format, args);
            va_end(args);
        }

        static void info(const char* format, ...) noexcept
        {
            va_list args;
            va_start(args, format);
            s_buffer.pushV(LogLevel::Info, format, args);
            va_end(args);
        }

        static void debug(const char* format, ...) noexcept
        {
            va_list args;
            va_start(args, format);
            s_buffer.pushV(LogLevel::Debug, format, args);
            va_end(args);
        }

    private:
        static constinit inline Buffer s_buffer{};
    };

}
