// Testy herniho volantu (backlog Funkce-6, navrh v docs/analyzy/2026-12-10-volant-api.md).
//
// 0) Prevody os (AxisMapping.h): normalizeAxis, pedalTravel - hranice, pasma,
//    obe orientace pedalu, orez, NaN.
// 1) Prenos (ControllerState): celistvy snimek, zmrazeni, kratky stisk mezi
//    kroky pres citac, hrany jen v ramci jedne session, necitelny snimek.
// 2) Profily (WheelProfiles.h) jako data: unikatni ID, ruzne osy, tlacitka
//    v rozsahu a ruzna.
// 3) Volant pro hru (RacingWheel) pro kazdy profil: klidove hodnoty bez
//    volantu, nezname zarizeni, rejd, pedaly, kulisa, padla.
// 4) Zivotni cyklus (ControllerSession) s falesnym zarizenim: hledani, vyber,
//    citelne az po prvnim hlaseni, popredi, ztrata, vymena, odlozene hledani.
// 5) Prevod DIJOYSTATE2 (platforma).
// 6) Krok logiky volant zmrazi pred update hry.
//
// Zadny test nepotrebuje zarizeni ani okno.

#include "TestRunner.h"

#include "AxisMapping.h"
#include "ControllerSession.h"
#include "ControllerState.h"
#include "DirectInputJoyState.h"
#include "GameLogic.h"
#include "LogicPipeline.h"
#include "LogicSnapshot.h"
#include "RacingWheel.h"
#include "WheelProfiles.h"

#include <cmath>
#include <limits>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace GLibpp;
using GLibppTests::check;
using GLibppTests::nearlyEqual;
using GLibppTests::section;

namespace
{

    using Input::ControllerAxis;
    using Input::ControllerSample;
    using Input::ControllerState;
    using Input::DeviceId;
    using Input::WheelButton;
    using Input::WheelProfile;

    size_t axisIndex(ControllerAxis a)
    {
        return static_cast<size_t>(a);
    }

    void setButton(ControllerSample& s, size_t index, bool down)
    {
        std::array<uint64_t, 2> bits = s.down;
        const uint64_t bit = uint64_t(1) << (index % 64);
        if (down)
        {
            bits[index / 64] |= bit;
        }
        else
        {
            bits[index / 64] &= ~bit;
        }
        s.setButtons(bits);
    }

    // ---------------------------------------------------------------- 0) prevody

    void testAxisMapping()
    {
        section("volant: prevody os (normalizeAxis, pedalTravel)");

        check(Input::normalizeAxis(-32768, -32768, 32767) == -1.0f, "normalizeAxis: minimum je -1");
        check(Input::normalizeAxis(32767, -32768, 32767) == 1.0f, "normalizeAxis: maximum je +1");
        check(nearlyEqual(Input::normalizeAxis(0, 0, 100), -1.0f) && nearlyEqual(Input::normalizeAxis(50, 0, 100), 0.0f)
              && nearlyEqual(Input::normalizeAxis(75, 0, 100), 0.5f), "normalizeAxis: linearne mezi min a max (i pro rozsah 0..100)");
        check(Input::normalizeAxis(-50000, -32768, 32767) == -1.0f && Input::normalizeAxis(50000, -32768, 32767) == 1.0f,
              "normalizeAxis: hodnota mimo rozsah se orizne");
        check(Input::normalizeAxis(5, 10, 10) == 0.0f && Input::normalizeAxis(5, 20, 10) == 0.0f,
              "normalizeAxis: neplatny rozsah (max <= min) dava 0");

        // pusteny pedal hlasi +1 (restAtMax)
        check(Input::pedalTravel(1.0f, true) == 0.0f, "pedal (klid na +1): pusteny = 0");
        check(Input::pedalTravel(-1.0f, true) == 1.0f, "pedal (klid na +1): seslapnuty = 1");
        check(Input::pedalTravel(-1.0f, false) == 0.0f && Input::pedalTravel(1.0f, false) == 1.0f,
              "pedal (klid na -1): pusteny = 0, seslapnuty = 1");

        // zdvih 2 % (pod pasmem 3 %) -> 0; zdvih 99 % (nad 98 %) -> 1
        check(Input::pedalTravel(0.96f, true) == 0.0f, "pedal: chveni v klidovem pasmu (2 % zdvihu) dava presne 0");
        check(Input::pedalTravel(-0.98f, true) == 1.0f, "pedal: posledni 2 % zdvihu davaji presne 1");
        check(Input::pedalTravel(-0.94f, true) < 1.0f, "pedal: 97 % zdvihu jeste neni plne seslapnuti");

        // pul zdvihu: (0.5 - 0.03) / 0.95
        check(nearlyEqual(Input::pedalTravel(0.0f, true), 0.47f / 0.95f), "pedal: mezi pasmy linearne roztazeno (pul zdvihu = 0,4947)");
        check(nearlyEqual(Input::pedalTravel(0.0f, false), 0.47f / 0.95f), "pedal: totez pro klid na -1");

        check(Input::pedalTravel(3.0f, true) == 0.0f && Input::pedalTravel(-3.0f, true) == 1.0f, "pedal: osa mimo -1..1 se orizne");
        check(Input::pedalTravel(std::numeric_limits<float>::quiet_NaN(), true) == 0.0f, "pedal: NaN je pusteny pedal");
    }

