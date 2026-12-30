#pragma once

#include "Sleeper.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <timeapi.h>
#pragma comment(lib, "winmm.lib")

namespace GLibpp::Platform
{

    // Presne uspani vlakna (Core::Sleeper) pres casovac s vysokym rozlisenim
    // (Windows 10 1803 a novejsi): prestreluje o desitky mikrosekund. Kde
    // casovac nejde vytvorit, spi obycejne (Core::ThreadSleeper). Dokud objekt
    // zije, ma cely proces zjemneny systemovy casovac na 1 ms - obycejne spani
    // tak prestreli nejvys asi o 1,5 ms.
    class SleeperWin32
    {
    public:
        SleeperWin32() noexcept
        {
            timeBeginPeriod(1);
        }

        ~SleeperWin32()
        {
            if (timer)
            {
                CloseHandle(timer);
            }
            timeEndPeriod(1);
        }

        // vlastni casovac
        SleeperWin32(const SleeperWin32&) = delete;
        SleeperWin32& operator=(const SleeperWin32&) = delete;

        void sleep(double seconds) noexcept
        {
            if (timer)
            {
                LARGE_INTEGER due;
                due.QuadPart = -static_cast<LONGLONG>(seconds * 1.0e7);   // zaporne = relativni cas po 100 ns
                if (SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE))
                {
                    // timeout = pojistka, kdyby casovac nevystrelil
                    WaitForSingleObject(timer, static_cast<DWORD>(seconds * 1000.0) + 5);
                    return;
                }
            }
            fallback.sleep(seconds);
        }

        double slack() const noexcept
        {
            return timer ? 0.0005 : fallback.slack();
        }

    private:

        static HANDLE createTimer() noexcept
        {
#ifdef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
            return CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
#else
            return nullptr;
#endif
        }

        HANDLE timer = createTimer();   // nullptr = nejde
        Core::ThreadSleeper fallback;
    };

    static_assert(Core::Sleeper<SleeperWin32>);

}
