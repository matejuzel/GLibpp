// Hlaseni enginu (backlog Stabilita-2): Core::LogBuffer, Core::Log a
// Core::LogWriter - bez okna a bez konzole (LogWriter dostane vlastni vystup).
//
// 1) Buffer: poradi, obsah a uroven, plny buffer zahazuje a pocita, misto se
//    po precteni znovu pouzije, dlouhy text se orizne a oznaci.
// 2) Vic zapisujicich vlaken naraz se ctenim: nic se neztrati bez zapocteni,
//    nic se nezdvoji, zadne hlaseni neni roztrzene a poradi kazdeho vlakna
//    zustane zachovane.
// 3) Radek vystupu (formatLogLine): predpona podle urovne, "..." u oriznuteho.
// 4) Log: urovne jdou do globalniho bufferu.
// 5) LogWriter: vypise, co prislo pred nim i za behu, v poradi; pri zaniku
//    vypise zbytek; zahozena hlaseni ohlasi jednim varovanim; ctenar je jeden.

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "Log.h"
#include "LogWriter.h"

#include "TestRunner.h"

using namespace GLibpp;
using GLibppTests::check;
using Core::LogLevel;
using Core::LogRecord;

namespace {

    // ---- 1) buffer ----
    void testBuffer()
    {
        {
            Core::LogBuffer<8> buffer;
            LogRecord r;
            check(!buffer.pop(r), "buffer: prazdny nic nevrati");

            check(buffer.push(LogLevel::Error, "prvni %d", 1), "buffer: zapis do prazdneho projde");
            buffer.push(LogLevel::Info, "druhy %s", "text");
            buffer.push(LogLevel::Debug, "treti %.1f", 2.5);

            bool ok = buffer.pop(r) && r.level == LogLevel::Error && std::strcmp(r.text, "prvni 1") == 0 && !r.truncated;
            ok = ok && buffer.pop(r) && r.level == LogLevel::Info && std::strcmp(r.text, "druhy text") == 0;
            ok = ok && buffer.pop(r) && r.level == LogLevel::Debug && std::strcmp(r.text, "treti 2.5") == 0;
            check(ok, "buffer: cte se v poradi zapisu, s urovni a naformatovanym textem");
            check(!buffer.pop(r), "buffer: po precteni vseho je prazdny");
        }
        {
            Core::LogBuffer<4> buffer;
            bool all = true;
            for (int i = 0; i < 4; ++i) all = buffer.push(LogLevel::Info, "%d", i) && all;
            check(all, "buffer: vejde se prave tolik hlaseni, kolik je kapacita");
            check(!buffer.push(LogLevel::Info, "navic"), "buffer: zapis do plneho vrati false");
            buffer.push(LogLevel::Info, "navic");
            check(buffer.takeDropped() == 2, "buffer: zahozena hlaseni se pocitaji");
            check(buffer.takeDropped() == 0, "buffer: takeDropped pocet vynuluje");

            LogRecord r;
            buffer.pop(r);
            check(std::strcmp(r.text, "0") == 0, "buffer: plny buffer neprepise nejstarsi hlaseni");
            check(buffer.push(LogLevel::Info, "4"), "buffer: po precteni jde zapsat znovu");

            // nekolik kol dokola: misto se po precteni znovu pouzije a poradi plati dal
            bool order = true;
            int expected = 1;
            for (int i = 5; i < 200; ++i) {
                order = buffer.pop(r) && std::atoi(r.text) == expected && order;
                ++expected;
                order = buffer.push(LogLevel::Info, "%d", i) && order;
            }
            check(order, "buffer: v dalsich kolech se misto znovu pouzije a poradi zustane");
        }
        {
            Core::LogBuffer<4> buffer;
            std::string longText(LogRecord::kTextSize + 50, 'x');
            std::string exact(LogRecord::kTextSize - 1, 'y');
            std::string oneOver(LogRecord::kTextSize, 'w');
            buffer.push(LogLevel::Warning, "%s", longText.c_str());
            buffer.push(LogLevel::Warning, "%s", exact.c_str());
            buffer.push(LogLevel::Warning, "%s", oneOver.c_str());

            LogRecord r;
            buffer.pop(r);
            check(r.truncated && std::strlen(r.text) == LogRecord::kTextSize - 1 && r.text[0] == 'x',
                  "buffer: delsi text se orizne na kTextSize - 1 znaku a oznaci");
            buffer.pop(r);
            check(!r.truncated && exact == r.text, "buffer: text presne na mez se neoznaci jako oriznuty");
            buffer.pop(r);
            check(r.truncated && std::strlen(r.text) == LogRecord::kTextSize - 1,
                  "buffer: text o znak delsi nez mez se oznaci jako oriznuty");
        }
    }