    // ---------------------------------------------------------------- 1) prenos

    ControllerSample readableSample(uint32_t session, DeviceId id)
    {
        ControllerSample s;
        s.session = session;
        s.readable = true;
        s.id = id;
        return s;
    }

    void testControllerState()
    {
        section("volant: prenos snimku (ControllerState)");

        const DeviceId idA{ 0x1111, 0x0001 };
        const DeviceId idB{ 0x2222, 0x0002 };

        {
            ControllerState c;
            c.update();
            check(!c.isReadable() && c.deviceId() == DeviceId{} && c.axis(ControllerAxis::X) == 0.0f && !c.isDown(0),
                  "prenos: bez jedineho snimku neni nic citelne");
        }
        {
            ControllerState c;
            ControllerSample s = readableSample(1, idA);
            s.axes[axisIndex(ControllerAxis::Z)] = 0.25f;
            c.publish(s);
            check(!c.isReadable(), "prenos: snimek neni videt, dokud neprobehne update");
            c.update();
            check(c.isReadable() && c.deviceId() == idA && c.axis(ControllerAxis::Z) == 0.25f,
                  "prenos: po update je videt identita i osy snimku");
        }
        {
            // dva snimky mezi kroky: logika vidi jen ten posledni, cely
            ControllerState c;
            ControllerSample a = readableSample(1, idA);
            a.axes[0] = -0.5f;
            setButton(a, 3, true);
            ControllerSample b = readableSample(2, idB);
            b.axes[0] = 0.75f;
            setButton(b, 7, true);
            c.publish(a);
            c.publish(b);
            c.update();
            check(c.deviceId() == idB && c.axis(ControllerAxis::X) == 0.75f && c.isDown(7) && !c.isDown(3),
                  "prenos: identita, osy i tlacitka jsou z jednoho (posledniho) snimku");
        }
        {
            // hrany v ramci jedne session
            ControllerState c;
            ControllerSample s = readableSample(1, idA);
            c.publish(s);
            c.update();
            setButton(s, 5, true);
            c.publish(s);
            c.update();
            check(c.isDown(5) && c.wasPressed(5) && !c.wasReleased(5), "prenos: stisk je drzeny a prave stisknuty");
            c.update();
            check(c.isDown(5) && !c.wasPressed(5), "prenos: drzene tlacitko v dalsim kroku neni znovu stisknute");
            setButton(s, 5, false);
            c.publish(s);
            c.update();
            check(!c.isDown(5) && c.wasReleased(5) && !c.wasPressed(5), "prenos: pusteni je prave uvolnene");
        }
        {
            // kratky stisk mezi dvema kroky: posledni snimek uz tlacitko nema
            ControllerState c;
            ControllerSample s = readableSample(1, idA);
            c.publish(s);
            c.update();
            setButton(s, 9, true);
            c.publish(s);
            setButton(s, 9, false);
            c.publish(s);
            c.update();
            check(c.isDown(9) && c.wasPressed(9), "prenos: stisk zacaty i skonceny mezi kroky je videt jeden krok (citac stisku)");
            check(!c.isHeld(9), "prenos: isHeld zapamatovany stisk nehlasi (poloha pri poslednim hlaseni)");
            c.update();
            check(!c.isDown(9) && c.wasReleased(9), "prenos: krok pote je tlacitko pustene");
        }
        {
            // tlacitko drzene ve chvili, kdy se ovladac stane citelnym
            ControllerState c;
            ControllerSample s = readableSample(1, idA);
            setButton(s, 4, true);
            c.publish(s);
            c.update();
            check(c.isDown(4) && !c.wasPressed(4), "prenos: tlacitko drzene pri zacatku session je drzene, ale ne prave stisknute");
            check(c.isHeld(4), "prenos: isHeld hlasi drzene tlacitko");

            // nova session bez necitelneho kroku mezi (vymena zarizeni)
            ControllerSample t = readableSample(2, idB);
            setButton(t, 4, true);
            setButton(t, 6, true);
            c.publish(t);
            c.update();
            check(c.isDown(6) && !c.wasPressed(6) && !c.wasReleased(4), "prenos: nova session nehlasi zadne hrany");
        }
        {
            // necitelny snimek
            ControllerState c;
            ControllerSample s = readableSample(1, idA);
            s.axes[0] = 0.5f;
            setButton(s, 2, true);
            c.publish(s);
            c.update();
            ControllerSample off = s;
            off.readable = false;
            c.publish(off);
            c.update();
            check(!c.isReadable() && c.deviceId() == DeviceId{} && c.axis(ControllerAxis::X) == 0.0f,
                  "prenos: necitelny snimek: zadna identita, osy 0");
            check(!c.isDown(2) && !c.wasReleased(2) && !c.isHeld(2), "prenos: necitelny snimek nehlasi tlacitka ani hrany");

            // znovu citelny se stejnou session (zapisovatel by nemel, ale
            // logika i tak nehlasi hrany - minuly krok nebyl citelny)
            c.publish(s);
            c.update();
            check(c.isDown(2) && !c.wasPressed(2), "prenos: navrat po necitelnem kroku nehlasi stisk drzeneho tlacitka");
        }
        {
            ControllerState c;
            c.publish(readableSample(1, idA));
            c.update();
            check(!c.isDown(500) && !c.wasPressed(500) && !c.isHeld(500), "prenos: index mimo rozsah neni stisknuty");
        }
        {
            ControllerSample s;
            setButton(s, 70, true);
            setButton(s, 70, true);
            setButton(s, 70, false);
            setButton(s, 70, true);
            check(s.pressCount[70] == 2 && s.isDown(70), "snimek: citac stisku roste jen s prechodem pusteno -> drzeno");
        }
    }

