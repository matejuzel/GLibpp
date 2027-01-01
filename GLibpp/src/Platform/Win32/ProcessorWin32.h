#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <new>
#include <thread>
#include <vector>

namespace GLibpp::Platform
{

    // Kolik fyzickych jader procesor ma (usporna se pocitaji taky); aspon 1.
    // Kdyz to Windows nereknou, pocet logickych.
    inline uint32_t physicalCoreCount() noexcept
    {
        uint32_t cores = 0;
        try
        {
            DWORD bytes = 0;
            GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &bytes);
            std::vector<std::byte> records(bytes);
            const auto first = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(records.data());
            if (bytes > 0 && GetLogicalProcessorInformationEx(RelationProcessorCore, first, &bytes))
            {
                // zaznamy maji ruznou delku, kazdy je jedno jadro
                DWORD at = 0;
                while (at < bytes)
                {
                    const DWORD size = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(records.data() + at)->Size;
                    if (size == 0)
                    {
                        break;
                    }
                    at += size;
                    ++cores;
                }
            }
        }
        catch (const std::bad_alloc&)
        {
            cores = 0;
        }
        return cores > 0 ? cores : std::max(1u, std::thread::hardware_concurrency());
    }

}