    // ---- 2) vic vlaken ----
    void testConcurrent()
    {
        constexpr int kThreads = 4;
        constexpr int kPerThread = 20000;

        auto buffer = std::make_unique<Core::LogBuffer<64>>();
        std::atomic<bool> writersDone{ false };

        std::vector<int> lastSeen(kThreads, -1);
        long long popped = 0;
        bool orderOk = true;
        bool intactOk = true;

        std::thread reader([&]() {
            LogRecord r;
            for (;;) {
                const bool done = writersDone.load(std::memory_order_acquire);
                while (buffer->pop(r)) {
                    ++popped;
                    int thread = -1, index = -1, check1 = -1;
                    if (sscanf_s(r.text, "t%d i%d c%d", &thread, &index, &check1) != 3 ||
                        thread < 0 || thread >= kThreads || check1 != thread * 1000003 + index ||
                        r.level != (thread % 2 ? LogLevel::Warning : LogLevel::Info)) {
                        intactOk = false;
                        continue;
                    }
                    if (index <= lastSeen[thread]) orderOk = false;
                    lastSeen[thread] = index;
                }
                if (done) break;
            }
        });

        std::vector<std::thread> writers;
        for (int t = 0; t < kThreads; ++t) {
            writers.emplace_back([&buffer, t]() {
                const LogLevel level = t % 2 ? LogLevel::Warning : LogLevel::Info;
                for (int i = 0; i < kPerThread; ++i) buffer->push(level, "t%d i%d c%d", t, i, t * 1000003 + i);
            });
        }
        for (std::thread& w : writers) w.join();
        writersDone.store(true, std::memory_order_release);
        reader.join();

        const long long dropped = buffer->takeDropped();
        check(popped + dropped == static_cast<long long>(kThreads) * kPerThread,
              "vlakna: kazde hlaseni se bud precte, nebo zapocte jako zahozene (precteno " +
              std::to_string(popped) + ", zahozeno " + std::to_string(dropped) + ")");
        check(popped > 0, "vlakna: neco se precetlo");
        check(intactOk, "vlakna: zadne hlaseni neni roztrzene ani smichane s jinym");
        check(orderOk, "vlakna: hlaseni kazdeho vlakna prichazi v poradi zapisu a jen jednou");
    }

