// Core::TaskSystem a Core::TaskGroup: kazdy kus prace prave jednou, cekani
// pomaha, vyjimka dojde k tomu, kdo ceka, a vysledek nezavisi na poctu vlaken.

#include "TaskSystem.h"

#include "TestRunner.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using GLibpp::Core::TaskGroup;
using GLibpp::Core::TaskSystem;
using GLibppTests::check;
using GLibppTests::section;

namespace TasksTest
{

    constexpr uint32_t kThreadCounts[] = { 1, 2, 8 };

    std::string with(uint32_t threads)
    {
        return " (vlaken " + std::to_string(threads) + ")";
    }

    // Chyba v cekani by se projevila zaseknutim: po case ukonci cely program.
    class Watchdog
    {
        std::mutex mutex;
        std::condition_variable changed;
        bool finished = false;
        std::thread thread;

    public:

        Watchdog()
            : thread([this]()
            {
                std::unique_lock lock(mutex);
                if (!changed.wait_for(lock, std::chrono::seconds(30), [this]() { return finished; }))
                {
                    std::fprintf(stderr, "PAD: testy uloh se zasekly\n");
                    std::_Exit(3);
                }
            })
        {
        }

        ~Watchdog()
        {
            {
                std::lock_guard lock(mutex);
                finished = true;
            }
            changed.notify_all();
            thread.join();
        }

        Watchdog(const Watchdog&) = delete;
        Watchdog& operator=(const Watchdog&) = delete;
    };

    // pocka nejvys par vterin, aby chyba test nezasekla
    template <typename Condition>
    bool eventually(Condition&& condition)
    {
        for (int i = 0; i < 5000 && !condition(); ++i)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return condition();
    }

    void testParallelFor()
    {
        std::set<std::pair<size_t, size_t>> firstPieces;
        for (const uint32_t threads : kThreadCounts)
        {
            TaskSystem tasks(threads);
            check(tasks.threadCount() == threads, "ulohy: pocet vlaken je i s tim, ktere ceka" + with(threads));

            bool once = true;
            bool enough = true;
            for (const size_t count : { size_t(0), size_t(1), size_t(7), size_t(1000), size_t(100000) })
            {
                std::vector<std::atomic<int>> visits(count);
                std::mutex mutex;
                std::set<std::pair<size_t, size_t>> pieces;
                tasks.parallelFor(count, 10, [&](size_t begin, size_t end)
                {
                    for (size_t i = begin; i < end; ++i)
                    {
                        ++visits[i];
                    }
                    std::lock_guard lock(mutex);
                    pieces.insert({ begin, end });
                });
                for (const std::atomic<int>& visit : visits)
                {
                    once = once && visit == 1;
                }
                for (const auto& [begin, end] : pieces)
                {
                    enough = enough && begin < end && (end - begin >= 10 || end == count);
                }
                if (count == 1000)
                {
                    if (firstPieces.empty())
                    {
                        firstPieces = pieces;
                    }
                    check(pieces.size() > 1 && pieces == firstPieces, "ulohy: hranice kusu nezavisi na poctu vlaken" + with(threads));
                }
            }
            check(once, "ulohy: parallelFor projde kazdy prvek prave jednou" + with(threads));
            check(enough, "ulohy: kus ma aspon zadany pocet prvku, jen posledni smi min" + with(threads));
        }
    }

    // ulohy zadavaji dalsi a cekaji na ne; na jednom vlakne by se bez pomoci zaseklo
    int sumOfTree(TaskSystem& tasks, int depth)
    {
        if (depth == 0)
        {
            return 1;
        }
        int left = 0;
        int right = 0;
        TaskGroup group(tasks);
        group.run([&]() { left = sumOfTree(tasks, depth - 1); });
        group.run([&]() { right = sumOfTree(tasks, depth - 1); });
        group.wait();
        return left + right;
    }

    void testNested()
    {
        for (const uint32_t threads : kThreadCounts)
        {
            TaskSystem tasks(threads);
            check(sumOfTree(tasks, 10) == 1024, "ulohy: uloha smi zadat dalsi a pockat na ne" + with(threads));
        }
    }

