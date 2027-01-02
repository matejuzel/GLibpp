// Hostitel enginu (backlog Engine-5) - casti, ktere jdou overit bez okna:
//
// 0) Mys (Input::Mouse): poloha a jeji posun mezi kroky, tlacitka - stejna
//    pravidla zmrazeni jako u klavesnice.
// 1) Klavesnice (Input::Keyboard): stav zmrazeny pro krok logiky, hrany, a ze
//    se kratky stisk mezi dvema kroky neztrati. Preklad kodu klaves Windows
//    na klavesy enginu (Platform::KEYMAP).
// 2) Pozadavky na typ hry z pohledu logiky (koncept Host::GameLogic).
// 3) Logika jako kroky (Host::LogicPipeline): priprava a prvni publikovani,
//    poradi uvnitr kroku (vstup -> hra -> publikovani), cas kroku, ukonceni.
// 4) Vyber obrazovky pro okno (Platform::selectMonitor).
// 5) Vlakno, ktere vlastni svuj objekt (Host::OwnedThread): tak zije
//    vykreslovani - objekt vznikne, bezi i zanikne na svem vlakne, ridici
//    vlakno se dozvi, ze je pripraven nebo ze selhal, a vzdy na nej pocka.
//
// Cely Host::run (vlakna, poradi startu a konce) overuje s platformou bez okna
// test_host_run.cpp. Spojeni logiky s vykreslovanim
// pres skutecny buffer stavu hlida test_framepipeline.cpp.

#define NOMINMAX          // jinak makra min/max z windows.h rozbiji std::min/std::max
#include <windows.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "BackendChoice.h"
#include "HostOptions.h"
#include "PresenterChoice.h"
#include "PresenterD3D11.h"
#include "PresenterD3D12.h"
#include "PresenterGDI.h"
#include "GuardedBackendDIB.h"
#include "GameLogic.h"
#include "LogicPipeline.h"
#include "MonitorSelect.h"
#include "MouseLook.h"
#include "OwnedThread.h"
#include "InputState.h"
#include "KeymapWin32.h"
#include "LogicSnapshot.h"
#include "ResourceManager.h"

#include "TestRunner.h"

using namespace GLibpp;
using GLibppTests::check;
using Host::LogicStep;
using Host::SetupContext;

namespace
{

    constexpr Input::KeyMap kKeyA = Input::KEY_LEFT;
    constexpr Input::KeyMap kKeyB = Input::KEY_RIGHT;

    // ---- 1) klavesnice ----
    void testKeyboard()
    {
        {
            Input::Keyboard k;
            k.setKeyState(kKeyA, true);
            check(!k.isDown(kKeyA), "klavesnice: stisk neni videt, dokud neprobehne update");

            k.update();
            check(k.isDown(kKeyA) && k.wasPressed(kKeyA) && !k.wasReleased(kKeyA),
                "klavesnice: po update je klavesa drzena a prave stisknuta");

            k.update();
            check(k.isDown(kKeyA) && !k.wasPressed(kKeyA),
                "klavesnice: drzena klavesa uz v dalsim kroku neni 'prave stisknuta'");

            k.setKeyState(kKeyA, false);
            check(k.isDown(kKeyA), "klavesnice: pusteni neni videt, dokud neprobehne update");

            k.update();
            check(!k.isDown(kKeyA) && k.wasReleased(kKeyA), "klavesnice: po update je klavesa pustena a prave uvolnena");

            k.update();
            check(!k.isDown(kKeyA) && !k.wasReleased(kKeyA), "klavesnice: uvolneni se hlasi jen jeden krok");
            check(!k.isDown(kKeyB) && !k.wasPressed(kKeyB), "klavesnice: jina klavesa zustava nedotcena");
        }
        {
            // stisk i pusteni mezi dvema kroky logiky
            Input::Keyboard k;
            k.update();
            k.setKeyState(kKeyA, true);
            k.setKeyState(kKeyA, false);

            k.update();
            check(k.isDown(kKeyA) && k.wasPressed(kKeyA), "klavesnice: kratky stisk mezi kroky je videt jeden krok");

            k.update();
            check(!k.isDown(kKeyA) && k.wasReleased(kKeyA), "klavesnice: kratky stisk se v dalsim kroku pusti");

            k.update();
            check(!k.isDown(kKeyA) && !k.wasPressed(kKeyA), "klavesnice: kratky stisk se neopakuje");
        }
        {
            // ztrata fokusu: drzene klavesy se pusti (jejich uvolneni uz okno nedostane)
            Input::Keyboard k;
            k.setKeyState(kKeyA, true);
            k.update();
            k.update();
            k.releaseAll();

            k.update();
            check(!k.isDown(kKeyA) && k.wasReleased(kKeyA), "klavesnice: releaseAll pusti drzenou klavesu a ohlasi uvolneni");

            k.update();
            check(!k.isDown(kKeyA), "klavesnice: po releaseAll klavesa nezustane drzena");
        }
    }

