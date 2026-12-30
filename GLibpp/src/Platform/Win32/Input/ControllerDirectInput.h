#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "ControllerState.h"

#include <atomic>
#include <functional>
#include <memory>

namespace GLibpp::Platform
{

    // Jak ostatni vlakna mluvi s vlaknem ovladace. Vlastni ho hostitel a musi
    // prezit vlakno ovladace i okno, ktere do nej zapisuje z callbacku.
    //
    // Vlakna: zapisuje vlakno okna (setFocused, notifyDevicesChanged) a
    // ridici vlakno (requestStop); cte vlakno ovladace. Vsechno jsou
    // atomicke priznaky a udalost, ktera vlakno ovladace probudi - nikdo
    // neceka.
    //
    // Konstruktor nevyhazuje: hostitel ho vytvari vzdy, i kdyz hra volant
    // necte. Kdyz udalost nejde vytvorit, wakeHandle() je nullptr a selze
    // az vlakno ovladace (ControllerReaderDirectInput::run).
    class ControllerControl
    {
        HANDLE m_wake;
        std::atomic<bool> m_stop{ false };
        std::atomic<bool> m_focused{ false };
        std::atomic<bool> m_devicesChanged{ false };

    public:
        ControllerControl();
        ~ControllerControl();

        ControllerControl(const ControllerControl&) = delete;
        ControllerControl& operator=(const ControllerControl&) = delete;

        // --- ostatni vlakna ---

        // Vlakno ovladace ma skoncit. Konecne; smi prijit i driv, nez zacne bezet.
        void requestStop() noexcept;

        // okno je / neni v popredi (fokus)
        void setFocused(bool focused) noexcept;

        // v systemu pribylo nebo ubylo zarizeni (WM_DEVICECHANGE)
        void notifyDevicesChanged() noexcept;

        // --- vlakno ovladace ---

        bool stopRequested() const noexcept
        {
            return m_stop.load(std::memory_order_acquire);
        }

        bool focused() const noexcept
        {
            return m_focused.load(std::memory_order_acquire);
        }

        // Prislo od minula oznameni o zmene zarizeni? Priznak se tim smaze.
        bool consumeDevicesChanged() noexcept
        {
            return m_devicesChanged.exchange(false, std::memory_order_acq_rel);
        }

        // udalost, kterou ostatni vlakna vlakno ovladace probouzeji
        HANDLE wakeHandle() const noexcept
        {
            return m_wake;
        }
    };

    // Ctecka herniho ovladace pres DirectInput 8 - telo vlakna ovladace.
    // O konkretnich zarizenich nevi nic: zarizeni s prednosti urci predikat
    // od hostitele a osy a tlacitka predava jako obecna cisla
    // (Input::ControllerState). Zivotni cyklus (hledani, otevreni, ztrata,
    // popredi) ridi Input::ControllerSession; tady je jen DirectInput a cekani.
    //
    // Vlakna: objekt vznika, bezi (run) a zanika na JEDNOM vlakne - vlakne
    // ovladace (Host::OwnedThread). DirectInput i zarizeni tak maji jedine
    // vlakno. S ostatnimi mluvi jen pres ControllerControl a
    // ControllerState::publish.
    //
    // Zarizeni se otevira s DISCL_BACKGROUND | DISCL_NONEXCLUSIVE: cte se i
    // na pozadi a popredi okna urcuje ControllerControl::focused.
    //
    // Chyby: kdyz DirectInput nejde vytvorit, vypise se to a ctecka bezi bez
    // zarizeni (ovladac je trvale necitelny). Vyjimku hazi jen tehdy, kdyz
    // nejde vytvorit udalost nebo selze cekani - hra pak jede bez volantu.
    //
    // window: okno nejvyssi urovne tohoto procesu; musi existovat, dokud
    // objekt nezanikne.
    class ControllerReaderDirectInput
    {
    public:
        ControllerReaderDirectInput(HWND window, ControllerControl& control, Input::ControllerState& out,
                                    std::function<bool(Input::DeviceId)> preferred, bool verbose);
        ~ControllerReaderDirectInput();

        ControllerReaderDirectInput(const ControllerReaderDirectInput&) = delete;
        ControllerReaderDirectInput& operator=(const ControllerReaderDirectInput&) = delete;

        // Hleda, otevira a cte zarizeni, dokud nekdo nezavola
        // ControllerControl::requestStop. Spi, dokud zarizeni nehlasi zmenu,
        // neprijde zprava od ostatnich vlaken nebo nenastane odlozene hledani.
        void run();

    private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };

}