    // ---------------------------------------------------------------- 2) profily

    void testProfiles()
    {
        section("volant: profily zarizeni (data)");

        std::set<uint32_t> ids;
        for (const WheelProfile& p : Input::kWheelProfiles)
        {
            const std::string name = p.name;
            ids.insert((uint32_t(p.id.vendor) << 16) | p.id.product);

            check(Input::findWheelProfile(p.id) == &p, name + ": findWheelProfile najde tento profil");

            const std::set<ControllerAxis> axes = { p.steering, p.throttle.axis, p.brake.axis, p.clutch.axis };
            check(axes.size() == 4, name + ": volant a tri pedaly jsou ctyri ruzne osy");

            std::set<uint8_t> buttons(p.gearButtons.begin(), p.gearButtons.end());
            buttons.insert(p.shiftUp);
            buttons.insert(p.shiftDown);
            check(buttons.size() == p.gearButtons.size() + 2, name + ": sloty kulisy a padla jsou ruzna tlacitka");
            check(*buttons.rbegin() < Input::kControllerButtonCount, name + ": vsechna tlacitka jsou v rozsahu ovladace");
        }
        check(ids.size() == Input::kWheelProfiles.size(), "profily: kazdy ma jine ID zarizeni");
        check(Input::findWheelProfile(DeviceId{ 0x046D, 0xC294 }) == nullptr, "profily: rezim kompatibility (C294) profil nema");
        check(Input::findWheelProfile(DeviceId{}) == nullptr, "profily: zadne zarizeni ({0,0}) profil nema");
    }

    // ---------------------------------------------------------------- 3) volant

    // osa pedalu pro zadany zdvih (0..1) podle profilu
    float pedalAxisValue(const Input::PedalAxis& pedal, float travel)
    {
        return pedal.restAtMax ? 1.0f - 2.0f * travel : 2.0f * travel - 1.0f;
    }

    // snimek profilu s pustenymi pedaly
    ControllerSample wheelAtRest(const WheelProfile& p, uint32_t session)
    {
        ControllerSample s = readableSample(session, p.id);
        s.axes[axisIndex(p.throttle.axis)] = pedalAxisValue(p.throttle, 0.0f);
        s.axes[axisIndex(p.brake.axis)] = pedalAxisValue(p.brake, 0.0f);
        s.axes[axisIndex(p.clutch.axis)] = pedalAxisValue(p.clutch, 0.0f);
        return s;
    }

    bool isNeutral(const Input::RacingWheel& w)
    {
        return !w.isActive() && w.steering() == 0.0f && w.throttle() == 0.0f && w.brake() == 0.0f
            && w.clutch() == 0.0f && w.gear() == 0
            && !w.isDown(WheelButton::ShiftUp) && !w.isDown(WheelButton::ShiftDown)
            && !w.wasPressed(WheelButton::ShiftUp) && !w.wasReleased(WheelButton::ShiftUp);
    }

