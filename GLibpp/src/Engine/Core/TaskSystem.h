#pragma once

#include "Contract.h"
#include "Log.h"

#include <algorithm>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace GLibpp::Core
{

    class TaskGroup;

    // Spolecna vlakna pro praci, ktera se da rozdelit (start, prace na pozadi).
    // Praci zadava TaskGroup nebo parallelFor. Kdo na skupinu ceka, provadi
    // jeji nezacate ulohy (cizi ne): uloha proto smi zadavat dalsi a cekat na ne,
    // i kdyz je vlakno jedine.
    //
    // Hodi se pro kusy prace od desetin milisekundy vys; pro drobnejsi stoji
    // fronta se zamkem vic nez prace sama. Zadani ulohy alokuje, do snimku a
    // kroku logiky proto nepatri.
    //
    // Zadavat praci smi kterekoli vlakno. Zaniknout smi, az zadna TaskGroup
    // nad nim nezije.
    class TaskSystem
    {
        friend class TaskGroup;

        struct Task
        {
            std::function<void()> work;
            TaskGroup* group = nullptr;
        };

        std::mutex mutex;                  // hlida vsechno nize i stav skupin
        std::condition_variable changed;   // nova uloha, dobehla skupina, konec
        std::deque<Task> waiting;
        bool stopping = false;
        std::vector<std::thread> threads;

    public:

        static constexpr uint32_t kMostThreads = 64;

        // threadCount = nejvic vlaken, ktera pracuji naraz, i s tim, ktere ceka;
        // 1 = vsechno udela ono. Mimo 1 az kMostThreads se omezi. threadBegan
        // se zavola na kazdem pracovnim vlakne hned na zacatku (priorita) a
        // nesmi hodit. Kdyz Windows vlakno nedaji, ohlasi se to a pracuje jich
        // min.
        explicit TaskSystem(uint32_t threadCount, std::function<void()> threadBegan = {})
        {
            const uint32_t wanted = std::clamp(threadCount, 1u, kMostThreads) - 1;
            threads.reserve(wanted);
            try
            {
                for (uint32_t i = 0; i < wanted; ++i)
                {
                    threads.emplace_back([this, threadBegan]()
                    {
                        if (threadBegan)
                        {
                            threadBegan();
                        }
                        serve();
                    });
                }
            }
            catch (const std::exception& error)
            {
                Log::warning("ulohy: pracovnich vlaken jen %zu z %u: %s", threads.size(), wanted, error.what());
            }
        }

        ~TaskSystem()
        {
            {
                std::lock_guard lock(mutex);
                stopping = true;
            }
            changed.notify_all();
            for (std::thread& thread : threads)
            {
                thread.join();
            }
        }

        TaskSystem(const TaskSystem&) = delete;
        TaskSystem& operator=(const TaskSystem&) = delete;

        // nejvic vlaken, ktera pracuji naraz, i s tim, ktere ceka
        uint32_t threadCount() const noexcept
        {
            return uint32_t(threads.size()) + 1;
        }

        // Rozdeli 0 az count na souvisle kusy a pro kazdy zavola
        // work(begin, end), na ruznych vlaknech naraz a v libovolnem poradi;
        // vrati se, az jsou hotove. Kus ma aspon atLeast prvku (posledni smi mit
        // min). Hranice kusu zavisi jen na count a atLeast, ne na poctu vlaken.
        // Prvni vyjimka z work projde ven, nezacate kusy se pak vynechaji.
        template <typename Work>
        void parallelFor(size_t count, size_t atLeast, Work&& work);

    private:

        void serve() noexcept;
        static void finish(Task&& task, std::unique_lock<std::mutex>& lock) noexcept;
    };

    // Ulohy, na ktere se ceka spolecne. Patri jednomu vlaknu (run, wait,
    // zanik); obvykle je to lokalni promenna. Na co ulohy sahaji, musi zit do
    // konce wait.
    class TaskGroup
    {
        friend class TaskSystem;

        TaskSystem& system;
        size_t unfinished = 0;      // zadane a jeste nedokoncene
        std::exception_ptr error;   // prvni z uloh

    public:

        explicit TaskGroup(TaskSystem& system) noexcept : system(system) {}

        // Nezacate ulohy zahodi a na rozbehnute pocka; jejich vyjimku uz nema
        // komu predat. Bezne se ceka pres wait.
        ~TaskGroup()
        {
            std::unique_lock lock(system.mutex);
            while (true)
            {
                const auto mine = std::find_if(system.waiting.begin(), system.waiting.end(),
                    [this](const TaskSystem::Task& task) { return task.group == this; });
                if (mine == system.waiting.end())
                {
                    break;
                }
                std::function<void()> dropped = std::move(mine->work);
                system.waiting.erase(mine);
                --unfinished;
                lock.unlock();
                dropped = nullptr;   // co uloha drzi, se rusi mimo zamek
                lock.lock();
            }
            system.changed.wait(lock, [this]() { return unfinished == 0; });
        }

        TaskGroup(const TaskGroup&) = delete;
        TaskGroup& operator=(const TaskGroup&) = delete;

        // Zada ulohu. Zacit muze hned, na jinem vlakne nebo az ve wait.
        void run(std::function<void()> work)
        {
            {
                std::lock_guard lock(system.mutex);
                system.waiting.push_back({ std::move(work), this });
                ++unfinished;
            }
            // vsechny: budi i cekajici skupiny, jedno probuzeni by mohla spolknout cizi
            system.changed.notify_all();
        }

        // Pocka na vsechny zadane ulohy a mezitim je sama provadi. Hodila-li
        // nektera, nezacate se vynechaji a prvni vyjimka projde ven. Potom jde
        // zadavat znovu.
        void wait()
        {
            std::unique_lock lock(system.mutex);
            while (unfinished > 0)
            {
                // od konce: naposled zadana byva nejmensi a ma data v cache
                const auto mine = std::find_if(system.waiting.rbegin(), system.waiting.rend(),
                    [this](const TaskSystem::Task& task) { return task.group == this; });
                if (mine == system.waiting.rend())
                {
                    system.changed.wait(lock);
                    continue;
                }
                TaskSystem::Task task = std::move(*mine);
                system.waiting.erase(std::next(mine).base());
                TaskSystem::finish(std::move(task), lock);
            }
            if (const std::exception_ptr failure = std::exchange(error, nullptr))
            {
                lock.unlock();
                std::rethrow_exception(failure);
            }
        }
    };

    // telo pracovniho vlakna
    inline void TaskSystem::serve() noexcept
    {
        std::unique_lock lock(mutex);
        while (true)
        {
            changed.wait(lock, [this]() { return stopping || !waiting.empty(); });
            if (waiting.empty())
            {
                return;
            }
            Task task = std::move(waiting.front());   // nejstarsi byva nejvetsi
            waiting.pop_front();
            finish(std::move(task), lock);
        }
    }

    // Provede vyzvednutou ulohu (zamek se na tu dobu pusti) a odepise ji.
    inline void TaskSystem::finish(Task&& taken, std::unique_lock<std::mutex>& lock) noexcept
    {
        TaskGroup& group = *taken.group;
        TaskSystem& system = group.system;
        std::exception_ptr failure;
        const bool wanted = !group.error;
        lock.unlock();
        if (wanted)
        {
            try
            {
                taken.work();
            }
            catch (...)
            {
                failure = std::current_exception();
            }
        }
        taken.work = nullptr;   // co uloha drzi, zanikne driv, nez se skupina dozvi, ze skoncila
        lock.lock();
        if (failure && !group.error)
        {
            group.error = failure;
        }
        if (--group.unfinished == 0)
        {
            system.changed.notify_all();   // pod zamkem: skupina hned potom smi zaniknout
        }
    }

    template <typename Work>
    void TaskSystem::parallelFor(size_t count, size_t atLeast, Work&& work)
    {
        GLIBPP_CONTRACT_ASSERT(atLeast > 0, "TaskSystem::parallelFor: kus musi mit aspon jeden prvek");
        constexpr size_t kMostPieces = 256;
        const size_t size = std::max({ atLeast, (count + kMostPieces - 1) / kMostPieces, size_t(1) });
        TaskGroup group(*this);
        for (size_t begin = 0; begin < count; begin += size)
        {
            const size_t end = std::min(begin + size, count);
            group.run([&work, begin, end]() { work(begin, end); });
        }
        group.wait();
    }

}