    void testException()
    {
        for (const uint32_t threads : kThreadCounts)
        {
            TaskSystem tasks(threads);
            TaskGroup group(tasks);
            std::string caught;
            group.run([]() { throw std::runtime_error("prvni"); });
            try
            {
                group.wait();
            }
            catch (const std::runtime_error& error)
            {
                caught = error.what();
            }
            check(caught == "prvni", "ulohy: vyjimka z ulohy projde z wait" + with(threads));

            int done = 0;
            group.run([&]() { done = 1; });
            group.wait();
            check(done == 1, "ulohy: po vyjimce jde skupina pouzit znovu" + with(threads));

            std::string fromLoop;
            try
            {
                tasks.parallelFor(100, 1, [](size_t begin, size_t)
                {
                    if (begin == 50)
                    {
                        throw std::runtime_error("padesat");
                    }
                });
            }
            catch (const std::runtime_error& error)
            {
                fromLoop = error.what();
            }
            check(fromLoop == "padesat", "ulohy: vyjimka projde i z parallelFor" + with(threads));
        }

        // dve ulohy, ktere bezi naraz a hodi jedna po druhe: ven jde ta prvni
        {
            TaskSystem pair(2);
            TaskGroup group(pair);
            std::atomic<int> met{ 0 };
            group.run([&]()
            {
                ++met;
                eventually([&]() { return met == 2; });
                throw std::runtime_error("prvni");
            });
            group.run([&]()
            {
                ++met;
                eventually([&]() { return met == 2; });
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                throw std::runtime_error("druha");
            });
            std::string caught;
            try
            {
                group.wait();
            }
            catch (const std::runtime_error& error)
            {
                caught = error.what();
            }
            check(caught == "prvni", "ulohy: ze dvou vyjimek projde prvni");
        }

        // jedno vlakno: uloha zadana driv nez ta, ktera hodi, se uz nezacne
        TaskSystem alone(1);
        int started = 0;
        bool threw = false;
        try
        {
            TaskGroup group(alone);
            for (int i = 0; i < 5; ++i)
            {
                group.run([&]()
                {
                    ++started;
                    throw std::runtime_error("konec");
                });
            }
            group.wait();
        }
        catch (const std::runtime_error&)
        {
            threw = true;
        }
        check(threw && started == 1, "ulohy: po vyjimce se nezacate ulohy vynechaji");
    }

    void testEndOfGroup()
    {
        // bez wait: nezacate se zahodi
        TaskSystem alone(1);
        int started = 0;
        {
            TaskGroup group(alone);
            group.run([&]() { ++started; });
        }
        check(started == 0, "ulohy: zanik skupiny nezacatou ulohu zahodi");

        // zahazovana uloha drzi objekt, ktery pri zaniku sam zada praci
        int fromDestructor = 0;
        {
            std::shared_ptr<int> last(new int(0), [&](int* value)
            {
                delete value;
                alone.parallelFor(1, 1, [&](size_t, size_t) { ++fromDestructor; });
            });
            TaskGroup group(alone);
            group.run([held = std::move(last)]() {});
        }
        check(fromDestructor == 1, "ulohy: co zahozena uloha drzi, smi pri zaniku zadat praci");

        // na rozbehnutou se pocka
        TaskSystem pair(2);
        std::atomic<bool> running{ false };
        std::atomic<bool> finished{ false };
        {
            TaskGroup group(pair);
            group.run([&]()
            {
                running = true;
                std::this_thread::sleep_for(std::chrono::milliseconds(30));
                finished = true;
            });
            check(eventually([&]() { return running.load(); }), "ulohy: pracovni vlakno zacne samo, bez cekani na wait");
        }
        check(finished, "ulohy: zanik skupiny pocka na rozbehnutou ulohu");

        // co uloha drzi, je po wait uvolnene
        const auto held = std::make_shared<int>(1);
        TaskGroup group(pair);
        for (int i = 0; i < 100; ++i)
        {
            group.run([held]() {});
        }
        group.wait();
        check(held.use_count() == 1, "ulohy: po wait uz ulohy nic nedrzi");
    }

    void testThreads()
    {
        std::mutex mutex;
        std::set<std::thread::id> began;
        {
            TaskSystem tasks(4, [&]()
            {
                std::lock_guard lock(mutex);
                began.insert(std::this_thread::get_id());
            });
            // dve ulohy, ktere na sebe cekaji, dobehnou jen naraz
            std::atomic<int> met{ 0 };
            bool together = true;
            TaskGroup group(tasks);
            const auto meet = [&]()
            {
                ++met;
                eventually([&]() { return met == 2; });
            };
            group.run(meet);
            group.run(meet);
            together = eventually([&]() { return met == 2; });
            group.wait();
            check(together, "ulohy: bezi opravdu naraz");
        }
        check(began.size() == 3 && !began.contains(std::this_thread::get_id()), "ulohy: kazde pracovni vlakno se na zacatku ohlasi");
        check(TaskSystem(0).threadCount() == 1, "ulohy: nula vlaken znamena jen to, ktere ceka");
    }

}

namespace GLibppTests
{

    void runTaskTests()
    {
        section("Ulohy na vice vlaknech");
        const TasksTest::Watchdog watchdog;
        TasksTest::testParallelFor();
        TasksTest::testNested();
        TasksTest::testException();
        TasksTest::testEndOfGroup();
        TasksTest::testThreads();
    }

}