    void testRacingWheel()
    {
        section("volant: RacingWheel pro hru");

        {
            Input::RacingWheel w;
            w.update();
            check(isNeutral(w), "volant: bez zarizeni neaktivni a vsechny hodnoty klidove");
        }
        {
            // nezname zarizeni s pohnutymi osami a stisknutymi tlacitky
            Input::RacingWheel w;
            ControllerSample s = readableSample(1, DeviceId{ 0x1234, 0x5678 });
            for (float& a : s.axes)
            {
                a = -0.7f;
            }
            std::array<uint64_t, 2> all{ ~uint64_t(0), ~uint64_t(0) };
            s.setButtons(all);
            w.device().publish(s);
            w.update();
            check(isNeutral(w), "volant: zarizeni bez profilu je neaktivni a nic nehlasi");
        }

        for (const WheelProfile& p : Input::kWheelProfiles)
        {
            const std::string name = std::string("volant (") + p.name + "): ";

            Input::RacingWheel w;
            ControllerSample s = wheelAtRest(p, 1);
            w.device().publish(s);
            w.update();
            check(w.isActive(), name + "zname zarizeni je aktivni");
            check(w.throttle() == 0.0f && w.brake() == 0.0f && w.clutch() == 0.0f, name + "pustene pedaly = 0");
            check(w.steering() == 0.0f && w.gear() == 0, name + "volant ve stredu, kulisa v neutralu");

            s.axes[axisIndex(p.steering)] = -0.5f;
            s.axes[axisIndex(p.throttle.axis)] = pedalAxisValue(p.throttle, 1.0f);
            s.axes[axisIndex(p.brake.axis)] = pedalAxisValue(p.brake, 0.5f);
            s.axes[axisIndex(p.clutch.axis)] = pedalAxisValue(p.clutch, 1.0f);
            w.device().publish(s);
            w.update();
            check(w.steering() == -0.5f, name + "rejd je osa volantu (-0,5 = pul doleva)");
            check(w.throttle() == 1.0f, name + "plyn seslapnuty = 1");
            check(nearlyEqual(w.brake(), 0.47f / 0.95f), name + "brzda v pulce zdvihu (s pasmy)");
            check(w.clutch() == 1.0f, name + "spojka seslapnuta = 1");

            // kulisa: kazdy slot
            for (size_t slot = 0; slot < p.gearButtons.size(); ++slot)
            {
                ControllerSample g = s;
                setButton(g, p.gearButtons[slot], true);
                w.device().publish(g);
                w.update();
                const int expected = slot == 0 ? -1 : static_cast<int>(slot);
                check(w.gear() == expected, name + "slot " + std::to_string(slot) + " kulisy = prevod " + std::to_string(expected));
            }
            {
                ControllerSample g = s;
                setButton(g, p.gearButtons[2], true);
                setButton(g, p.gearButtons[3], true);
                w.device().publish(g);
                w.update();
                check(w.gear() == 0, name + "dva sloty naraz = neutral");
            }
            {
                // slot projety mezi kroky: poloha paky je neutral
                ControllerSample g = s;
                setButton(g, p.gearButtons[1], true);
                setButton(g, p.gearButtons[1], false);
                w.device().publish(g);
                w.update();
                check(w.gear() == 0, name + "slot projety rychleji nez krok se jako prevod neukaze");
            }

            // padla
            {
                ControllerSample g = s;
                w.device().publish(g);
                w.update();
                setButton(g, p.shiftUp, true);
                w.device().publish(g);
                w.update();
                check(w.wasPressed(WheelButton::ShiftUp) && w.isDown(WheelButton::ShiftUp) && !w.isDown(WheelButton::ShiftDown),
                      name + "prave padlo = ShiftUp, prave stisknute");
                setButton(g, p.shiftUp, false);
                setButton(g, p.shiftDown, true);
                w.device().publish(g);
                w.update();
                check(w.wasReleased(WheelButton::ShiftUp) && w.wasPressed(WheelButton::ShiftDown), name + "leve padlo = ShiftDown");
            }
            {
                // padlo drzene ve chvili aktivace (navrat okna do popredi)
                Input::RacingWheel v;
                ControllerSample g = wheelAtRest(p, 5);
                setButton(g, p.shiftUp, true);
                v.device().publish(g);
                v.update();
                check(v.isDown(WheelButton::ShiftUp) && !v.wasPressed(WheelButton::ShiftUp),
                      name + "padlo drzene pri aktivaci neni stisk (neprehodi prevod)");
            }

            // okno na pozadi / odpojeni
            {
                ControllerSample off = s;
                setButton(off, p.shiftDown, true);
                setButton(off, p.gearButtons[1], true);
                off.readable = false;
                w.device().publish(off);
                w.update();
                check(isNeutral(w), name + "necitelny snimek (pozadi, odpojeni) = neaktivni a klidove hodnoty");
            }
        }
    }

