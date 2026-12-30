#pragma once

#include "ControllerState.h"

#include <array>
#include <cstdint>

namespace GLibpp::Input
{

    // Profily volantu: JEDINE misto v enginu, ktere zna konkretni zarizeni.
    // Rika, ktera osa ovladace je volant a ktery pedal, kterym koncem osy je
    // pedal v klidu a ktera tlacitka jsou sloty radici paky a padla. Hra profily
    // nevidi - cte Input::RacingWheel.
    //
    // Hodnoty NEJSOU overene na zarizeni (backlog Funkce-6). Opravuji se tady,
    // podle vypisu pri prvnim zapojeni (Host::Settings::racingWheelLog).
    // Rozlozeni pedalu zavisi i na ovladaci Logitechu na stroji, a to pri
    // stejnem VID:PID: tabulka predpoklada nainstalovany G HUB / Logitech
    // Gaming Software s vypnutymi "kombinovanymi pedaly" (plyn Y, brzda RZ,
    // spojka Slider0). Bez nej hlasi surove HID spojku Y, plyn Z a brzdu RZ.
    // Rozbor: docs/analyzy/2026-12-10-volant-api.md.

    // Osa pedalu: ktera osa ovladace a kterym koncem hlasi pusteny pedal.
    struct PedalAxis
    {
        ControllerAxis axis;
        bool restAtMax;   // pusteny pedal = +1 (true) nebo -1 (false)
    };

    struct WheelProfile
    {
        const char* name;
        DeviceId id;

        ControllerAxis steering;    // -1 plny rejd vlevo, +1 vpravo
        PedalAxis throttle;
        PedalAxis brake;
        PedalAxis clutch;

        // tlacitka slotu H-kulisy: [0] zpatecka, [1..6] prevody 1-6
        std::array<uint8_t, 7> gearButtons;

        // padla pod volantem: prave radi nahoru, leve dolu
        uint8_t shiftUp;
        uint8_t shiftDown;
    };

    inline constexpr std::array<WheelProfile, 2> kWheelProfiles = { {
        // Logitech G27 v nativnim rezimu (900 st.). Bez ovladace Logitechu se
        // hlasi v rezimu kompatibility 046D:C294 (200 st., spojene pedaly) -
        // pro ten profil neni.
        {
            "Logitech G27",
            DeviceId{ 0x046D, 0xC29B },
            ControllerAxis::X,
            PedalAxis{ ControllerAxis::Y, true },
            PedalAxis{ ControllerAxis::RZ, true },
            PedalAxis{ ControllerAxis::Slider0, true },
            { 14, 8, 9, 10, 11, 12, 13 },
            0, 1
        },
        // Logitech G29, prepinac na volantu v poloze PS3 (v poloze PS4 se
        // hlasi jako 046D:C260 - pro ten profil neni). Radici paka Driving
        // Force Shifter je prislusenstvi; bez ni jsou sloty trvale pustene.
        {
            "Logitech G29",
            DeviceId{ 0x046D, 0xC24F },
            ControllerAxis::X,
            PedalAxis{ ControllerAxis::Y, true },
            PedalAxis{ ControllerAxis::RZ, true },
            PedalAxis{ ControllerAxis::Slider0, true },
            { 18, 12, 13, 14, 15, 16, 17 },
            4, 5
        },
    } };

    // Profil zarizeni s danou identitou; nullptr = engine zarizeni nezna.
    inline const WheelProfile* findWheelProfile(DeviceId id) noexcept
    {
        for (const WheelProfile& p : kWheelProfiles)
        {
            if (p.id == id)
            {
                return &p;
            }
        }
        return nullptr;
    }

}
