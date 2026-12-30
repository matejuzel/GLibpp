#pragma once

#include "ControllerState.h"
#include "Log.h"

#include <array>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace GLibpp::Input
{

    // Herni ovladac, jak ho nasel backend pri hledani.
    struct FoundController
    {
        DeviceId id;
        std::string name;
    };

    // Jedno precteni otevreneho zarizeni: osy uz prevedene na -1..1 (osa,
    // kterou zarizeni nema, je 0) a drzena tlacitka (bit i = tlacitko i).
    struct ControllerReading
    {
        std::array<float, kControllerAxisCount> axes{};
        std::array<uint64_t, 2> down{};
    };

    // Co se od minula stalo - vstup ControllerSession::tick.
    struct ControllerEvents
    {
        bool deviceSignalled = false;  // otevrene zarizeni ohlasilo zmenu stavu
        bool devicesChanged = false;   // v systemu pribylo nebo ubylo zarizeni
        bool focused = false;          // okno je v popredi
    };

    // Co musi umet backend sezeni (DirectInput v programu, falesne zarizeni
    // v testech). Vsechny metody vola jen vlakno ovladace.
    //   enumerate()  pripojene herni ovladace; muze trvat dlouho
    //   open(i)      otevre i-te zarizeni z posledniho enumerate(); false =
    //                nepodarilo se. Vola se jen bez otevreneho zarizeni.
    //   read(out)    precte otevrene zarizeni; false = zarizeni je ztracene
    //                (odpojene, chyba) a ma se zavrit
    //   close()      zavre otevrene zarizeni
    template <typename B>
    concept ControllerBackend = requires(B& backend, size_t index, ControllerReading& reading)
    {
        { backend.enumerate() } -> std::same_as<std::vector<FoundController>>;
        { backend.open(index) } -> std::same_as<bool>;
        { backend.read(reading) } -> std::same_as<bool>;
        { backend.close() } -> std::same_as<void>;
    };

    // Zivotni cyklus jednoho herniho ovladace: hledani, otevreni, cteni,
    // ztrata, popredi okna. Cista logika bez hodin a bez Windows: cas a
    // udalosti dostava parametrem, zarizeni obsluhuje backend. Vysledek
    // publikuje jako celistve snimky do ControllerState (je jeho jediny
    // zapisovatel).
    //
    // Pravidla:
    //  1. start() hleda hned.
    //  2. Z nalezenych otevre prvni, pro ktere preferred(id); jinak prvni
    //     nalezene (aby ho videl vypis). Vzdy nejvys jedno otevrene zarizeni.
    //  3. Citelne je zarizeni az po prvnim hlaseni: po otevreni ceka na
    //     deviceSignalled a uspesne cteni. Hned po otevreni mohou osy
    //     ukazovat stred rozsahu - a stred pedalu je pul plynu.
    //  4. Neuspesne cteni = ztrata: zavrit, snimek necitelny, za
    //     kLostRetrySeconds hledat znovu.
    //  5. devicesChanged: hledat znovu, kdyz neni otevrene zadne zarizeni
    //     nebo otevrene neni preferovane (zapojeny volant vystrida gamepad);
    //     za kScanDelaySeconds od posledni zmeny a jeste jednou o
    //     kScanRetrySeconds pozdeji (zarizeni se v seznamu nekdy objevi se
    //     zpozdenim). S otevrenym preferovanym zarizenim se nehleda a
    //     naplanovane hledani se zrusi.
    //  6. devicesChanged a otevrene zarizeni, ktere se jeste neozvalo:
    //     zkusebni cteni (odpojeni jinak nema jak poznat). Neuspech = ztrata
    //     podle 4; uspech zarizeni citelnym neudela (pravidlo 3 plati dal).
    //  7. Citelne jen v popredi. Kazdy prechod do citelneho stavu zvysi
    //     ControllerSample::session.
    //  8. Zanik sezeni zarizeni zavre a publikuje necitelny snimek - i kdyz
    //     vlakno ovladace skonci vyjimkou, hra nezustane s poslednim stavem
    //     (napr. seslapnutym plynem).
    //
    // tick() vraci cas, kdy ho zavolat nejpozdeji znovu (odlozene hledani):
    // vzdy pozdeji nez now, nebo kNever = az pri dalsi udalosti.
    //
    // Zarizeni musi hlasit zmeny udalosti (deviceSignalled). Zarizeni, ktere
    // jen ceka na dotazovani, se nikdy nestane citelnym - volanty Logitech
    // udalosti hlasi.
    //
    // Vlakna: vse na jednom vlakne (vlakno ovladace).
    template <ControllerBackend Backend>
    class ControllerSession
    {
    public:
        static constexpr double kNever = std::numeric_limits<double>::infinity();
        static constexpr double kScanDelaySeconds = 0.3;
        static constexpr double kScanRetrySeconds = 1.0;
        static constexpr double kLostRetrySeconds = 0.5;

        // preferred: ktere zarizeni ma prednost (hostitel: zna pro nej profil).
        // Pripojeni a ztratu hlasi vzdy (Core::Log), se zapnutym verbose i
        // nalezena zarizeni, zmeny tlacitek a pohyb os (vypis pro prvni
        // zapojeni).
        ControllerSession(Backend& backend, ControllerState& out,
                          std::function<bool(DeviceId)> preferred, bool verbose)
            : m_backend(backend)
            , m_out(out)
            , m_preferred(std::move(preferred))
            , m_verbose(verbose)
        {
        }

        ~ControllerSession()
        {
            if (m_open)
            {
                closeDevice();
            }
            m_sample.readable = false;
            m_sample.id = DeviceId{};
            m_out.publish(m_sample);
        }

        ControllerSession(const ControllerSession&) = delete;
        ControllerSession& operator=(const ControllerSession&) = delete;

        // Prvni krok: hleda hned. Vraci totez co tick().
        double start(double now, bool focused)
        {
            m_scanAt = now;
            ControllerEvents events;
            events.focused = focused;
            return tick(now, events);
        }

        // Jedno probuzeni vlakna ovladace v case now (sekundy, neklesajici).
        double tick(double now, const ControllerEvents& events)
        {
            m_focused = events.focused;

            if (events.devicesChanged)
            {
                if (m_open && !m_heard && !events.deviceSignalled)
                {
                    probeDevice(now);
                }
                if (!holdsPreferred())
                {
                    m_scanAt = now + kScanDelaySeconds;
                    m_scanRetryPending = true;
                }
            }

            if (m_open && events.deviceSignalled)
            {
                m_heard = true;
            }
            if (m_open && m_heard)
            {
                readDevice(now);
            }

            if (!holdsPreferred() && now >= m_scanAt)
            {
                scan(now);
            }

            // s preferovanym zarizenim neni co hledat (ani opakovane): stary
            // cas by tick vratil uz prosly a vlakno by se tocilo naprazdno
            if (holdsPreferred())
            {
                m_scanAt = kNever;
                m_scanRetryPending = false;
            }

            publish();
            return m_scanAt;
        }

        // --- pro testy a vypis ---
        bool isOpen() const noexcept
        {
            return m_open;
        }

        DeviceId openDevice() const noexcept
        {
            return m_open ? m_openId : DeviceId{};
        }

        const ControllerSample& lastSample() const noexcept
        {
            return m_sample;
        }

    private:
        bool holdsPreferred() const
        {
            return m_open && m_openPreferred;
        }

        void loseDevice(double now)
        {
            Core::Log::info("ovladac: %s ztracen", m_openName.c_str());
            closeDevice();
            m_scanAt = now + kLostRetrySeconds;
        }

        // je zarizeni, ktere se od otevreni neozvalo, jeste pripojene?
        void probeDevice(double now)
        {
            ControllerReading ignored;
            if (!m_backend.read(ignored))
            {
                loseDevice(now);
            }
        }

        void readDevice(double now)
        {
            ControllerReading reading;
            if (!m_backend.read(reading))
            {
                loseDevice(now);
                return;
            }

            if (m_verbose)
            {
                logReading(reading);
            }

            m_sample.axes = reading.axes;
            m_sample.setButtons(reading.down);
            m_hasReading = true;
        }

        void scan(double now)
        {
            const std::vector<FoundController> found = m_backend.enumerate();

            if (m_verbose)
            {
                Core::Log::info("ovladac: nalezeno zarizeni: %zu", found.size());
                for (const FoundController& device : found)
                {
                    Core::Log::info("  %s %s%s", device.name.c_str(), idText(device.id).c_str(),
                              m_preferred(device.id) ? " (ma profil)" : " (bez profilu)");
                }
            }

            // poradi pokusu: preferovana, pak ostatni
            std::vector<size_t> order;
            for (size_t i = 0; i < found.size(); ++i)
            {
                if (m_preferred(found[i].id))
                {
                    order.push_back(i);
                }
            }
            const bool anyPreferred = !order.empty();
            for (size_t i = 0; i < found.size(); ++i)
            {
                if (!m_preferred(found[i].id))
                {
                    order.push_back(i);
                }
            }

            // otevrene (nepreferovane) zarizeni se vymeni jen za preferovane;
            // kdyby to otevrit neslo, zkusi se znovu i to puvodni
            if (m_open && !anyPreferred)
            {
                order.clear();
            }
            if (m_open && !order.empty())
            {
                closeDevice();
            }

            for (size_t i : order)
            {
                if (m_backend.open(i))
                {
                    m_open = true;
                    m_openId = found[i].id;
                    m_openName = found[i].name;
                    m_openPreferred = m_preferred(found[i].id);
                    m_heard = false;
                    m_hasReading = false;
                    m_sample.down = {};
                    m_sample.axes = {};
                    Core::Log::info("ovladac: otevren %s %s%s", m_openName.c_str(), idText(m_openId).c_str(),
                              m_openPreferred ? "" : " (bez profilu - hra ho nepouzije)");
                    break;
                }
                Core::Log::warning("ovladac: %s nejde otevrit", found[i].name.c_str());
            }

            if (m_scanRetryPending)
            {
                m_scanRetryPending = false;
                m_scanAt = now + kScanRetrySeconds;
            }
            else
            {
                m_scanAt = kNever;
            }
        }

        void closeDevice()
        {
            m_backend.close();
            m_open = false;
            m_openPreferred = false;
            m_heard = false;
            m_hasReading = false;
            m_openId = DeviceId{};
            m_sample.down = {};
            m_sample.axes = {};
        }

        void publish()
        {
            const bool readable = m_open && m_hasReading && m_focused;
            if (readable && !m_sample.readable)
            {
                ++m_sample.session;
            }
            m_sample.readable = readable;
            m_sample.id = m_open ? m_openId : DeviceId{};
            m_out.publish(m_sample);
        }

        void logReading(const ControllerReading& reading)
        {
            static constexpr const char* kAxisNames[kControllerAxisCount] = {
                "X", "Y", "Z", "RX", "RY", "RZ", "Slider0", "Slider1",
            };

            for (size_t axis = 0; axis < kControllerAxisCount; ++axis)
            {
                if (!m_hasReading || std::fabs(reading.axes[axis] - m_loggedAxes[axis]) > 0.1f)
                {
                    Core::Log::info("  osa %s: %.2f", kAxisNames[axis], static_cast<double>(reading.axes[axis]));
                    m_loggedAxes[axis] = reading.axes[axis];
                }
            }
            for (size_t button = 0; button < kControllerButtonCount; ++button)
            {
                const uint64_t bit = uint64_t(1) << (button % 64);
                const bool now = (reading.down[button / 64] & bit) != 0;
                const bool before = m_hasReading && (m_sample.down[button / 64] & bit) != 0;
                if (now != before)
                {
                    Core::Log::info("  tlacitko %zu: %s", button, now ? "stisk" : "pusteni");
                }
            }
        }

        static std::string idText(DeviceId id)
        {
            static constexpr char kHex[] = "0123456789ABCDEF";
            std::string text = "0000:0000";
            for (int i = 0; i < 4; ++i)
            {
                text[3 - i] = kHex[(id.vendor >> (4 * i)) & 0xF];
                text[8 - i] = kHex[(id.product >> (4 * i)) & 0xF];
            }
            return text;
        }

        Backend& m_backend;
        ControllerState& m_out;
        std::function<bool(DeviceId)> m_preferred;
        bool m_verbose;

        bool m_focused = false;
        bool m_open = false;
        bool m_openPreferred = false;
        bool m_heard = false;        // zarizeni se od otevreni ozvalo
        bool m_hasReading = false;   // a aspon jednou se uspesne precetlo
        DeviceId m_openId;
        std::string m_openName;

        double m_scanAt = kNever;
        bool m_scanRetryPending = false;

        ControllerSample m_sample;   // posledni publikovany snimek
        std::array<float, kControllerAxisCount> m_loggedAxes{};
    };

}