    // Zapisovatele se o mista pretahuji se ctenarem neustale: fronta ma ctyri
    // mista, kazdy zapis pri plne fronte zkousi znovu a zaznamy jsou dlouhe
    // (kopirovani trva). Kdyby cteni uvolnilo misto driv, nez zaznam
    // zkopiruje, nebo zapis zverejnil drive, nez dopise, ctenar by dostal
    // zaznam roztrzeny - konec textu by patril jinemu vlaknu.
    void testConcurrentTight()
    {
        constexpr int kThreads = 3;
        constexpr int kPerThread = 30000;
        constexpr size_t kTail = LogRecord::kTextSize - 40;

        Core::LogBuffer<4> buffer;
        std::atomic<bool> writersDone{ false };
        long long popped = 0;
        bool intactOk = true;
        bool orderOk = true;
        std::vector<int> lastSeen(kThreads, -1);

        std::thread reader([&]() {
            LogRecord r;
            for (;;) {
                const bool done = writersDone.load(std::memory_order_acquire);
                while (buffer.pop(r)) {
                    ++popped;
                    int thread = -1, index = -1, consumed = 0;
                    if (sscanf_s(r.text, "t%d i%d %n", &thread, &index, &consumed) != 2 ||
                        thread < 0 || thread >= kThreads || r.truncated) {
                        intactOk = false;
                        continue;
                    }
                    const char* tail = r.text + consumed;
                    const char fill = static_cast<char>('a' + thread);
                    for (size_t i = 0; i < kTail; ++i) if (tail[i] != fill) { intactOk = false; break; }
                    if (tail[kTail] != '\0') intactOk = false;
                    if (index != lastSeen[thread] + 1) orderOk = false;
                    lastSeen[thread] = index;
                }
                if (done) break;
            }
        });

        std::vector<std::thread> writers;
        for (int t = 0; t < kThreads; ++t) {
            writers.emplace_back([&buffer, t]() {
                const std::string tail(kTail, static_cast<char>('a' + t));
                for (int i = 0; i < kPerThread; ++i)
                    while (!buffer.push(LogLevel::Info, "t%d i%d %s", t, i, tail.c_str())) std::this_thread::yield();
            });
        }
        for (std::thread& w : writers) w.join();
        writersDone.store(true, std::memory_order_release);
        reader.join();

        check(popped == static_cast<long long>(kThreads) * kPerThread,
              "tesna fronta: precte se kazdy zapis (" + std::to_string(popped) + ")");
        check(intactOk, "tesna fronta: zadny zaznam neni roztrzeny ani prepsany pri cteni");
        check(orderOk, "tesna fronta: kazde vlakno ma sva hlaseni v poradi, bez mezer a zdvojeni");
    }

    // ---- 3) radek vystupu ----
    void testFormatLine()
    {
        auto line = [](LogLevel level, const char* text, bool truncated) {
            LogRecord r;
            r.level = level;
            r.truncated = truncated;
            std::snprintf(r.text, sizeof(r.text), "%s", text);
            char out[Core::kLogLineSize + 1];
            const size_t length = Core::formatLogLine(r, out);
            return std::string(out, length);
        };

        check(line(LogLevel::Error, "a", false) == "chyba: a", "radek: chyba ma predponu");
        check(line(LogLevel::Warning, "b", false) == "varovani: b", "radek: varovani ma predponu");
        check(line(LogLevel::Info, "c", false) == "c", "radek: info je bez predpony");
        check(line(LogLevel::Debug, "d", false) == "ladeni: d", "radek: ladeni ma predponu");
        check(line(LogLevel::Info, "e", true) == "e...", "radek: oriznuty text konci tremi teckami");

        const std::string full(LogRecord::kTextSize - 1, 'z');
        const std::string longest = line(LogLevel::Warning, full.c_str(), true);
        check(longest == "varovani: " + full + "...", "radek: nejdelsi zaznam se vejde cely");
    }

    // ---- 4) Log ----
    void testLogFacade()
    {
        // globalni buffer v testech nikdo necte - nejdriv vyprazdnit, co tam
        // nechal jiny test (napr. vyber obrazovky)
        Core::Log::Buffer& buffer = Core::Log::buffer();
        LogRecord r;
        while (buffer.pop(r)) {}
        buffer.takeDropped();

        Core::Log::error("e%d", 1);
        Core::Log::warning("w%d", 2);
        Core::Log::info("i%d", 3);
        Core::Log::debug("d%d", 4);

        bool ok = buffer.pop(r) && r.level == LogLevel::Error && std::strcmp(r.text, "e1") == 0;
        ok = ok && buffer.pop(r) && r.level == LogLevel::Warning && std::strcmp(r.text, "w2") == 0;
        ok = ok && buffer.pop(r) && r.level == LogLevel::Info && std::strcmp(r.text, "i3") == 0;
        ok = ok && buffer.pop(r) && r.level == LogLevel::Debug && std::strcmp(r.text, "d4") == 0;
        check(ok, "Log: kazda uroven zapise do globalniho bufferu se svou urovni");
    }

    // ---- 5) LogWriter ----
    struct Captured {
        std::vector<std::pair<LogLevel, std::string>> lines;
        std::atomic<int> count{ 0 };

        Core::LogWriter::Sink sink()
        {
            return [this](LogLevel level, std::string_view line) {
                lines.emplace_back(level, std::string(line));
                count.fetch_add(1, std::memory_order_release);
            };
        }
    };