    // ---------------------------------------------------------------- 4) sezeni

    const DeviceId kWheelId{ 0x046D, 0xC24F };
    const DeviceId kPadId{ 0x045E, 0x028E };
    const DeviceId kOtherWheelId{ 0x046D, 0xC29B };

    struct FakeBackend
    {
        std::vector<Input::FoundController> attached;   // co je prave pripojeno
        std::vector<Input::FoundController> lastFound;
        std::set<uint32_t> unopenable;                 // ID, ktera nejde otevrit
        int enumerateCalls = 0;
        int openCount = 0;                             // kolik je prave otevreno
        int maxOpenCount = 0;
        int opens = 0;                                 // kolikrat se otevrelo
        DeviceId openId;
        bool lose = false;                             // dalsi read selze
        Input::ControllerReading next;

        static uint32_t key(DeviceId id)
        {
            return (uint32_t(id.vendor) << 16) | id.product;
        }

        std::vector<Input::FoundController> enumerate()
        {
            ++enumerateCalls;
            lastFound = attached;
            return lastFound;
        }

        bool open(size_t i)
        {
            if (i >= lastFound.size() || unopenable.count(key(lastFound[i].id)))
            {
                return false;
            }
            ++openCount;
            ++opens;
            if (openCount > maxOpenCount)
            {
                maxOpenCount = openCount;
            }
            openId = lastFound[i].id;
            return true;
        }

        bool read(Input::ControllerReading& out)
        {
            if (openCount == 0)
            {
                return false;
            }
            if (lose)
            {
                lose = false;
                return false;
            }
            bool attachedNow = false;                  // odpojene zarizeni cteni odmitne
            for (const Input::FoundController& f : attached)
            {
                attachedNow = attachedNow || f.id == openId;
            }
            if (!attachedNow)
            {
                return false;
            }
            out = next;
            return true;
        }

        void close()
        {
            if (openCount > 0)
            {
                --openCount;
            }
            openId = DeviceId{};
        }
    };

    static_assert(Input::ControllerBackend<FakeBackend>);

    bool preferWheel(DeviceId id)
    {
        return id == kWheelId || id == kOtherWheelId;
    }

    struct SessionRig
    {
        FakeBackend backend;
        ControllerState out;
        Input::ControllerSession<FakeBackend> session{ backend, out, preferWheel, true };

        // co by videla logika
        ControllerState& freeze()
        {
            out.update();
            return out;
        }
    };

    Input::ControllerEvents events(bool signalled, bool focused, bool changed = false)
    {
        Input::ControllerEvents e;
        e.deviceSignalled = signalled;
        e.focused = focused;
        e.devicesChanged = changed;
        return e;
    }

