#pragma once

// Renderer.h musi byt prvni: prinasi hlavicky, ktere backendy potrebuji pred
// sebou (backlog Build-3). Hlavicku zarizeni (DeviceDIB.h, DeviceCUDA.h) si
// vklada aplikace, az po teto.
#include "Renderer.h"

#include "GameLogic.h"
#include "LogicPipeline.h"
#include "MonitorSelect.h"

#include "Input.h"
#include "Keymap.h"
#include "LogicSnapshot.h"
#include "ResourceManager.h"
#include "RunState.h"
#include "TimeManager.h"
#include "WindowWin32.h"

#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <windows.h>

namespace GLibpp::Host {

    // Nastaveni behu: okno a casovani. Aplikace ho vyplni (demo z glibpp.ini)
    // a preda Host::run; hostitel si z nej cte jen pri startu.
    struct Settings {
        // klientska plocha okna v pixelech
        uint32_t width = 800;
        uint32_t height = 600;

        // Text titulku pri startu; prazdny = vychozi text okna. Vykreslovaci
        // smycka titulek jednou za sekundu prepise statistikami (backlog
        // Engine-7), takze je videt jen chvili.
        std::string title;

        // na ktere obrazovce okno vznikne - zapis viz Host::selectMonitor
        std::string monitor = "smallest";

        bool fullscreen = false;   // okno bez ramu pres celou obrazovku, bez kurzoru
        bool maximized = false;
        bool hideCursor = false;

        // frekvence pevneho kroku logiky
        float logicHz = 60.0f;

        // nastaveni vykreslovaci smycky (vsync, vypisy)
        Render::RenderSettings render;
    };

    namespace detail {

        // priorita volajiciho vlakna; neuspech se nehlasi, program bezi dal
        inline void setCurrentThreadPriority(int priority) noexcept
        {
            SetThreadPriority(GetCurrentThread(), priority);
        }

        // Zastavi vykreslovani a pocka na jeho vlakno, at uz blok skonci
        // normalne nebo vyjimkou: std::thread, na ktery nikdo nepockal, by
        // jinak v destruktoru ukoncil cely program.
        template <typename RendererT>
        struct RenderThreadJoiner {
            RendererT& renderer;
            std::thread& thread;

            ~RenderThreadJoiner()
            {
                renderer.stop();
                if (thread.joinable()) thread.join();
            }
        };
    }