    void testWriter()
    {
        {
            auto buffer = std::make_unique<Core::Log::Buffer>();
            Captured out;
            buffer->push(LogLevel::Error, "pred %d", 1);
            buffer->push(LogLevel::Info, "pred %d", 2);
            {
                Core::LogWriter writer(*buffer, out.sink());

                auto waitFor = [&out](int count) {
                    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
                    while (out.count.load(std::memory_order_acquire) < count && std::chrono::steady_clock::now() < deadline)
                        std::this_thread::sleep_for(std::chrono::milliseconds(1));
                };

                // nejdriv vypise, co bylo pred nim, a usne
                waitFor(2);
                std::this_thread::sleep_for(std::chrono::milliseconds(50));

                // za behu: spici vlakno probudi az nove hlaseni, ne zanik
                buffer->push(LogLevel::Warning, "za behu");
                waitFor(3);
                check(out.count.load(std::memory_order_acquire) == 3,
                      "zapisovac: vypise hlaseni z doby pred nim i za behu, bez cekani na zanik");

                buffer->push(LogLevel::Debug, "pred zanikem");
            }
            const bool ok = out.lines.size() == 4 &&
                out.lines[0] == std::make_pair(LogLevel::Error, std::string("chyba: pred 1")) &&
                out.lines[1] == std::make_pair(LogLevel::Info, std::string("pred 2")) &&
                out.lines[2] == std::make_pair(LogLevel::Warning, std::string("varovani: za behu")) &&
                out.lines[3] == std::make_pair(LogLevel::Debug, std::string("ladeni: pred zanikem"));
            check(ok, "zapisovac: pri zaniku vypise zbytek; vse v poradi, s urovni a predponou");
        }
        {
            auto buffer = std::make_unique<Core::Log::Buffer>();
            Captured out;
            for (size_t i = 0; i < Core::Log::kCapacity + 3; ++i) buffer->push(LogLevel::Info, "%zu", i);
            { Core::LogWriter writer(*buffer, out.sink()); }

            const bool all = out.lines.size() == Core::Log::kCapacity + 1 &&
                out.lines.front().second == "0" &&
                out.lines[Core::Log::kCapacity - 1].second == std::to_string(Core::Log::kCapacity - 1);
            check(all, "zapisovac: vypise vse, co se do bufferu veslo");
            check(!out.lines.empty() && out.lines.back().first == LogLevel::Warning &&
                  out.lines.back().second.find(" 3 ") != std::string::npos,
                  "zapisovac: zahozena hlaseni ohlasi jednim varovanim s jejich poctem");
        }
        {
            auto buffer = std::make_unique<Core::Log::Buffer>();
            Captured out;
            {
                Core::LogWriter writer(*buffer, out.sink());
                check(!buffer->attachReader(), "zapisovac: dokud bezi, dalsi ctenar se nepripoji");
            }
            check(buffer->attachReader(), "zapisovac: po zaniku se ctenar pripojit muze");
            buffer->detachReader();
        }
        {
            // vyjimka z vystupu vlakno neshodi a dalsi radky jdou dal
            auto buffer = std::make_unique<Core::Log::Buffer>();
            std::vector<std::string> lines;
            buffer->push(LogLevel::Info, "spatny");
            buffer->push(LogLevel::Info, "dobry");
            {
                Core::LogWriter writer(*buffer, [&lines](LogLevel, std::string_view line) {
                    if (line == "spatny") throw std::runtime_error("vystup selhal");
                    lines.emplace_back(line);
                });
            }
            check(lines.size() == 1 && lines[0] == "dobry", "zapisovac: vyjimku z vystupu spolkne a pokracuje");
        }
    }
}

namespace GLibppTests {

    void runLogTests()
    {
        section("Hlaseni: buffer");
        testBuffer();

        section("Hlaseni: vic vlaken");
        testConcurrent();
        testConcurrentTight();

        section("Hlaseni: radek vystupu");
        testFormatLine();

        section("Hlaseni: Log");
        testLogFacade();

        section("Hlaseni: zapisovac");
        testWriter();
    }
}