    void testSession()
    {
        section("volant: zivotni cyklus zarizeni (ControllerSession)");
        using Session = Input::ControllerSession<FakeBackend>;

        {
            SessionRig r;
            const double next = r.session.start(0.0, true);
            check(r.backend.enumerateCalls == 1 && !r.session.isOpen(), "sezeni: start hleda hned; bez zarizeni nic neotevre");
            check(next == Session::kNever, "sezeni: bez zarizeni a bez zmen se dal nehleda");
            check(!r.freeze().isReadable(), "sezeni: publikovany snimek je necitelny");
        }
        {
            SessionRig r;
            r.backend.attached = { { kWheelId, "volant" } };
            r.backend.next.axes[0] = 0.5f;
            r.session.start(0.0, true);
            check(r.session.isOpen() && r.session.openDevice() == kWheelId, "sezeni: najde a otevre volant");
            check(!r.freeze().isReadable(), "sezeni: hned po otevreni neni citelne (osy jeste nemusi platit)");

            r.session.tick(0.1, events(false, true));
            check(!r.freeze().isReadable(), "sezeni: bez hlaseni zarizeni porad necitelne");

            r.session.tick(0.2, events(true, true));
            ControllerState& c = r.freeze();
            check(c.isReadable() && c.deviceId() == kWheelId && c.axis(ControllerAxis::X) == 0.5f,
                  "sezeni: po prvnim hlaseni a cteni je citelne s osami z cteni");
            check(r.session.lastSample().session == 1, "sezeni: prechod do citelneho stavu zvysil session");
        }
        {
            SessionRig r;
            r.backend.attached = { { kWheelId, "volant" } };
            r.session.start(0.0, false);
            r.session.tick(0.1, events(true, false));
            check(!r.freeze().isReadable(), "sezeni: okno na pozadi = necitelne, i kdyz se zarizeni ozvalo");
            r.session.tick(0.2, events(false, true));
            check(r.freeze().isReadable() && r.session.lastSample().session == 1, "sezeni: navrat do popredi = citelne");
            r.session.tick(0.3, events(false, false));
            r.session.tick(0.4, events(false, true));
            check(r.session.lastSample().session == 2, "sezeni: kazdy navrat do popredi je nova session");
            check(r.backend.maxOpenCount == 1 && r.backend.enumerateCalls == 1, "sezeni: popredi zarizeni nezavira ani nehleda");
        }
        {
            SessionRig r;
            r.backend.attached = { { kPadId, "gamepad" }, { kWheelId, "volant" } };
            r.session.start(0.0, true);
            check(r.session.openDevice() == kWheelId, "sezeni: ma-li vic zarizeni, otevre preferovane");
        }
        {
            SessionRig r;
            r.backend.attached = { { kPadId, "gamepad" } };
            r.session.start(0.0, true);
            check(r.session.openDevice() == kPadId, "sezeni: bez preferovaneho otevre prvni nalezene");

            r.backend.attached = { { kPadId, "gamepad" }, { kWheelId, "volant" } };
            double next = r.session.tick(1.0, events(false, true, true));
            check(r.session.openDevice() == kPadId && next == 1.0 + Session::kScanDelaySeconds,
                  "sezeni: zmena zarizeni se hleda az po odlozeni");
            next = r.session.tick(next, events(false, true));
            check(r.session.openDevice() == kWheelId, "sezeni: zapojeny volant vystrida nepreferovane zarizeni");
            check(r.backend.maxOpenCount == 1, "sezeni: nikdy dve otevrena zarizeni naraz");
        }
        {
            SessionRig r;
            r.backend.attached = { { kWheelId, "volant" } };
            r.session.start(0.0, true);
            r.backend.attached.push_back({ kPadId, "gamepad" });
            const double next = r.session.tick(1.0, events(false, true, true));
            r.session.tick(5.0, events(false, true));
            check(next == Session::kNever && r.backend.enumerateCalls == 1 && r.session.openDevice() == kWheelId,
                  "sezeni: s otevrenym preferovanym zarizenim se pri zmene nehleda");
        }
        {
            SessionRig r;
            r.backend.attached = { { kPadId, "gamepad" } };
            r.backend.unopenable = { FakeBackend::key(kWheelId) };
            r.session.start(0.0, true);
            r.backend.attached = { { kWheelId, "volant" }, { kPadId, "gamepad" } };
            const double next = r.session.tick(1.0, events(false, true, true));
            r.session.tick(next, events(false, true));
            check(r.session.openDevice() == kPadId && r.backend.maxOpenCount == 1,
                  "sezeni: kdyz preferovane nejde otevrit, zustane (znovu otevrene) puvodni");
        }
        {
            // ztrata zarizeni
            SessionRig r;
            r.backend.attached = { { kWheelId, "volant" } };
            r.session.start(0.0, true);
            r.session.tick(0.1, events(true, true));
            r.backend.lose = true;
            r.backend.attached.clear();
            const double next = r.session.tick(0.2, events(true, true));
            check(!r.session.isOpen() && r.backend.openCount == 0, "sezeni: neuspesne cteni zarizeni zavre");
            check(!r.freeze().isReadable(), "sezeni: po ztrate je snimek necitelny");
            check(next == 0.2 + Session::kLostRetrySeconds, "sezeni: po ztrate se za chvili hleda znovu");

            r.backend.attached = { { kWheelId, "volant" } };
            r.session.tick(next, events(false, true));
            check(r.session.isOpen() && !r.freeze().isReadable(), "sezeni: volant znovu otevren, citelny az po hlaseni");
            r.session.tick(next + 0.1, events(true, true));
            check(r.freeze().isReadable() && r.session.lastSample().session == 2, "sezeni: po znovupripojeni nova session");
        }
        {
            // zarizeni se v seznamu objevi az pri opakovanem hledani
            SessionRig r;
            r.session.start(0.0, true);
            double next = r.session.tick(1.0, events(false, true, true));
            next = r.session.tick(next, events(false, true));
            check(!r.session.isOpen() && next == 1.0 + Session::kScanDelaySeconds + Session::kScanRetrySeconds,
                  "sezeni: po prvnim odlozenem hledani je naplanovane jeste jedno");
            r.backend.attached = { { kWheelId, "volant" } };
            next = r.session.tick(next, events(false, true));
            check(r.session.isOpen() && next == Session::kNever, "sezeni: opakovane hledani zarizeni najde, dal se nehleda");
        }
        {
            // volant zapojeny za behu: po jeho otevreni uz neni nic naplanovane
            // (cas v minulosti by vlakno ovladace tocil naprazdno)
            SessionRig r;
            r.session.start(0.0, true);
            r.backend.attached = { { kWheelId, "volant" } };
            double next = r.session.tick(1.0, events(false, true, true));
            next = r.session.tick(next, events(false, true));
            check(r.session.openDevice() == kWheelId && next == Session::kNever,
                  "sezeni: po otevreni preferovaneho zarizeni se uz nic neplanuje (ani opakovane hledani)");
        }
        {
            // tick nikdy nevrati cas, ktery uz byl (jinak cekani s nulovym timeoutem)
            SessionRig r;
            bool allLater = true;
            double t = 0.0;
            auto step = [&](double at, Input::ControllerEvents e)
            {
                t = at;
                const double next = r.session.tick(t, e);
                allLater = allLater && (next == Session::kNever || next > t);
                return next;
            };
            allLater = allLater && r.session.start(0.0, true) == Session::kNever;
            r.backend.attached = { { kPadId, "gamepad" } };
            double next = step(0.5, events(false, true, true));
            next = step(next, events(false, true));
            r.backend.attached.push_back({ kWheelId, "volant" });
            next = step(next + 0.01, events(false, true, true));
            next = step(next, events(false, true));
            next = step(t + 0.1, events(true, true));
            // s drzenym volantem az za termin, na ktery bylo naplanovane opakovane
            // hledani - kdyby zustalo naplanovane, vratil by tick cas v minulosti
            next = step(t + 2.0, events(true, true));
            next = step(t + 0.1, events(false, true));
            r.backend.attached.clear();
            next = step(t + 0.1, events(true, true, true));
            next = step(next, events(false, true));
            r.backend.attached = { { kWheelId, "volant" } };
            next = step(next, events(false, true));
            next = step(t + 0.4, events(false, false));
            check(allLater, "sezeni: tick vraci vzdy pozdejsi cas nez now, nebo kNever");
        }
        {
            // volant, kterym od otevreni nikdo nepohnul, odpojen a zase zapojen
            SessionRig r;
            r.backend.attached = { { kWheelId, "volant" } };
            r.session.start(0.0, true);
            r.backend.attached.push_back({ kPadId, "gamepad" });
            r.session.tick(0.5, events(false, true, true));
            check(r.session.isOpen() && !r.freeze().isReadable(),
                  "sezeni: zkusebni cteni pri zmene zarizeni neudela neozvany volant citelnym");

            r.backend.attached = { { kPadId, "gamepad" } };
            double next = r.session.tick(1.0, events(false, true, true));
            check(r.session.openDevice() != kWheelId, "sezeni: odpojeny neozvany volant se pri zmene zarizeni pozna a zavre");
            check(next == 1.0 + Session::kScanDelaySeconds, "sezeni: a hleda se znovu");

            r.backend.attached = { { kPadId, "gamepad" }, { kWheelId, "volant" } };
            r.session.tick(next, events(false, true));
            check(r.session.openDevice() == kWheelId, "sezeni: znovu zapojeny volant se zase otevre");
        }
        {
            // hledani s otevrenym nepreferovanym zarizenim a bez preferovaneho
            SessionRig r;
            r.backend.attached = { { kPadId, "gamepad" } };
            r.session.start(0.0, true);
            r.backend.attached.push_back({ DeviceId{ 0x0EB7, 0x0001 }, "pedaly" });
            const double next = r.session.tick(1.0, events(false, true, true));
            r.session.tick(next, events(false, true));
            check(r.session.openDevice() == kPadId && r.backend.opens == 1,
                  "sezeni: bez preferovaneho se otevrene zarizeni nezavira a znovu neotevira");
        }
        {
            // zanik sezeni (konec vlakna, i vyjimkou)
            FakeBackend backend;
            backend.attached = { { kWheelId, "volant" } };
            ControllerState out;
            {
                Input::ControllerSession<FakeBackend> session(backend, out, preferWheel, false);
                session.start(0.0, true);
                session.tick(0.1, events(true, true));
                out.update();
                check(out.isReadable(), "sezeni: (priprava) volant je citelny");
            }
            out.update();
            check(!out.isReadable() && backend.openCount == 0, "sezeni: zanik zarizeni zavre a publikuje necitelny snimek");
        }
        {
            // tlacitka: citac stisku z po sobe jdoucich cteni
            SessionRig r;
            r.backend.attached = { { kWheelId, "volant" } };
            r.session.start(0.0, true);
            r.session.tick(0.1, events(true, true));
            r.freeze();
            r.backend.next.down[0] = 1u << 4;
            r.session.tick(0.2, events(true, true));
            r.backend.next.down[0] = 0;
            r.session.tick(0.3, events(true, true));
            ControllerState& c = r.freeze();
            check(c.isDown(4) && c.wasPressed(4) && !c.isHeld(4), "sezeni: stisk mezi dvema kroky logiky se neztrati");
        }
    }