    // Spusti hru: vytvori okno, zarizeni Device a vykreslovaci smycku, necha
    // hru pripravit assety a pocatecni stav a pak ji krokuje pevnym krokem,
    // dokud neskonci. Vraci se az po ukonceni; do te doby blokuje.
    //
    // Co dodava hra, rikaji koncepty Host::GameLogic (setup, update) a
    // Render::DrawListSource (stav, interpolace, stavba draw listu). O oknu,
    // vlaknech, hodinach a predavani stavu mezi vlakny hra nevi nic.
    //
    // Vlakna:
    //  - VOLAJICI vlakno (hlavni) vlastni okno, pumpuje jeho zpravy a bezi na
    //    nem logika: Game::setup a pak Game::update pevnym krokem
    //    settings.logicHz. Priorita THREAD_PRIORITY_HIGHEST.
    //  - RENDER vlakno vykresluje tak rychle, jak staci (Renderer::runLoop,
    //    takt dava obrazovka), a vola Game::buildDrawList. Priorita
    //    THREAD_PRIORITY_ABOVE_NORMAL.
    //  Data mezi vlakny tecou jen dvema cestami: publikovany stav sveta
    //  (Core::LogicSnapshotBuffer) a pozadavek na zmenu velikosti okna.
    //  Obe vlakna k tomu sdileji objekt hry (update a buildDrawList bezi
    //  soubezne, oboji ho jen cte), uloziste assetu (pred startem do nej
    //  zapisuje logika, potom ho cte jen vykreslovani) a okno (vykreslovani
    //  do nej posila obraz a zpravou i text titulku).
    //
    // Poradi startu: okno -> zarizeni a targety -> Game::setup -> prvni stav
    // publikovan s casem 0 -> start render vlakna (zmrazi uloziste assetu a
    // nahraje je do zarizeni) -> smycka pevneho kroku.
    //
    // Konec: zavreni okna, nebo hra v kroku zavola LogicStep::requestQuit.
    // Smycka dobehne, vykreslovani se zastavi a pocka se na jeho vlakno;
    // teprve potom zanika zarizeni, uloziste assetu a okno. Totez plati, kdyz
    // Game::update vyhodi vyjimku - ta se po uklidu siri k volajicimu.
    //
    // Vstup: klavesy prijima jen okno v popredi; pri ztrate fokusu se
    // vsechny "pusti".
    //
    // Chyby: kdyz se okno nepodari vytvorit, vyhodi std::runtime_error.
    //
    // Zname potize prevzate z dema beze zmeny (backlog): zarizeni vznika na
    // hlavnim vlakne a kresli se na render vlakne (Stabilita-3); pri tazeni
    // okna logika stoji (Stabilita-7); okno se pri zavreni zrusi driv, nez
    // render vlakno dobehne (Stabilita-4); vyjimka na render vlakne neni
    // zachycena (Stabilita-5).
    //
    // game musi prezit volani a po jeho zacatku s nim volajici nesmi hybat.
    template <typename Device, typename Game>
        requires Render::DrawListSource<Game, Device> && GameLogic<Game>
    void run(Game& game, const Settings& settings)
    {
        using State = typename Game::State;
        using RendererT = Render::Renderer<Device, Game>;

        // Poradi deklaraci je poradi vlastnictvi: co je deklarovano pozdeji,
        // zanika driv. Renderer drzi odkaz na okno, assety, hru i buffer stavu.
        Platform::WindowWin32 window(static_cast<int>(settings.width), static_cast<int>(settings.height), settings.maximized);

        if (!window.build(selectMonitor(window.getMonitorInfoList(), settings.monitor))) {
            throw std::runtime_error("Failed to create window");
        }

        if (!settings.title.empty()) window.setTitle(settings.title);

        if (settings.fullscreen)
        {
            window.removeOverlapProperty();
            window.resizeWindowToFillScreen();
            window.hideCursor();
        }
        else if (settings.hideCursor)
        {
            // ve fullscreenu uz kurzor skryl blok vyse
            window.hideCursor();
        }

        Assets::ResourceManager resources;

        // jediny sdileny stav mezi vlakny: logika zapisuje, vykreslovani cte
        Core::LogicSnapshotBuffer<State> states;

        Core::Input input;

        // Smycka logiky a vykreslovani maji kazda svuj stav behu; logika
        // zastavuje vykreslovani, nikdy naopak.
        Core::RunState running;

        // Renderer nese draw list a pracovni pole hry - na haldu, ne na zasobnik
        std::unique_ptr<RendererT> renderer;

        window.setOnCloseCallback([&running]() {
            running.stop();
        });

        window.setKeyCallback([&input](Core::KeyMap key, bool pressed) {
            input.keyboard.setKeyState(static_cast<unsigned char>(key), pressed);
        });

        // pri ztrate fokusu vsechny klavesy "pustit": jejich uvolneni uz okno
        // nedostane (vstup chodi jen aplikaci v popredi) a hra by je jinak
        // povazovala za stale drzene
        window.setOnFocusLostCallback([&input]() {
            input.keyboard.releaseAll();
        });

        // velikost se zmeni na render vlakne, na zacatku dalsiho snimku
        window.setOnResizeCallback([&renderer](uint32_t width, uint32_t height) {
            if (renderer)
            {
                renderer->resizeRequestSet(width, height);
                std::cout << "resized: " << width << " ; " << height << std::endl;
            }
        });

        window.registerRawInputDevices();

        renderer = std::make_unique<RendererT>(window, resources, game, states, settings.logicHz, settings.render);

        // spolecny pocatek s hodinami vykreslovani; hodiny bezi uz behem
        // pripravy assetu
        Core::TimeManager timer(settings.logicHz, true);

        LogicPipeline<Game> logic(game, input, states);

        // hra pripravi assety a pocatecni stav; ten je venku driv, nez render
        // vlakno zacne cist
        SetupContext setupContext{ resources, window.getClientWidth(), window.getClientHeight() };
        logic.start(setupContext);

        running.start();

        detail::setCurrentThreadPriority(THREAD_PRIORITY_HIGHEST);

        std::thread renderThread([&renderer]() {
            detail::setCurrentThreadPriority(THREAD_PRIORITY_ABOVE_NORMAL);
            renderer->runLoop();
        });

        // od teto chvile: at blok skonci jakkoli, vykreslovani se zastavi a
        // na vlakno se pocka driv, nez zanikne cokoli, na co saha
        detail::RenderThreadJoiner<RendererT> joiner{ *renderer, renderThread };

        while (running.isRunning())
        {
            window.pollEvents();

            // pevny krok: probehne tolikrat, kolik kroku od minula ubehlo;
            // tickTime je logicky cas kroku (nasobek delky kroku), ne okamzik
            // vypoctu
            timer.tickAndDispatchAction([&logic](double dt, double tickTime) {
                logic.step(dt, tickTime);
            });

            if (logic.quitRequested()) running.stop();

            timer.waitUntilNextStep();
        }
    }

}
