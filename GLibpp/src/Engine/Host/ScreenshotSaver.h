#pragma once

#include "HostPlatform.h"
#include "Log.h"
#include "Screenshot.h"
#include "Utf8Path.h"

#include <atomic>
#include <cstdio>
#include <ctime>
#include <exception>
#include <filesystem>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace GLibpp::Host
{

    // Kam ulozit snimek z okamziku when a pod jakym zacatkem jmena:
    // <slozka>/<RRRRMMDD>/<HHMMSS>, mistni cas. Kdyz tam uz soubor s tim jmenem
    // je (druhy snimek v teze sekunde), prida se _2, _3... Neprazdne wantedName
    // plati misto casu.
    inline std::filesystem::path screenshotPath(const std::filesystem::path& folder, const std::tm& when,
        const std::string& wantedName = {})
    {
        char day[32];
        char time[32];
        std::snprintf(day, sizeof(day), "%04d%02d%02d", when.tm_year + 1900, when.tm_mon + 1, when.tm_mday);
        std::snprintf(time, sizeof(time), "%02d%02d%02d", when.tm_hour, when.tm_min, when.tm_sec);
        const std::filesystem::path base = folder / day;
        const std::string first = wantedName.empty() ? std::string(time) : wantedName;
        std::string name = first;
        const auto taken = [&]
        {
            return std::filesystem::exists(base / (name + "_barva.png"))
                || std::filesystem::exists(base / (name + "_hloubka.png"));
        };
        for (int copy = 2; taken(); ++copy)
        {
            name = first + "_" + std::to_string(copy);
        }
        return base / name;
    }

    // Slozka snimku: absolutni, jak je; relativni v prvnim z mist, kde uz
    // existuje jeji prvni cast (jinak by Visual Studio, ktere spousti ze slozky
    // projektu, zakladalo dalsi work), a kdyz nikde, tak v fallback.
    inline std::filesystem::path screenshotFolder(const std::filesystem::path& folder,
        const std::vector<std::filesystem::path>& places, const std::filesystem::path& fallback)
    {
        if (folder.is_absolute() || folder.empty())
        {
            return folder;
        }
        for (const std::filesystem::path& place : places)
        {
            std::error_code ignored;
            if (std::filesystem::is_directory(place / *folder.begin(), ignored))
            {
                return place / folder;
            }
        }
        return fallback / folder;
    }

    // Uklada snimky na disk mimo vlakno vykreslovani: PNG se bali desetiny
    // sekundy az sekundy. Na kazdy snimek vznikne vlakno; dokud pracuje, dalsi
    // snimek se odmitne (nahlasi se). Destruktor na rozepsany snimek pocka.
    // Selhani se nahlasi a hra jede dal.
    template <typename OS>
    class ScreenshotSaver
    {
        std::filesystem::path folder;
        std::atomic<bool> busy{ false };
        std::atomic<bool> nameWaiting{ false };   // true: wantedName patri vlaknu vykreslovani
        std::string wantedName;
        std::thread thread;

    public:

        explicit ScreenshotSaver(std::filesystem::path folder)
            : folder(std::move(folder))
        {
        }

        ~ScreenshotSaver()
        {
            if (thread.joinable())
            {
                thread.join();
            }
        }

        ScreenshotSaver(const ScreenshotSaver&) = delete;
        ScreenshotSaver& operator=(const ScreenshotSaver&) = delete;

        // Pojmenuje pristi snimek (vlakno logiky); o snimek pak pozada volajici
        // sam. false = predchozi jeste neni hotovy, zkusit pozdeji.
        bool nameNext(const std::string& name)
        {
            if (!idle())
            {
                return false;
            }
            wantedName = name;
            nameWaiting.store(true, std::memory_order_release);
            return true;
        }

        // Neceka pojmenovany snimek a nic se nezapisuje?
        bool idle() const noexcept
        {
            return !nameWaiting.load(std::memory_order_acquire) && !busy.load(std::memory_order_acquire);
        }

        // Jen jedno vlakno (vykreslovani); na zapis neceka.
        void save(Render::Screenshot&& shot) noexcept
        {
            // jmeno zadane az behem ukladani patri pristimu snimku
            const bool named = nameWaiting.load(std::memory_order_acquire);
            start(std::move(shot), named ? wantedName : std::string());
            if (named)
            {
                nameWaiting.store(false, std::memory_order_release);
            }
        }

    private:

        void start(Render::Screenshot&& shot, std::string name) noexcept
        {
            if (shot.color.empty() && shot.depth.empty())
            {
                Core::Log::warning("snimek se neulozil: obraz nejde z backendu precist");
                return;
            }
            if (busy.load(std::memory_order_acquire))
            {
                Core::Log::warning("snimek se neulozil: predchozi se jeste zapisuje");
                return;
            }
            try
            {
                if (thread.joinable())
                {
                    thread.join();   // uz skoncilo
                }
                busy.store(true, std::memory_order_relaxed);
                thread = std::thread([this, shot = std::move(shot), name = std::move(name)]() noexcept
                {
                    OS::setThreadPriority(ThreadPriority::BelowNormal);
                    write(shot, name);
                    busy.store(false, std::memory_order_release);
                });
            }
            catch (const std::exception& error)
            {
                busy.store(false, std::memory_order_relaxed);
                Core::Log::error("snimek se neulozil: %s", error.what());
            }
        }

        void write(const Render::Screenshot& shot, const std::string& givenName) const noexcept
        {
            try
            {
                const std::time_t now = std::time(nullptr);
                std::tm local{};
                localtime_s(&local, &now);
                const std::filesystem::path path = screenshotPath(folder, local, givenName);
                std::filesystem::create_directories(path.parent_path());
                const auto file = [&](const char* suffix)
                {
                    std::filesystem::path whole = path;
                    whole += suffix;
                    return whole;
                };
                if (!shot.color.empty())
                {
                    OS::saveImage(file("_barva.png"), shot.color.width, shot.color.height, shot.color.color.data());
                }
                if (!shot.depth.empty())
                {
                    const Render::GrayImage image = Render::depthToImage(shot.depth, shot.range);
                    OS::saveImage(file("_hloubka.png"), image.width, image.height, image.pixels.data());
                }
                if (!shot.shadowMap.empty())
                {
                    const Render::GrayImage image = Render::shadowMapToImage(shot.shadowMap);
                    OS::saveImage(file("_stiny.png"), image.width, image.height, image.pixels.data());
                }
                const std::string name = Core::pathToUtf8(path);
                if (shot.range.valid())
                {
                    Core::Log::info("snimek ulozen: %s_*.png (hloubka: near %g m bila, far %g m cerna)", name.c_str(),
                                    static_cast<double>(shot.range.nearZ), static_cast<double>(shot.range.farZ));
                }
                else
                {
                    Core::Log::info("snimek ulozen: %s_*.png", name.c_str());
                }
            }
            catch (const std::exception& error)
            {
                Core::Log::error("snimek se neulozil: %s", error.what());
            }
            catch (...)
            {
                Core::Log::error("snimek se neulozil");
            }
        }
    };

}