    // ---------------------------------------------------------------- 5) DirectInput

    void testJoyState()
    {
        section("volant: prevod DIJOYSTATE2 (platforma)");

        std::array<Platform::DirectInputAxisRange, Input::kControllerAxisCount> ranges{};
        ranges[axisIndex(ControllerAxis::X)] = { true, -32768, 32767 };
        ranges[axisIndex(ControllerAxis::Z)] = { true, 0, 255 };
        ranges[axisIndex(ControllerAxis::Slider0)] = { true, 0, 1023 };

        DIJOYSTATE2 js{};
        js.lX = -32768;
        js.lY = 12345;           // osa, kterou zarizeni nema
        js.lZ = 255;
        js.rglSlider[0] = 0;
        js.rgbButtons[0] = 0x80;
        js.rgbButtons[5] = 0x7F; // bez horniho bitu = pustene
        js.rgbButtons[127] = 0xFF;

        const Input::ControllerReading r = Platform::readingFromJoyState(js, ranges);
        check(r.axes[axisIndex(ControllerAxis::X)] == -1.0f && r.axes[axisIndex(ControllerAxis::Z)] == 1.0f
              && r.axes[axisIndex(ControllerAxis::Slider0)] == -1.0f, "DIJOYSTATE2: osy podle sveho rozsahu na -1..1 (X, Z, Slider0)");
        check(r.axes[axisIndex(ControllerAxis::Y)] == 0.0f, "DIJOYSTATE2: osa, kterou zarizeni nema, je 0");
        check((r.down[0] & 1u) != 0 && (r.down[0] & (1u << 5)) == 0 && (r.down[1] >> 63) == 1u,
              "DIJOYSTATE2: tlacitko je drzene podle horniho bitu (0, 5, 127)");
    }