    // preklad kodu klaves Windows (KeymapWin32.h)
    void testKeymapWin32()
    {
        using Platform::KEYMAP;

        bool digits = true;
        for (int i = 0; i < 10; ++i)
        {
            digits = KEYMAP['0' + i] == Input::KeyMap(Input::KEY_0 + i) && digits;
        }
        check(digits, "klavesy: kody '0'..'9' jsou KEY_0..KEY_9");

        bool letters = true;
        for (int i = 0; i < 26; ++i)
        {
            letters = KEYMAP['A' + i] == Input::KeyMap(Input::KEY_A + i) && letters;
        }
        check(letters, "klavesy: kody 'A'..'Z' jsou KEY_A..KEY_Z");

        check(KEYMAP[VK_ESCAPE] == Input::KEY_ESC && KEYMAP[VK_RETURN] == Input::KEY_ENTER &&
              KEYMAP[VK_SPACE] == Input::KEY_SPACE && KEYMAP[VK_SHIFT] == Input::KEY_SHIFT &&
              KEYMAP[VK_CONTROL] == Input::KEY_CTRL && KEYMAP[VK_LEFT] == Input::KEY_LEFT &&
              KEYMAP[VK_RIGHT] == Input::KEY_RIGHT && KEYMAP[VK_UP] == Input::KEY_UP && KEYMAP[VK_DOWN] == Input::KEY_DOWN,
              "klavesy: ESC, Enter, mezernik, Shift, Ctrl a sipky maji sve kody");
        check(KEYMAP[VK_ADD] == Input::KEY_PLUS && KEYMAP[VK_OEM_PLUS] == Input::KEY_PLUS &&
              KEYMAP[VK_SUBTRACT] == Input::KEY_MINUS && KEYMAP[VK_OEM_MINUS] == Input::KEY_MINUS,
              "klavesy: plus a minus z numerickeho bloku i hlavni casti");
        bool numpad = true;
        for (int i = 0; i < 10; ++i)
        {
            numpad = KEYMAP[VK_NUMPAD0 + i] == Input::KeyMap(Input::KEY_NUM0 + i) && numpad;
        }
        check(numpad, "klavesy: numericky blok VK_NUMPAD0..9 je KEY_NUM0..KEY_NUM9");
        check(KEYMAP[VK_MULTIPLY] == Input::KEY_UNKNOWN && KEYMAP[VK_OEM_COMMA] == Input::KEY_UNKNOWN &&
              KEYMAP[VK_DECIMAL] == Input::KEY_UNKNOWN,
              "klavesy: sousedni kody (numericke *, carka, numericka tecka) zustavaji nezname");

        // zadny kod nevede mimo vycet a kazda klavesa enginu ma aspon jeden kod
        // (vic kodu na jednu klavesu je dovolene, napr. numericky blok)
        int seen[Input::KEY_COUNT] = {};
        bool inRange = true;
        for (int vk = 0; vk < 256; ++vk)
        {
            if (KEYMAP[vk] >= Input::KEY_COUNT)
            {
                inRange = false;
                continue;
            }
            ++seen[KEYMAP[vk]];
        }
        // klavesa pod Esc ma kod mista, ne kod Windows
        const Input::KeyMap underEscape = GLibpp::Platform::keyFromScanCode(0x29, false, VK_OEM_3);
        check(underEscape == Input::KEY_GRAVE && GLibpp::Platform::keyFromScanCode(0x29, true, 'A') == Input::KEY_A
              && GLibpp::Platform::keyFromScanCode(0x1E, false, 'A') == Input::KEY_A,
              "klavesy: klavesa pod Esc se pozna podle mista na klavesnici, ostatni podle kodu Windows");
        ++seen[underEscape];
        bool reachable = true;
        for (size_t k = 1; k < Input::KEY_COUNT; ++k)
        {
            reachable = seen[k] >= 1 && reachable;
        }
        check(inRange, "klavesy: zadny kod Windows nevede mimo vycet klaves");
        check(reachable, "klavesy: kazda klavesa enginu ma aspon jeden kod Windows");

        // preklad, ktery pouziva okno: v tabulce stejny jako KEYMAP, mimo ni
        // (raw input nese USHORT) KEY_UNKNOWN - i pro kody, jejichz dolni bajt
        // je znama klavesa (0x141 neni 'A')
        bool same = true;
        for (unsigned vk = 0; vk < 256; ++vk)
        {
            same = Platform::keyFromVirtualKey(vk) == KEYMAP[vk] && same;
        }
        check(same, "klavesy: kod v tabulce se preklada stejne jako KEYMAP");
        check(Platform::keyFromVirtualKey(256) == Input::KEY_UNKNOWN &&
              Platform::keyFromVirtualKey(0x141) == Input::KEY_UNKNOWN &&
              Platform::keyFromVirtualKey(0x1FF) == Input::KEY_UNKNOWN &&
              Platform::keyFromVirtualKey(0xFFFF) == Input::KEY_UNKNOWN,
              "klavesy: kod mimo tabulku je KEY_UNKNOWN");
    }

    // Jedno vlakno zapisuje (okno), druhe cte (logika). Zapisovatel ukaze
    // kratke stisky - klavesa stisknuta a hned pustena - a mezi dvema stisky
    // necha ctenare udelat tri kroky (jeden muze prave bezet, druhy stisk
    // uvidi, treti ho pusti). Ctenar musi napocitat prave tolik stisku,
    // kolik jich bylo: zadny se neztrati a zadny se nezdvoji.
    //
    // Hlida chovani pri soubehu dvou vlaken, ne samotnou nedelitelnost
    // operaci: okamzik, kdy by neatomicke cteni a mazani stisk ztratilo, trva
    // nanosekundy a tenhle test ho spolehlive netrefi.
    void testKeyboardTwoThreads()
    {
        constexpr int kTaps = 300;

        Input::Keyboard k;
        std::atomic<long long> updates{ 0 };
        std::atomic<bool> stop{ false };
        int pressesSeen = 0;
        bool downAtEnd = true;

        std::thread reader([&]()
        {
            while (!stop.load())
            {
                k.update();
                if (k.wasPressed(kKeyA))
                {
                    ++pressesSeen;
                }
                ++updates;
            }
            // dva kroky po poslednim zapisu uz klavesa nesmi byt drzena
            k.update();
            k.update();
            downAtEnd = k.isDown(kKeyA);
        });

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        bool timedOut = false;
        for (int i = 0; i < kTaps && !timedOut; ++i)
        {
            k.setKeyState(kKeyA, true);
            k.setKeyState(kKeyA, false);
            const long long seen = updates.load();
            while (updates.load() < seen + 3)
            {
                if (std::chrono::steady_clock::now() > deadline)
                {
                    timedOut = true;
                    break;
                }
                std::this_thread::yield();
            }
        }
        stop = true;
        reader.join();

        check(!timedOut, "klavesnice mezi vlakny: ctenar bezi (test nevyprsel)");
        check(pressesSeen == kTaps, "klavesnice mezi vlakny: z " + std::to_string(kTaps)
            + " kratkych stisku se zadny neztratil ani nezdvojil (videno " + std::to_string(pressesSeen) + ")");
        check(!downAtEnd, "klavesnice mezi vlakny: po poslednim pusteni klavesa nezustane drzena");
    }

