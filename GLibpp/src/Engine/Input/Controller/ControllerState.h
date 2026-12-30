#pragma once

#include "ZeroAllocTripleBuffer.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace GLibpp::Input
{

    // Osy herniho ovladace podle HID: tri posuvne (X, Y, Z), tri otocne
    // (RX, RY, RZ) a dva posuvniky. Co ktera osa znamena (volant, plyn, ...),
    // vi jen profil zarizeni (WheelProfiles.h), ne ovladac.
    enum class ControllerAxis : uint8_t { X, Y, Z, RX, RY, RZ, Slider0, Slider1, Count };

    inline constexpr size_t kControllerAxisCount = static_cast<size_t>(ControllerAxis::Count);
    inline constexpr size_t kControllerButtonCount = 128;

    // Identita USB zarizeni: vyrobce a vyrobek (VID, PID). {0, 0} = zadne.
    struct DeviceId
    {
        uint16_t vendor = 0;
        uint16_t product = 0;

        friend bool operator==(const DeviceId&, const DeviceId&) = default;
    };

    // Jedno hlaseni ovladace tak, jak ho predava vlakno ovladace logice:
    // identita, osy i tlacitka z JEDNOHO cteni zarizeni. Posila se cely
    // (ControllerState::publish), takze logika nikdy neuvidi osy jednoho
    // hlaseni s tlacitky nebo identitou jineho.
    struct ControllerSample
    {
        // Roste pokazde, kdyz se ovladac stane citelnym (prvni hlaseni po
        // pripojeni, navrat okna do popredi). Logika podle zmeny pozna, ze
        // predchozi krok s timto stavem nesouvisi (zadne hrany tlacitek).
        uint32_t session = 0;

        // Zarizeni je otevrene, ozvalo se a okno je v popredi. Kdyz ne,
        // ostatni hodnoty nic neznamenaji.
        bool readable = false;

        DeviceId id;

        // -1..1; osa, kterou zarizeni nema, je 0
        std::array<float, kControllerAxisCount> axes{};

        // tlacitka drzena pri tomto cteni, bit i = tlacitko i
        std::array<uint64_t, 2> down{};

        // Kolikrat bylo tlacitko stisknuto (modulo 2^16) - roste s kazdym
        // stiskem mezi dvema ctenimi zarizeni. Podle zmeny pozna logika i
        // stisk, ktery mezi dvema kroky zacal a skoncil.
        std::array<uint16_t, kControllerButtonCount> pressCount{};

        // Je tlacitko v tomto hlaseni drzene? (index mimo rozsah: ne)
        bool isDown(size_t index) const noexcept
        {
            return index < kControllerButtonCount && ((down[index / 64] >> (index % 64)) & 1u) != 0;
        }

        // Zapisovatel: nove precteny stav tlacitek. Kazde tlacitko, ktere
        // bylo pusteno a ted je drzene, zvysi svuj pressCount.
        void setButtons(const std::array<uint64_t, 2>& nowDown) noexcept
        {
            for (size_t i = 0; i < kControllerButtonCount; ++i)
            {
                const uint64_t bit = uint64_t(1) << (i % 64);
                const bool was = (down[i / 64] & bit) != 0;
                const bool is = (nowDown[i / 64] & bit) != 0;
                if (is && !was)
                {
                    ++pressCount[i];
                }
            }
            down = nowDown;
        }
    };

    // Stav jednoho herniho ovladace pro logiku s pevnym krokem - obecny, bez
    // znalosti zarizeni (osy a tlacitka jsou jen cisla).
    //
    // Vlakna: prave DVE. Vlakno ovladace ZAPISUJE (publish), vlakno logiky
    // CTE (update a dotazy). Mezi nimi jde cely snimek pres trojity buffer:
    // nikdo neceka, logika dostane vzdy nejnovejsi celistvy snimek a
    // mezilehle zahodi.
    //
    // Pravidla zmrazeneho stavu (jako u klaves, ButtonStates.h):
    //  - update() se vola JEDNOU na zacatku kazdeho kroku; do pristiho se nic
    //    nemeni;
    //  - stisk tlacitka mezi dvema kroky je videt aspon jeden krok, i kdyz
    //    posledni snimek uz tlacitko drzene nema (pozna se z pressCount);
    //    pocet stisku mezi kroky se nerozlisuje;
    //  - hrany (wasPressed, wasReleased) se vztahuji k predchozimu kroku
    //    TEZE session. Prvni krok nove session (nebo po necitelnem kroku)
    //    hrany nehlasi: tlacitko drzene pri pripojeni neni "prave stisknute";
    //  - necitelny snimek nehlasi nic: osy 0, zadne tlacitko, zadne hrany.
    //
    // Kvuli bufferu nejde objekt kopirovat.
    class ControllerState
    {
    public:

        ControllerState() = default;
        ControllerState(const ControllerState&) = delete;
        ControllerState& operator=(const ControllerState&) = delete;

        // --- ZAPIS (vlakno ovladace) ---

        // Preda logice cely snimek (kopii). Jediny zapisovatel.
        void publish(const ControllerSample& sample)
        {
            m_channel.get_write_buffer() = sample;
            m_channel.publish();
        }

        // --- CTENI (vlakno logiky) ---

        // Zmrazi stav pro tento krok; JEDNOU na zacatku kazdeho kroku.
        void update()
        {
            m_channel.update_reader();
            const ControllerSample& received = m_channel.get_read_buffer();

            if (!received.readable)
            {
                m_current = {};
                m_previous = {};
            }
            else if (!m_frozen.readable || received.session != m_frozen.session)
            {
                // novy zacatek: minuly krok s timto stavem nesouvisi
                m_current = received.down;
                m_previous = m_current;
            }
            else
            {
                m_previous = m_current;
                for (size_t i = 0; i < kControllerButtonCount; ++i)
                {
                    const bool pressedMeanwhile = received.pressCount[i] != m_frozen.pressCount[i];
                    const uint64_t bit = uint64_t(1) << (i % 64);
                    const bool down = (received.down[i / 64] & bit) != 0 || pressedMeanwhile;
                    if (down)
                    {
                        m_current[i / 64] |= bit;
                    }
                    else
                    {
                        m_current[i / 64] &= ~bit;
                    }
                }
            }

            m_frozen = received;
        }

        // Lze ovladac v tomto kroku cist? (pripojeny, ozval se, okno v popredi)
        bool isReadable() const noexcept
        {
            return m_frozen.readable;
        }

        // identita ovladace; {0, 0}, kdyz neni citelny
        DeviceId deviceId() const noexcept
        {
            return m_frozen.readable ? m_frozen.id : DeviceId{};
        }

        // poloha osy -1..1; 0, kdyz ovladac neni citelny
        float axis(ControllerAxis a) const noexcept
        {
            const size_t i = static_cast<size_t>(a);
            return (m_frozen.readable && i < kControllerAxisCount) ? m_frozen.axes[i] : 0.0f;
        }

        // Je tlacitko v tomto kroku drzene? Vcetne stisku, ktery mezi kroky
        // zacal a skoncil. (index mimo rozsah: ne)
        bool isDown(size_t index) const noexcept
        {
            return bit(m_current, index);
        }

        // Bylo tlacitko stisknuto presne v tomto kroku?
        bool wasPressed(size_t index) const noexcept
        {
            return bit(m_current, index) && !bit(m_previous, index);
        }

        // Bylo tlacitko uvolneno presne v tomto kroku?
        bool wasReleased(size_t index) const noexcept
        {
            return !bit(m_current, index) && bit(m_previous, index);
        }

        // Drzelo zarizeni tlacitko pri poslednim hlaseni pred timto krokem?
        // Na rozdil od isDown bez zapamatovanych stisku - pro tlacitka, ktera
        // vyjadruji polohu (sloty radici paky), ne udalost.
        bool isHeld(size_t index) const noexcept
        {
            return m_frozen.readable && m_frozen.isDown(index);
        }

    private:
        static bool bit(const std::array<uint64_t, 2>& bits, size_t index) noexcept
        {
            return index < kControllerButtonCount && ((bits[index / 64] >> (index % 64)) & 1u) != 0;
        }

        Core::ZeroAllocTripleBuffer<ControllerSample> m_channel;

        // jen vlakno logiky: snimek zmrazeny pro tento krok a tlacitka
        ControllerSample m_frozen;
        std::array<uint64_t, 2> m_current{};
        std::array<uint64_t, 2> m_previous{};
    };

}
