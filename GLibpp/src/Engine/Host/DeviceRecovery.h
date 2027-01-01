#pragma once

#include <chrono>
#include <cstdint>
#include <deque>

namespace GLibpp::Host
{

    // Kolikrat se ma vykreslovani po ztracene karte zkouset spustit znovu (Chyba-39).
    // Karta, ktera se ztraci porad dokola, by jinak program drzela v nekonecnem
    // obnovovani. Patri vlaknu logiky.
    class DeviceRecovery
    {
        std::deque<std::chrono::steady_clock::time_point> losses;

    public:

        static constexpr size_t kMostLosses = 3;
        static constexpr std::chrono::seconds kPeriod{ 60 };

        // ovladac se po restartu muze par sekund vzpamatovavat
        static constexpr uint32_t kAttempts = 5;
        static constexpr std::chrono::milliseconds kPause{ 1000 };

        // Karta se prave ztratila; false = za posledni kPeriod uz po kMostLosses-te,
        // dal to nema cenu zkouset.
        bool mayRecover(std::chrono::steady_clock::time_point now)
        {
            while (!losses.empty() && now - losses.front() > kPeriod)
            {
                losses.pop_front();
            }
            losses.push_back(now);
            return losses.size() < kMostLosses;
        }
    };

}