    // ---- mys ----
    void testMouse()
    {
        using Input::MouseButton;
        {
            // poloha a posun
            Input::Mouse m;
            m.update();
            check(m.x() == 0 && m.y() == 0 && m.deltaX() == 0 && m.deltaY() == 0,
                "mys: dokud okno polohu neohlasilo, je poloha (0, 0) a posun nulovy");

            m.setPosition(100, 40);
            check(m.x() == 0 && m.y() == 0, "mys: poloha neni videt, dokud neprobehne update");

            m.update();
            check(m.x() == 100 && m.y() == 40, "mys: po update je videt ohlasena poloha");
            check(m.deltaX() == 0 && m.deltaY() == 0, "mys: prvni ohlasena poloha se nepocita jako posun");

            m.setPosition(130, 25);
            m.update();
            check(m.x() == 130 && m.y() == 25 && m.deltaX() == 30 && m.deltaY() == -15,
                "mys: posun je rozdil proti predchozimu kroku (x doprava, y dolu)");

            m.update();
            check(m.x() == 130 && m.y() == 25 && m.deltaX() == 0 && m.deltaY() == 0,
                "mys: bez pohybu je posun v dalsim kroku nulovy a poloha zustava");

            // vic pohybu mezi dvema kroky: plati posledni poloha, posun je celkovy
            m.setPosition(500, 500);
            m.setPosition(140, 30);
            m.update();
            check(m.x() == 140 && m.y() == 30 && m.deltaX() == 10 && m.deltaY() == 5,
                "mys: z vice pohybu mezi kroky plati posledni poloha a celkovy posun");

            // tazeni mimo okno: souradnice se znamenkem
            m.setPosition(-12, -300);
            m.update();
            check(m.x() == -12 && m.y() == -300 && m.deltaX() == -152 && m.deltaY() == -330,
                "mys: poloha mimo okno muze byt zaporna");
        }
        {
            // tlacitka: stejna pravidla jako klavesy
            Input::Mouse m;
            m.setButtonState(MouseButton::Left, true);
            check(!m.isDown(MouseButton::Left), "mys: stisk tlacitka neni videt, dokud neprobehne update");

            m.update();
            check(m.isDown(MouseButton::Left) && m.wasPressed(MouseButton::Left) && !m.wasReleased(MouseButton::Left),
                "mys: po update je tlacitko drzene a prave stisknute");
            check(!m.isDown(MouseButton::Right) && !m.isDown(MouseButton::Middle), "mys: ostatni tlacitka zustavaji nedotcena");

            m.update();
            check(m.isDown(MouseButton::Left) && !m.wasPressed(MouseButton::Left),
                "mys: drzene tlacitko uz v dalsim kroku neni 'prave stisknute'");

            m.setButtonState(MouseButton::Left, false);
            m.update();
            check(!m.isDown(MouseButton::Left) && m.wasReleased(MouseButton::Left), "mys: po pusteni je tlacitko uvolnene a prave uvolnene");

            m.update();
            check(!m.wasReleased(MouseButton::Left), "mys: uvolneni se hlasi jen jeden krok");

            // kratke kliknuti mezi dvema kroky
            m.setButtonState(MouseButton::Right, true);
            m.setButtonState(MouseButton::Right, false);
            m.update();
            check(m.isDown(MouseButton::Right) && m.wasPressed(MouseButton::Right), "mys: kratke kliknuti mezi kroky je videt jeden krok");
            m.update();
            check(!m.isDown(MouseButton::Right) && m.wasReleased(MouseButton::Right), "mys: kratke kliknuti se v dalsim kroku pusti");
        }
        {
            // ztrata fokusu: tlacitka se pusti, poloha zustava
            Input::Mouse m;
            m.setPosition(7, 9);
            m.setButtonState(MouseButton::Middle, true);
            m.update();
            m.update();
            m.releaseAll();
            m.update();
            check(!m.isDown(MouseButton::Middle) && m.wasReleased(MouseButton::Middle), "mys: releaseAll pusti drzene tlacitko a ohlasi uvolneni");
            check(m.x() == 7 && m.y() == 9, "mys: releaseAll polohu nemeni");
        }
        {
            // rozhlizeni: relativni pohyb, kolecko a zamceni (Funkce-14)
            Input::Mouse m;
            m.update();
            check(m.motionX() == 0 && m.motionY() == 0 && m.wheel() == 0.0f && !m.isLocked(),
                "mys: na zacatku zadny pohyb, kolecko ani zamceni");

            m.setLocked(true);
            m.addMotion(3, -2);
            m.addMotion(4, 5);
            m.addWheel(120);
            m.addWheel(-240);
            m.addWheel(60);
            check(m.motionX() == 0 && m.wheel() == 0.0f && !m.isLocked(), "mys: pohyb, kolecko ani zamceni nejsou videt pred update");

            m.update();
            check(m.motionX() == 7 && m.motionY() == 3, "mys: pohyb za krok je soucet vsech hlaseni (nic se neztrati)");
            check(m.wheel() == -0.5f, "mys: kolecko je soucet v zarazkach (120 = 1)");
            check(m.isLocked(), "mys: zamceni je videt po update");

            m.update();
            check(m.motionX() == 0 && m.motionY() == 0 && m.wheel() == 0.0f,
                "mys: v dalsim kroku bez hlaseni je pohyb i kolecko nulove (nezapocita se dvakrat)");
            check(m.isLocked(), "mys: zamceni trva, dokud ho okno nezrusi");

            m.addMotion(-10, 1);
            m.setLocked(false);
            m.update();
            check(m.motionX() == -10 && m.motionY() == 1 && !m.isLocked(),
                "mys: pohyb pred pustenim kurzoru se jeste ohlasi, zamceni uz ne");

            m.setPosition(50, 60);
            m.update();
            m.addMotion(5, 5);
            m.update();
            check(m.x() == 50 && m.y() == 60 && m.deltaX() == 0, "mys: relativni pohyb nemeni polohu kurzoru");
        }
        {
            // dotaz na tlacitko mimo rozsah neni chyba, jen neni nikdy stisknute
            Input::ButtonStates<3> buttons;
            buttons.set(2, true);
            buttons.update();
            check(buttons.isDown(2) && !buttons.isDown(3) && !buttons.wasPressed(3) && !buttons.wasReleased(100),
                "tlacitka: index mimo rozsah neni nikdy stisknuty ani uvolneny");
        }
    }

    // ---- 2) typy pro koncept ----

    struct PlainState
    {
        int value = 0;
    };

    struct GoodGame
    {
        using State = PlainState;
        void setup(SetupContext&, PlainState&) {}
        void update(PlainState&, LogicStep&) const {}
    };
    struct NoSetup
    {
        using State = PlainState;
        void update(PlainState&, LogicStep&) const {}
    };
    struct NoUpdate
    {
        using State = PlainState;
        void setup(SetupContext&, PlainState&) {}
    };
    struct UpdateNotConst   // krok by smel menit cleny hry, ktere soubezne cte vykreslovani
    {
        using State = PlainState;
        void setup(SetupContext&, PlainState&) {}
        void update(PlainState&, LogicStep&) {}
    };
    struct UpdateByValue   // menil by kopii stavu
    {
        using State = PlainState;
        void setup(SetupContext&, PlainState&) {}
        void update(PlainState, LogicStep&) const {}
    };
    struct UpdateConstState   // stav by nemohl zmenit
    {
        using State = PlainState;
        void setup(SetupContext&, PlainState&) {}
        void update(const PlainState&, LogicStep&) const {}
    };
    struct SetupByValue   // pocatecni stav by se ztratil
    {
        using State = PlainState;
        void setup(SetupContext&, PlainState) {}
        void update(PlainState&, LogicStep&) const {}
    };
    struct SetupConstState   // pocatecni stav by nemohl nastavit
    {
        using State = PlainState;
        void setup(SetupContext&, const PlainState&) {}
        void update(PlainState&, LogicStep&) const {}
    };
    struct StepByValue   // zadost o ukonceni by se ztratila
    {
        using State = PlainState;
        void setup(SetupContext&, PlainState&) {}
        void update(PlainState&, LogicStep) const {}
    };
    struct NoDefaultState
    {
        struct State
        {
            explicit State(int) {}
        };

        void setup(SetupContext&, State&) {}
        void update(State&, LogicStep&) const {}
    };
    struct NoState
    {
        void setup(SetupContext&, PlainState&) {}
        void update(PlainState&, LogicStep&) const {}
    };