    // ---------------------------------------------------------------- 6) krok logiky

    struct WheelState
    {
        bool active = false;
        float steering = 0.0f;
    };

    struct WheelGame
    {
        using State = WheelState;
        void setup(Host::SetupContext&, State&) {}
        void update(State& s, Host::LogicStep& step) const
        {
            s.active = step.input.wheel.isActive();
            s.steering = step.input.wheel.steering();
        }
    };
    static_assert(Host::GameLogic<WheelGame>);

    void testLogicFreeze()
    {
        section("volant: krok logiky volant zmrazi");

        Input::InputState input;
        Render::LogicSnapshotBuffer<WheelState> states;
        WheelGame game;
        Assets::ResourceManager resources;
        Assets::AssetLoader assets(resources, {}, {});
        GLibpp::Core::TaskSystem tasks(1);
        Host::SetupContext context{ resources, 1, 1, assets, tasks };
        Render::TextureStreaming streaming{ resources, {} };
        Render::MeshStreaming meshStreaming{ resources };
        Host::LogicPipeline<WheelGame> logic{ game, input, streaming, meshStreaming, states };
        logic.start(context);

        const WheelProfile& p = Input::kWheelProfiles[0];
        ControllerSample s = wheelAtRest(p, 1);
        s.axes[axisIndex(p.steering)] = 0.25f;
        input.wheel.device().publish(s);

        logic.step(1.0 / 60.0, 1.0 / 60.0);
        states.update_reader();
        const WheelState& seen = states.get_read_buffer().state;
        check(seen.active && seen.steering == 0.25f, "logika: snimek volantu zapsany pred krokem hra v tom kroku vidi");
    }

}

namespace GLibppTests
{

    void runWheelTests()
    {
        testAxisMapping();
        testControllerState();
        testProfiles();
        testRacingWheel();
        testSession();
        testJoyState();
        testLogicFreeze();
    }

}
