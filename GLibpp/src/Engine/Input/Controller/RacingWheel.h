#pragma once

#include "AxisMapping.h"
#include "ControllerState.h"
#include "WheelProfiles.h"

#include <cstddef>
#include <cstdint>

namespace GLibpp::Input
{

    // Tlacitka volantu, ktera hra muze cist. Dalsi (D-pad, kolecko, tlacitka
    // na kulise) pribudou, az je nejaka hra bude potrebovat - kazde dostane
    // svuj index v profilech (WheelProfiles.h).
    enum class WheelButton : uint8_t
    {
        ShiftUp,     // prave padlo pod volantem
        ShiftDown,   // leve padlo
        Count
    };

    // Herni volant s pedaly a radici pakou, jak ho vidi hra: hodnoty, ktere
    // nezavisi na zarizeni. Ktery volant je pripojeny a jak hlasi sve osy a
    // tlacitka, resi engine (profil zarizeni, WheelProfiles.h) - hra cte jen
    // tohle, pres LogicStep::input.wheel.
    //
    // Stav je zmrazeny pro krok logiky jako klavesnice a mys: behem kroku se
    // nemeni a hrany se vztahuji k predchozimu kroku. Identita, osy i
    // tlacitka jsou z jednoho hlaseni zarizeni.
    //
    // Hostitel ctecku volantu spousti jen na zadost hry
    // (Host::Settings::racingWheel); bez ni je volant trvale neaktivni.
    //
    // Vlakna: vlakno ovladace zapisuje (device().publish), vlakno logiky
    // zmrazi (update) a cte. Hra dostava jen konstantni odkaz, takze muze
    // jen cist.
    class RacingWheel
    {
    public:

        // --- CTENI (vlakno logiky) ---

        // Pochazeji hodnoty z volantu? False, kdyz neni nic pripojene (nebo
        // se volant od pripojeni jeste neozval - pohnout s nim), kdyz engine
        // pripojene zarizeni nezna (nema pro nej profil), nebo kdyz okno neni
        // v popredi. Pak jsou vsechny hodnoty klidove: rejd 0, pedaly 0,
        // prevod 0 (neutral), zadne tlacitko - a hra ma ridit jinak
        // (klavesnici).
        bool isActive() const noexcept
        {
            return m_profile != nullptr;
        }

        // Rejd: -1 plny rejd vlevo, 0 stred, +1 plny rejd vpravo, linearne
        // pres cely rozsah otaceni volantu (kolik je to stupnu, zalezi na
        // zarizeni a jeho nastaveni). Pozor na znamenko: kladne je VPRAVO.
        float steering() const noexcept
        {
            return isActive() ? m_device.axis(m_profile->steering) : 0.0f;
        }

        // Pedaly 0..1: 0 pusteny, 1 seslapnuty. Chveni v klidu dava presne 0
        // a plne seslapnuti presne 1 (pasma viz pedalTravel, AxisMapping.h).
        float throttle() const noexcept
        {
            return pedal(m_profile ? &m_profile->throttle : nullptr);
        }

        float brake() const noexcept
        {
            return pedal(m_profile ? &m_profile->brake : nullptr);
        }

        // Spojka 0..1: 0 pustena (motor spojen s koly), 1 seslapnuta (rozpojeno).
        float clutch() const noexcept
        {
            return pedal(m_profile ? &m_profile->clutch : nullptr);
        }

        // Poloha H-kulisy: -1 zpatecka, 0 neutral, 1..6 prevod. Je to poloha
        // paky podle posledniho hlaseni zarizeni pred krokem, ne udalost:
        // slot projety rychleji nez krok se neukaze. Hlasi-li zarizeni vic
        // slotu naraz, je to neutral.
        // Chybejici radici paku poznat nejde (G29 se prodava bez ni): pak je
        // trvale 0, stejne jako v neutralu. Hra, ktera radi kulisou, ma mit
        // i nahradni razeni padly.
        int gear() const noexcept
        {
            if (!isActive())
            {
                return 0;
            }

            int found = 0;
            int count = 0;
            for (size_t slot = 0; slot < m_profile->gearButtons.size(); ++slot)
            {
                if (m_device.isHeld(m_profile->gearButtons[slot]))
                {
                    found = (slot == 0) ? -1 : static_cast<int>(slot);
                    ++count;
                }
            }
            return count == 1 ? found : 0;
        }

        // Tlacitka: drzene v tomto kroku / stisknute / uvolnene presne v tomto
        // kroku. Stisk kratsi nez krok je videt jeden krok. Tlacitko drzene
        // ve chvili, kdy se volant stane aktivnim (pripojeni, navrat okna do
        // popredi), se jako stisk nehlasi.
        bool isDown(WheelButton b) const noexcept
        {
            return isActive() && m_device.isDown(buttonIndex(b));
        }

        bool wasPressed(WheelButton b) const noexcept
        {
            return isActive() && m_device.wasPressed(buttonIndex(b));
        }

        bool wasReleased(WheelButton b) const noexcept
        {
            return isActive() && m_device.wasReleased(buttonIndex(b));
        }

        // --- HOSTITEL ---

        // Zapisova strana pro vlakno ovladace (ControllerState::publish).
        ControllerState& device() noexcept
        {
            return m_device;
        }

        // Zmrazi stav pro tento krok a vybere profil podle identity
        // zarizeni; JEDNOU na zacatku kazdeho kroku (LogicPipeline::step).
        void update()
        {
            m_device.update();
            m_profile = m_device.isReadable() ? findWheelProfile(m_device.deviceId()) : nullptr;
        }

    private:
        float pedal(const PedalAxis* axis) const noexcept
        {
            return axis ? pedalTravel(m_device.axis(axis->axis), axis->restAtMax) : 0.0f;
        }

        size_t buttonIndex(WheelButton b) const noexcept
        {
            switch (b)
            {
            case WheelButton::ShiftUp:   return m_profile->shiftUp;
            case WheelButton::ShiftDown: return m_profile->shiftDown;
            default:                     return kControllerButtonCount;  // mimo rozsah: nic
            }
        }

        ControllerState m_device;
        const WheelProfile* m_profile = nullptr;   // jen vlakno logiky; nullptr = neaktivni
    };

}