    void testConcept()
    {
        check(Host::GameLogic<GoodGame>, "typ hry: setup a update se stavem odkazem vyhovuje");
        check(!Host::GameLogic<NoSetup>, "typ hry: bez setup nevyhovuje");
        check(!Host::GameLogic<NoUpdate>, "typ hry: bez update nevyhovuje");
        check(!Host::GameLogic<UpdateNotConst>, "typ hry: nekonstantni update nevyhovuje (smel by menit cleny hry)");
        check(!Host::GameLogic<UpdateByValue>, "typ hry: update se stavem hodnotou nevyhovuje (menil by kopii)");
        check(!Host::GameLogic<UpdateConstState>, "typ hry: update s konstantnim stavem nevyhovuje");
        check(!Host::GameLogic<SetupByValue>, "typ hry: setup se stavem hodnotou nevyhovuje (pocatecni stav by se ztratil)");
        check(!Host::GameLogic<SetupConstState>, "typ hry: setup s konstantnim stavem nevyhovuje");
        check(!Host::GameLogic<StepByValue>, "typ hry: krok predany hodnotou nevyhovuje (zadost o ukonceni by se ztratila)");
        check(!Host::GameLogic<NoDefaultState>, "typ hry: stav bez vychoziho konstruktoru nevyhovuje");
        check(!Host::GameLogic<NoState>, "typ hry: bez typu State nevyhovuje");
    }

    // ---- 3) logika jako kroky ----

    struct RecState
    {
        int marker = 0;          // nastavi setup
        int steps = 0;           // kolik kroku stav zazil
        float travelled = 0.0f;  // soucet dt
        bool keyDown = false;    // co hra v kroku videla na klavese A
        bool keyPressed = false;
        int mouseX = 0;          // co hra v kroku videla na mysi
        int mouseDeltaX = 0;
        bool mouseDown = false;
    };

    struct RecGame
    {
        using State = RecState;

        int setupCalls = 0;
        Assets::ResourceManager* seenResources = nullptr;
        uint32_t seenWidth = 0, seenHeight = 0;

        // update je konstantni; co zaznamenava jen pro test, je mutable
        mutable int updateCalls = 0;
        mutable float lastDt = 0.0f;

        int quitAtStep = -1;                    // ve kterem kroku hra pozada o ukonceni
        Input::Keyboard* pressDuringUpdate = nullptr;   // klavesa A stisknuta BEHEM kroku

        void setup(SetupContext& context, RecState& initial)
        {
            ++setupCalls;
            seenResources = &context.resources;
            seenWidth = context.width;
            seenHeight = context.height;
            initial.marker = 7;
        }

        void update(RecState& state, LogicStep& step) const
        {
            ++updateCalls;
            lastDt = step.dt;
            ++state.steps;
            state.travelled += step.dt;
            state.keyDown = step.input.keyboard.isDown(kKeyA);
            state.keyPressed = step.input.keyboard.wasPressed(kKeyA);
            state.mouseX = step.input.mouse.x();
            state.mouseDeltaX = step.input.mouse.deltaX();
            state.mouseDown = step.input.mouse.isDown(Input::MouseButton::Left);
            if (pressDuringUpdate)
            {
                pressDuringUpdate->setKeyState(kKeyA, true);
            }
            if (state.steps == quitAtStep)
            {
                step.requestQuit();
            }
        }
    };

    // Rozhodovani rozhlizeni mysi (Platform::MouseLook, Test-14)
    void testMouseLook()
    {
        using Platform::MouseLook;
        auto is = [](MouseLook::Escape e, bool unlock, bool swallow) { return e.unlock == unlock && e.swallow == swallow; };
        {
            MouseLook look;
            check(!look.pressLeft() && !look.isLocked() && is(look.escape(true), false, false) && is(look.escape(false), false, false),
                "rozhlizeni: dokud neni zapnute, kliknuti nezamyka a ESC dostane hra");
        }
        {
            MouseLook look;
            look.enable();
            check(!look.isLocked() && is(look.escape(true), false, false) && is(look.escape(false), false, false),
                "rozhlizeni: zapnuti samo nezamyka a ESC bez zamku dostane hra");
            check(look.pressLeft() && look.isLocked(), "rozhlizeni: kliknuti kurzor zamkne");
            check(!look.pressLeft() && look.isLocked(), "rozhlizeni: dalsi kliknuti uz patri hre");

            check(is(look.escape(true), true, true) && !look.isLocked(), "rozhlizeni: ESC kurzor pusti a hra ho nedostane");
            check(is(look.escape(true), false, true) && is(look.escape(true), false, true) && is(look.escape(false), false, true),
                "rozhlizeni: hra nedostane ani opakovani drzeneho ESC a jeho pusteni");
            check(is(look.escape(true), false, false) && is(look.escape(false), false, false), "rozhlizeni: dalsi ESC uz dostane hra");
        }
        {
            MouseLook look;
            look.enable();
            look.pressLeft();
            (void)look.escape(true);
            check(look.pressLeft() && is(look.escape(false), false, true) && look.isLocked(),
                "rozhlizeni: kliknuti s drzenym ESC zamkne znovu a pusteni ESC hra nedostane");
            check(is(look.escape(true), true, true), "rozhlizeni: znovu zamceny kurzor dalsi ESC zase pusti");
        }
        {
            MouseLook look;
            look.enable();
            look.pressLeft();
            check(look.loseFocus() && !look.isLocked() && !look.loseFocus(), "rozhlizeni: ztrata fokusu kurzor pusti prave jednou");
            check(is(look.escape(true), false, false), "rozhlizeni: ztrata fokusu neni ESC, pristi ESC dostane hra");

            (void)look.escape(false);
            look.pressLeft();
            (void)look.escape(true);
            check(!look.loseFocus() && is(look.escape(true), false, false),
                "rozhlizeni: po ztrate fokusu s drzenym ESC patri pristi ESC hre");
        }
        {
            MouseLook look;
            look.enable();
            look.pressLeft();
            check(look.release() && !look.isLocked() && !look.release(), "rozhlizeni: minimalizace kurzor pusti prave jednou");
            check(look.pressLeft() && look.isLocked(), "rozhlizeni: po pusteni jde kliknutim zamknout znovu");
        }
    }

    struct LogicRig
    {
        Assets::ResourceManager resources;
        Input::InputState input;
        Render::LogicSnapshotBuffer<RecState> states;
        RecGame game;
        Render::TextureStreaming streaming{ resources, {} };
        Render::MeshStreaming meshStreaming{ resources };
        Host::LogicPipeline<RecGame> logic{ game, input, streaming, meshStreaming, states };

        void start()
        {
            Assets::AssetLoader assets(resources, {}, {});
            GLibpp::Core::TaskSystem tasks(1);
            SetupContext context{ resources, 640, 360, assets, tasks };
            logic.start(context);
        }

        // co by ted precetlo vykreslovani; false = od minula nic noveho
        bool read(Render::LogicSnapshot<RecState>& out)
        {
            if (!states.update_reader())
            {
                return false;
            }
            out = states.get_read_buffer();
            return true;
        }
    };

    void testLogicStart()
    {
        LogicRig rig;
        Render::LogicSnapshot<RecState> seen;
        check(!rig.read(seen), "logika: pred startem neni nic publikovano");

        rig.start();
        check(rig.game.setupCalls == 1 && rig.game.updateCalls == 0, "logika: start zavola setup prave jednou a zadny update");
        check(rig.game.seenResources == &rig.resources && rig.game.seenWidth == 640 && rig.game.seenHeight == 360,
            "logika: setup dostane uloziste assetu a rozmer okna");

        const bool got = rig.read(seen);
        check(got, "logika: start publikuje pocatecni stav");
        check(got && seen.state.marker == 7 && seen.state.steps == 0, "logika: publikovany pocatecni stav je ten ze setup");
        check(got && seen.tickTime == 0.0, "logika: pocatecni stav ma cas 0");
    }

