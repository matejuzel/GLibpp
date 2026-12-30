#pragma once

#include <chrono>
#include <concepts>
#include <thread>

namespace GLibpp::Core
{

    // Uspani vlakna na kratkou dobu - jedine, co hodiny (TimeManager) potrebuji
    // od operacniho systemu. Presne spani dodava platforma
    // (Platform::SleeperWin32). Objekt patri jednomu vlaknu.
    //
    // sleep(seconds): uspi volajici vlakno zhruba na zadanou dobu (kladnou);
    //                 vyjimku nehazi.
    // slack():        o kolik sekund muze sleep obvykle prestrelit. Hodiny o
    //                 tolik spi mene a zbytek dotoci aktivnim cekanim.
    template <typename T>
    concept Sleeper = requires(T& sleeper, const T& view, double seconds) {
        { sleeper.sleep(seconds) } noexcept;
        { view.slack() } noexcept -> std::same_as<double>;
    };

    // Spani ze standardni knihovny. Jak presne je, urcuje system: ve Windows bez
    // zjemneneho casovace muze prestrelit i o 15 ms.
    struct ThreadSleeper
    {
        void sleep(double seconds) noexcept
        {
            std::this_thread::sleep_for(std::chrono::duration<double>(seconds));
        }

        double slack() const noexcept
        {
            return 0.002;
        }
    };

}