    void testLogicStep()
    {
        LogicRig rig;
        rig.start();
        Render::LogicSnapshot<RecState> seen;
        rig.read(seen);

        // klavesa stisknuta pred krokem: krok ji vidi jako prave stisknutou
        rig.input.keyboard.setKeyState(kKeyA, true);
        rig.logic.step(0.25, 1.5);

        check(rig.game.updateCalls == 1 && rig.game.lastDt == 0.25f, "logika: krok zavola update jednou s delkou kroku");
        bool got = rig.read(seen);
        check(got, "logika: krok publikuje stav");
        check(got && seen.tickTime == 1.5, "logika: publikovany stav nese cas kroku");
        check(got && seen.state.steps == 1 && seen.state.travelled == 0.25f && seen.state.marker == 7,
            "logika: publikuje se stav PO update (a navazuje na stav ze setup)");
        check(got && seen.state.keyDown && seen.state.keyPressed, "logika: vstup se zmrazi pred update - hra vidi stisk z doby pred krokem");

        // druhy krok: stav pokracuje, klavesa je uz jen drzena
        rig.logic.step(0.25, 1.75);
        got = rig.read(seen);
        check(got && seen.tickTime == 1.75 && seen.state.steps == 2 && seen.state.travelled == 0.5f,
            "logika: stav se mezi kroky zachovava a meni na miste");
        check(got && seen.state.keyDown && !seen.state.keyPressed, "logika: v dalsim kroku je klavesa drzena, ne znovu stisknuta");
        check(!rig.read(seen), "logika: jeden krok = jedna publikace");
    }

    // znacky casti kroku pro telemetrii logiky (Telemetrie-2): poradi
    // Input, Streaming, Update, Publish; Update az po update hry, Publish az
    // po publikaci; krok po zadosti o ukonceni nezavola nic
    void testLogicStepPhases()
    {
        LogicRig rig;
        rig.start();
        Render::LogicSnapshot<RecState> seen;
        rig.read(seen);

        struct Mark
        {
            Core::LogicPhase phase;
            int updates;
            bool published;
        };
        Mark marks[8] = {};
        int count = 0;
        rig.game.quitAtStep = 1;
        rig.logic.step(0.25, 1.0, [&](Core::LogicPhase p) noexcept
        {
            if (count < 8)
            {
                Render::LogicSnapshot<RecState> s;
                marks[count++] = Mark{ p, rig.game.updateCalls, rig.read(s) };
            }
        });
        check(count == 4 && marks[0].phase == Core::LogicPhase::Input && marks[1].phase == Core::LogicPhase::Streaming
              && marks[2].phase == Core::LogicPhase::Update && marks[3].phase == Core::LogicPhase::Publish,
            "logika: znacky casti kroku prijdou v poradi vstup, streaming, update, publikace");
        check(count == 4 && marks[1].updates == 0 && marks[2].updates == 1 && !marks[2].published && marks[3].published,
            "logika: znacka update az po update hry, znacka publikace az po publikaci");

        int after = 0;
        rig.logic.step(0.25, 1.25, [&](Core::LogicPhase) noexcept { ++after; });
        check(after == 0, "logika: krok po zadosti o ukonceni zadnou znacku nezavola");
    }

    void testLogicInputFrozen()
    {
        LogicRig rig;
        rig.start();
        rig.game.pressDuringUpdate = &rig.input.keyboard;   // stisk prijde uprostred kroku

        Render::LogicSnapshot<RecState> seen;
        rig.logic.step(0.25, 0.25);
        rig.read(seen);
        check(!seen.state.keyDown, "logika: stisk behem kroku ten samy krok nevidi");

        rig.game.pressDuringUpdate = nullptr;
        rig.logic.step(0.25, 0.5);
        rig.read(seen);
        check(seen.state.keyDown && seen.state.keyPressed, "logika: stisk behem kroku vidi az dalsi krok");
    }

    // krok zmrazi i mys: hra vidi polohu, posun a tlacitko z doby pred krokem
    void testLogicMouse()
    {
        LogicRig rig;
        rig.start();
        Render::LogicSnapshot<RecState> seen;

        rig.input.mouse.setPosition(50, 10);
        rig.logic.step(0.25, 0.25);
        rig.read(seen);
        check(seen.state.mouseX == 50 && seen.state.mouseDeltaX == 0 && !seen.state.mouseDown,
            "logika: krok zmrazi polohu mysi z doby pred krokem");

        rig.input.mouse.setPosition(80, 10);
        rig.input.mouse.setButtonState(Input::MouseButton::Left, true);
        rig.logic.step(0.25, 0.5);
        rig.read(seen);
        check(seen.state.mouseX == 80 && seen.state.mouseDeltaX == 30 && seen.state.mouseDown,
            "logika: hra v kroku vidi posun mysi od minuleho kroku a drzene tlacitko");

        rig.logic.step(0.25, 0.75);
        rig.read(seen);
        check(seen.state.mouseDeltaX == 0 && seen.state.mouseDown, "logika: bez pohybu je posun v dalsim kroku nulovy");
    }

    void testLogicQuit()
    {
        LogicRig rig;
        rig.start();
        rig.game.quitAtStep = 2;
        Render::LogicSnapshot<RecState> seen;
        rig.read(seen);

        rig.logic.step(0.25, 0.25);
        check(!rig.logic.quitRequested(), "ukonceni: dokud hra nepozada, logika bezi");
        rig.read(seen);

        rig.logic.step(0.25, 0.5);
        check(rig.logic.quitRequested(), "ukonceni: po zadosti hry to logika hlasi");
        const bool got = rig.read(seen);
        check(got && seen.state.steps == 2 && seen.tickTime == 0.5, "ukonceni: krok se zadosti se jeste dokonci a publikuje");

        rig.logic.step(0.25, 0.75);
        check(rig.game.updateCalls == 2, "ukonceni: dalsi krok uz hru nevola");
        check(!rig.read(seen), "ukonceni: dalsi krok uz nic nepublikuje");
        check(rig.logic.quitRequested(), "ukonceni: zadost zustava");
    }

    // ---- 4) vyber obrazovky ----

    using Monitor = Platform::WindowWin32::MonitorData;

    Monitor monitor(const wchar_t* name, int width, int height, bool primary)
    {
        Monitor m{};
        m.name = name;
        m.width = width;
        m.height = height;
        m.isPrimary = primary;
        return m;
    }

    // selectMonitor dva pripady hlasi (Core::Log) - v testech je nikdo
    // nevypisuje, zustanou v bufferu
    std::wstring pick(const std::vector<Monitor>& monitors, const std::string& spec)
    {
        try
        {
            return Platform::selectMonitor(monitors, spec);
        }
        catch (const std::exception&)
        {
            return L"<vyjimka>";
        }   // nastaveni nesmi beh shodit
    }

    void testSelectMonitor()
    {
        const std::vector<Monitor> none;
        const std::vector<Monitor> single{ monitor(L"A", 1920, 1080, true) };
        // hlavni je velka obrazovka uprostred seznamu
        const std::vector<Monitor> three{
            monitor(L"SMALL", 1280, 720, false),
            monitor(L"MAIN", 2560, 1080, true),
            monitor(L"MID", 1920, 1080, false) };
        // dve stejne velke, hlavni je prvni
        const std::vector<Monitor> tiePrimaryFirst{ monitor(L"P", 1920, 1080, true), monitor(L"S", 1920, 1080, false) };
        const std::vector<Monitor> tiePrimaryLast{ monitor(L"S", 1920, 1080, false), monitor(L"P", 1920, 1080, true) };
        const std::vector<Monitor> noPrimary{ monitor(L"X", 800, 600, false), monitor(L"Y", 1024, 768, false) };

        check(pick(none, "smallest").empty(), "obrazovka: prazdny seznam -> vychozi umisteni");
        check(pick(three, "").empty(), "obrazovka: prazdny zapis -> vychozi umisteni");

        check(pick(three, "smallest") == L"SMALL", "obrazovka: smallest vybere nejmensi plochu");
        check(pick(single, "smallest") == L"A", "obrazovka: smallest s jedinou obrazovkou je ona");
        check(pick(tiePrimaryFirst, "smallest") == L"S" && pick(tiePrimaryLast, "smallest") == L"S",
            "obrazovka: smallest pri shode plochy vybere tu, ktera neni hlavni");

        check(pick(three, "primary") == L"MAIN", "obrazovka: primary vybere hlavni");
        check(pick(noPrimary, "primary") == L"X", "obrazovka: primary bez oznacene hlavni vezme prvni");

        check(pick(three, "secondary") == L"SMALL", "obrazovka: secondary vybere prvni, ktera neni hlavni");
        check(pick(tiePrimaryFirst, "secondary") == L"S", "obrazovka: secondary preskoci hlavni");
        check(pick(single, "secondary").empty(), "obrazovka: secondary bez vedlejsi obrazovky -> vychozi umisteni");

        check(pick(three, "0") == L"SMALL" && pick(three, "2") == L"MID", "obrazovka: cislo je poradi v seznamu");
        check(pick(three, "3").empty(), "obrazovka: poradi mimo seznam -> vychozi umisteni");
        check(pick(three, "0000000001") == L"MAIN", "obrazovka: nuly na zacatku cisla nevadi");
        // 2^64: cislo, ktere se nevejde do zadneho celociselneho typu
        check(pick(three, "18446744073709551616").empty(), "obrazovka: nesmyslne velke cislo -> vychozi umisteni, zadna vyjimka ani preteceni");

        check(pick(three, "\\\\.\\DISPLAY7") == L"\\\\.\\DISPLAY7", "obrazovka: jiny zapis se vraci jako jmeno zarizeni");
    }

    // ---- 5) vlakno, ktere vlastni svuj objekt ----

    // Co se s objektem delo a na kterem vlakne. Zije dele nez objekt i vlakno.
    struct WorkerLog
    {
        std::atomic<bool> created{ false };
        std::atomic<bool> destroyed{ false };
        std::atomic<bool> runEntered{ false };
        std::atomic<bool> endedByStop{ false };   // telo skoncilo na zadost, ne vyprsenim pojistky
        std::atomic<bool> stop{ false };
        std::atomic<int> stopCalls{ 0 };
        std::thread::id createdOn, ranOn, destroyedOn;

        // ohlaseni konce vlakna
        std::atomic<int> finishedCalls{ 0 };
        std::atomic<bool> finishedAfterDestroy{ false };   // objekt uz v tu chvili neexistoval
        std::thread::id finishedOn;
    };

    struct Worker
    {
        WorkerLog& log;
        bool throwInRun;

        Worker(WorkerLog& log, bool throwInRun) : log(log), throwInRun(throwInRun)
        {
            log.createdOn = std::this_thread::get_id();
            log.created = true;
        }

        ~Worker()
        {
            log.destroyedOn = std::this_thread::get_id();
            log.destroyed = true;
        }

        // bezi, dokud neprijde stop; pojistka 3 s, aby chyba v testovanem kodu test nezasekla
        void run()
        {
            log.ranOn = std::this_thread::get_id();
            log.runEntered = true;
            if (throwInRun)
            {
                throw std::runtime_error("telo selhalo");
            }

            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
            while (!log.stop && std::chrono::steady_clock::now() < deadline)
            {
                std::this_thread::yield();
            }
            log.endedByStop = log.stop.load();
        }
    };

    // ceka na podminku nejvys 3 s
    template <typename Condition>
    bool eventually(Condition&& condition)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (!condition())
        {
            if (std::chrono::steady_clock::now() >= deadline)
            {
                return false;
            }
            std::this_thread::yield();
        }
        return true;
    }

    struct WorkerThread
    {
        WorkerLog log;
        Host::OwnedThread thread;

        explicit WorkerThread(bool throwInCreate = false, bool throwInRun = false)
            : thread(
                [this, throwInCreate, throwInRun]()
                {
                    if (throwInCreate)
                    {
                        throw std::runtime_error("vznik selhal");
                    }
                    return std::make_unique<Worker>(log, throwInRun);
                },
                [](Worker& worker) { worker.run(); },
                [this]()
                {
                    ++log.stopCalls;
                    log.stop = true;
                },
                [this]() noexcept
                {
                    log.finishedAfterDestroy = log.destroyed.load() || !log.created.load();
                    log.finishedOn = std::this_thread::get_id();
                    ++log.finishedCalls;
                })
        {
        }
    };

    std::string messageOf(Host::OwnedThread& thread, bool fromReady)
    {
        try
        {
            if (fromReady)
            {
                thread.waitUntilReady();
            }
            else
            {
                thread.rethrowIfFailed();
            }
        }
        catch (const std::exception& error)
        {
            return error.what();
        }
        return "";
    }

    void testOwnedThread()
    {
        const std::thread::id here = std::this_thread::get_id();

        {
            // bezny beh
            WorkerThread w;
            w.thread.waitUntilReady();
            check(w.log.created, "vlakno: waitUntilReady se vrati az po vzniku objektu");
            check(eventually([&] { return w.log.runEntered.load(); }), "vlakno: po vzniku objektu bezi telo");
            check(!w.thread.failed(), "vlakno: bezici telo neni selhani");

            w.thread.stopAndJoin();
            check(w.log.endedByStop, "vlakno: stopAndJoin rekne telu, aby skoncilo");
            check(w.log.destroyed, "vlakno: po stopAndJoin uz objekt neexistuje");
            check(w.log.createdOn != here && w.log.ranOn == w.log.createdOn && w.log.destroyedOn == w.log.createdOn,
                "vlakno: objekt vznikl, bezel i zanikl na jednom vlakne, a ne na ridicim");
            check(messageOf(w.thread, false).empty() && !w.thread.failed(), "vlakno: po beznem konci neni co vyhodit");
            check(w.log.finishedCalls == 1 && w.log.finishedOn == w.log.createdOn && w.log.finishedAfterDestroy,
                "vlakno: konec ohlasi jednou, na svem vlakne a az po zaniku objektu");

            // opakovane volani nic nerozbije (a destruktor ho zavola potreti)
            w.thread.stopAndJoin();
        }
        {
            // objekt se nepodari vytvorit
            WorkerThread w(true, false);
            check(messageOf(w.thread, true) == "vznik selhal", "vlakno: selhani pri vzniku vyhodi waitUntilReady na cekajicim vlakne");
            w.thread.stopAndJoin();
            check(!w.log.created && !w.log.runEntered, "vlakno: po selhani vzniku telo nebezi");
            check(!w.thread.failed() && messageOf(w.thread, false).empty(), "vlakno: selhani vzniku neni selhani tela");
            check(w.log.finishedCalls == 1, "vlakno: konec ohlasi i po selhani vzniku");
        }
        {
            // telo vyhodi vyjimku
            WorkerThread w(false, true);
            w.thread.waitUntilReady();
            check(eventually([&] { return w.thread.failed(); }), "vlakno: vyjimku z tela ohlasi failed()");
            w.thread.stopAndJoin();
            check(w.log.destroyed && w.log.destroyedOn == w.log.createdOn, "vlakno: i po vyjimce objekt zanikne na svem vlakne");
            check(messageOf(w.thread, false) == "telo selhalo", "vlakno: vyjimku z tela vyhodi rethrowIfFailed znovu");
            check(w.log.finishedCalls == 1 && w.log.finishedAfterDestroy, "vlakno: konec ohlasi i po vyjimce z tela, az po zaniku objektu");
        }
        {
            // zadost o konec driv, nez telo stihlo zacit
            WorkerThread w;
            w.thread.waitUntilReady();
            w.thread.stopAndJoin();
            check(w.log.destroyed && (!w.log.runEntered || w.log.endedByStop), "vlakno: stop hned po startu vlakno nezasekne");
        }
        {
            // bez vyslovneho ukonceni: destruktor telo zastavi a na vlakno pocka
            WorkerLog log;
            {
                Host::OwnedThread thread(
                    [&log]() { return std::make_unique<Worker>(log, false); },
                    [](Worker& worker) { worker.run(); },
                    [&log]()
                    {
                        ++log.stopCalls;
                        log.stop = true;
                    });
                thread.waitUntilReady();
            }
            check(log.destroyed && (!log.runEntered || log.endedByStop),
                "vlakno: destruktor telo zastavi, pocka na vlakno a objekt je pryc");
        }
    }

    // ---- volba backendu pri startu (BackendChoice.h, Engine-15) ----
    void testBackendChoice()
    {
        using GLibpp::Host::BackendKind;
        using GLibpp::Host::BackendAvailability;
        using GLibpp::Host::BackendChoice;
        using GLibpp::Host::BackendRequest;
        using GLibpp::Host::chooseBackend;

        const BackendAvailability none{ false, false };        // binarka bez CUDA
        const BackendAvailability noDevice{ true, false };     // prelozena, ale bez GPU
        const BackendAvailability cuda{ true, true };          // vsechno

        auto is = [](const BackendChoice& c, bool ok, BackendKind b, bool automatic)
        {
            return c.ok == ok && c.backend == b && c.automatic == automatic && !c.reason.empty();
        };

        // DIB je vzdy
        check(is(chooseBackend(BackendRequest::DIB, none), true, BackendKind::DIB, false)
            && is(chooseBackend(BackendRequest::DIB, cuda), true, BackendKind::DIB, false),
            "backend: vyslovny DIB pobezi vzdy, i kdyz je CUDA dostupna");

        // vyslovna CUDA bez CUDA nikdy neprepadne na DIB
        check(is(chooseBackend(BackendRequest::CUDA, cuda), true, BackendKind::CUDA, false),
            "backend: vyslovna CUDA pobezi, kdyz je prelozena i dostupna");
        const BackendChoice notBuilt = chooseBackend(BackendRequest::CUDA, none);
        const BackendChoice noGpu = chooseBackend(BackendRequest::CUDA, noDevice);
        check(!notBuilt.ok && !noGpu.ok,
            "backend: vyslovna CUDA, ktera nejde spustit, je chyba - zadny tichy prechod na DIB");
        check(notBuilt.reason.find("prelozeny") != std::string::npos && noGpu.reason.find("zarizeni") != std::string::npos,
            "backend: chyba rika proc (neprelozena / bez zarizeni)");

        // auto: nejlepsi dostupny, vzdy oznaceny jako automaticky
        check(is(chooseBackend(BackendRequest::Auto, cuda), true, BackendKind::CUDA, true),
            "backend: auto vybere CUDA, kdyz je prelozena i dostupna");
        check(is(chooseBackend(BackendRequest::Auto, none), true, BackendKind::DIB, true)
            && is(chooseBackend(BackendRequest::Auto, noDevice), true, BackendKind::DIB, true),
            "backend: auto bez CUDA (neprelozena nebo bez zarizeni) vybere DIB a oznaci ho jako automaticky");

        // cteni z konfigurace a prikazove radky
        using GLibpp::Host::parseBackendRequest;
        check(parseBackendRequest("auto") == BackendRequest::Auto && parseBackendRequest("DIB") == BackendRequest::DIB
            && parseBackendRequest("Cuda") == BackendRequest::CUDA,
            "backend: auto / dib / cuda bez ohledu na velikost pismen");
        check(!parseBackendRequest("gl") && !parseBackendRequest("") && !parseBackendRequest("cuda "),
            "backend: neznama hodnota se neprecte");

        // jmeno v titulku a v logu je totez, co rika backend
        check(std::string(GLibpp::Host::backendName(BackendKind::DIB)) == GLibpp::Render::GuardedBackendDIB::kBackendName
            && std::string(GLibpp::Host::backendName(BackendKind::CUDA)) == "CUDA",
            "backend: jmeno backendu souhlasi s Backend::kBackendName");
    }

    // ---- volba prezenteru pri startu (PresenterChoice.h, Present-2) ----
    void testPresenterChoice()
    {
        using GLibpp::Host::BackendKind;
        using GLibpp::Host::PresenterAvailability;
        using GLibpp::Host::PresenterChoice;
        using GLibpp::Host::PresenterKind;
        using GLibpp::Host::PresenterRequest;
        using GLibpp::Host::choosePresenter;

        PresenterAvailability none;                       // stroj bez D3D11
        none.d3d11Problem = "zadny adapter";
        PresenterAvailability d3d11;
        d3d11.d3d11 = true;

        auto is = [](const PresenterChoice& c, bool ok, PresenterKind k, bool automatic)
        {
            return c.ok == ok && c.kind == k && c.automatic == automatic && !c.reason.empty();
        };

        check(is(choosePresenter(PresenterRequest::GDI, BackendKind::DIB, none), true, PresenterKind::GDI, false)
            && is(choosePresenter(PresenterRequest::GDI, BackendKind::DIB, d3d11), true, PresenterKind::GDI, false),
            "prezenter: vyslovne GDI pobezi vzdy, i kdyz je D3D11 dostupne");
        check(is(choosePresenter(PresenterRequest::D3D11, BackendKind::DIB, d3d11), true, PresenterKind::D3D11, false),
            "prezenter: vyslovne D3D11 pobezi, kdyz je dostupne");
        const PresenterChoice missing = choosePresenter(PresenterRequest::D3D11, BackendKind::DIB, none);
        check(!missing.ok && missing.reason.find("zadny adapter") != std::string::npos,
            "prezenter: vyslovne D3D11, ktere nejde, je chyba s duvodem - zadny tichy prechod na GDI");
        check(is(choosePresenter(PresenterRequest::Auto, BackendKind::DIB, d3d11), true, PresenterKind::D3D11, true),
            "prezenter: auto vybere D3D11, kdyz je dostupne");
        const PresenterChoice fallback = choosePresenter(PresenterRequest::Auto, BackendKind::DIB, none);
        check(is(fallback, true, PresenterKind::GDI, true) && fallback.reason.find("zadny adapter") != std::string::npos,
            "prezenter: auto bez D3D11 vybere GDI, oznaci ho jako automaticky a rekne proc");

        check(is(choosePresenter(PresenterRequest::Auto, BackendKind::D3D12, d3d11), true, PresenterKind::D3D12, true)
            && is(choosePresenter(PresenterRequest::D3D12, BackendKind::D3D12, none), true, PresenterKind::D3D12, false),
            "prezenter: backend D3D12 ma prezenter D3D12, i kdyz D3D11 jde nebo ne");
        check(is(choosePresenter(PresenterRequest::GDI, BackendKind::D3D12, d3d11), true, PresenterKind::GDI, false),
            "prezenter: vyslovne GDI jde i s backendem D3D12");
        check(is(choosePresenter(PresenterRequest::D3D11, BackendKind::D3D12, d3d11), false, PresenterKind::D3D11, false),
            "prezenter: D3D11 s backendem D3D12 je chyba, zadna ticha zamena");
        bool refused = true;
        for (const BackendKind other : { BackendKind::DIB, BackendKind::CUDA, BackendKind::OpenGL })
        {
            refused = refused && !choosePresenter(PresenterRequest::D3D12, other, d3d11).ok
                && choosePresenter(PresenterRequest::Auto, other, d3d11).kind == PresenterKind::D3D11;
        }
        check(refused, "prezenter: D3D12 s jinym backendem je chyba a auto ho nevybere");

        using GLibpp::Host::parsePresenterRequest;
        check(parsePresenterRequest("auto") == PresenterRequest::Auto && parsePresenterRequest("GDI") == PresenterRequest::GDI
            && parsePresenterRequest("D3d11") == PresenterRequest::D3D11
            && parsePresenterRequest("D3D12") == PresenterRequest::D3D12,
            "prezenter: auto / gdi / d3d11 / d3d12 bez ohledu na velikost pismen");
        check(!parsePresenterRequest("d3d13") && !parsePresenterRequest("") && !parsePresenterRequest("gdi "),
            "prezenter: neznama hodnota se neprecte");

        check(std::string(GLibpp::Host::presenterName(PresenterKind::GDI)) == GLibpp::Platform::PresenterGDI::kName
            && std::string(GLibpp::Host::presenterName(PresenterKind::D3D11)) == GLibpp::Platform::PresenterD3D11::kName
            && std::string(GLibpp::Host::presenterName(PresenterKind::D3D12)) == GLibpp::Platform::PresenterD3D12::kName,
            "prezenter: jmeno souhlasi s Presenter::kName");
    }

    // ---- prepinace hostitele na prikazove radce (HostOptions.h) ----
    void testHostOptions()
    {
        using GLibpp::Host::BackendRequest;
        using GLibpp::Host::PresenterRequest;
        using GLibpp::Host::applyHostOption;

        GLibpp::Host::Settings settings;
        const BackendRequest& backend = settings.backend;
        const PresenterRequest& presenter = settings.presenter;
        const auto apply = [&settings](const char* name, const char* value)
        {
            GLibpp::Host::Arguments arguments({ name, value });
            return arguments.next() && applyHostOption(arguments, settings);
        };
        check(apply("--backend", "dib")
            && backend == BackendRequest::DIB && presenter == PresenterRequest::Auto,
            "prepinace: --backend zapise backend a prezenter necha");
        check(apply("--present", "gdi")
            && presenter == PresenterRequest::GDI && backend == BackendRequest::DIB,
            "prepinace: --present zapise prezenter a backend necha");
        check(!apply("--spawn-rate", "100")
            && backend == BackendRequest::DIB && presenter == PresenterRequest::GDI,
            "prepinace: cizi prepinac nepatri hostiteli a nic nezmeni");

        auto throws = [&](const char* name, const char* value)
        {
            try
            {
                apply(name, value);
            }
            catch (const std::runtime_error&)
            {
                return true;
            }
            return false;
        };
        check(throws("--backend", "gl") && throws("--present", "vulkan")
            && backend == BackendRequest::DIB && presenter == PresenterRequest::GDI,
            "prepinace: neplatna hodnota je chyba a nic nezmeni");

        check(apply("--show-fps", "") && settings.fpsCounter && !settings.splitView, "prepinace: --show-fps zapne pocitadlo snimku");
        check(!settings.gpuDiagnostics && apply("--gpu-diagnostics", "") && settings.gpuDiagnostics, "prepinace: --gpu-diagnostics zapne zaznam o karte");
        check(!settings.fullscreen && apply("--fullscreen", "") && settings.fullscreen, "prepinace: --fullscreen zapne celou obrazovku");
        settings.render.fpsLimit = 60.0;
        check(apply("--unlimited-fps", "") && !settings.render.vsync && settings.render.fpsLimit == 0.0,
            "prepinace: --unlimited-fps vypne vsync i strop snimku");
        check(apply("--split-view", "") && settings.splitView && apply("--triangle-stats", "") && settings.render.triangleStats
            && apply("--telemetry", "a.csv") && settings.render.telemetry && settings.render.telemetryCsv == "a.csv",
            "prepinace: rozdeleny pohled, pocty trojuhelniku a telemetrie");
    }
}

namespace GLibppTests
{

    void runHostTests()
    {
        section("Mys");
        testMouse();

        section("Rozhlizeni mysi");
        testMouseLook();

        section("Klavesnice");
        testKeyboard();
        testKeyboardTwoThreads();
        testKeymapWin32();

        section("Host: typ hry z pohledu logiky");
        testConcept();

        section("Host: logika jako kroky");
        testLogicStart();
        testLogicStep();
        testLogicStepPhases();
        testLogicInputFrozen();
        testLogicMouse();
        testLogicQuit();

        section("Host: volba backendu");
        testBackendChoice();

        section("Host: volba prezenteru");
        testPresenterChoice();
        testHostOptions();

        section("Host: vyber obrazovky");
        testSelectMonitor();

        section("Host: vlakno, ktere vlastni svuj objekt");
        testOwnedThread();
    }
}
