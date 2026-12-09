#pragma once

// Renderer.h musi byt prvni: prinasi hlavicky, ktere backendy potrebuji pred
// sebou (backlog Build-3). Hlavicku zarizeni (DeviceDIB.h, DeviceCUDA.h) si
// vklada aplikace, az po teto.
#include "Renderer.h"

#include "GameLogic.h"
#include "LogicPipeline.h"
#include "MonitorSelect.h"
#include "OwnedThread.h"

#include "Input.h"
#include "Keymap.h"
#include "LogicSnapshot.h"
#include "ResourceManager.h"
#include "RunState.h"
#include "TimeManager.h"
#include "WindowWin32.h"

#include <cstdint>
#include <exception>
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
    }

    // Spusti hru: vytvori okno, necha hru pripravit assety a pocatecni stav,
    // rozbehne vykreslovani a pak hru krokuje pevnym krokem, dokud neskonci.
    // Vraci se az po ukonceni; do te doby blokuje.
    //
    // Co dodava hra, rikaji koncepty Host::GameLogic (setup, update) a
    // Render::DrawListSource (stav, interpolace, stavba draw listu). O oknu,
    // vlaknech, hodinach a predavani stavu mezi vlakny hra nevi nic.
    //
    // Vlakna:
    //  - VOLAJICI vlakno (hlavni) vlastni okno, pumpuje jeho zpravy a bezi na
    //    nem logika: Game::setup a pak Game::update pevnym krokem
    //    settings.logicHz. Priorita THREAD_PRIORITY_HIGHEST.
    //  - RENDER vlakno vlastni zarizeni Device od vzniku po zanik: vytvori ho
    //    i s targety okna, nahraje do nej assety, kresli tak rychle, jak staci
    //    (Renderer::runLoop, takt dava obrazovka; vola Game::buildDrawList), a
    //    na konci ho zrusi. Priorita THREAD_PRIORITY_ABOVE_NORMAL.
    //  Data hry mezi vlakny tecou jen dvema cestami: publikovany stav sveta
    //  (Core::LogicSnapshotBuffer) a pozadavek na zmenu velikosti okna.
    //  K rizeni slouzi jeste zadost o zastaveni vykreslovani a zprava zpet,
    //  ze je vykreslovani pripravene nebo ze selhalo (Host::OwnedThread).
    //  Obe vlakna k tomu sdileji objekt hry (update a buildDrawList bezi
    //  soubezne, oboji ho jen cte), uloziste assetu (pred startem do nej
    //  zapisuje logika, potom ho cte jen vykreslovani) a okno (vykreslovani
    //  do nej posila obraz a zpravou i text titulku).
    //
    // Poradi startu: okno -> Game::setup -> prvni stav publikovan s casem 0
    // -> start render vlakna: zarizeni a targety, zmrazeni uloziste assetu a
    // jejich nahrani do zarizeni -> hlavni vlakno pocka, az je tohle hotove
    // -> smycka pevneho kroku. Hodiny logiky se spousti az tady, takze
    // priprava assetu, vznik zarizeni ani nahrani assetu se do casu hry
    // nepocitaji.
    //
    // Konec: zavreni okna, nebo hra v kroku zavola LogicStep::requestQuit.
    // Smycka dobehne, okno se schova, vykreslovani se zastavi a pocka se na
    // jeho vlakno (to pred koncem zrusi zarizeni); teprve potom zanika
    // uloziste assetu a okno. Zavreni okna ho samo nezrusi - okno existuje,
    // dokud do nej render vlakno muze kreslit.
    //
    // Chyby (std::exception i cokoli jineho): kdyz se nepodari vytvorit okno
    // nebo zarizeni, kdyz vyhodi Game::setup nebo Game::update, nebo kdyz
    // vyhodi vykreslovani na svem vlakne (napr. Game::buildDrawList), beh se
    // ukonci stejnym poradim jako vyse a vyjimka se preda volajicimu (ta z
    // render vlakna se vyhodi znovu na volajicim vlakne). Selze-li logika i
    // vykreslovani zaroven, preda se vyjimka logiky a ta z vykreslovani se
    // jen vypise na chybovy vystup.
    // NEPLATI pro chyby uvnitr funkci zarizeni oznacenych noexcept: kdyz se
    // nepodari vytvorit target okna nebo zmenit jeho velikost, proces skonci
    // bez uklidu (backlog Chyba-3; u CUDA zustane target rozbity, Chyba-14).
    //
    // Vstup: klavesy prijima jen okno v popredi; pri ztrate fokusu se
    // vsechny "pusti".
    //
    // Znama potiz prevzata z dema beze zmeny: pri tazeni okna nebo zmene jeho
    // velikosti logika stoji, protoze zpravy okna a logika sdili vlakno
    // (backlog Stabilita-7).
    //
    // game musi prezit volani a po jeho zacatku s nim volajici nesmi hybat.
    template <typename Device, typename Game>
        requires Render::DrawListSource<Game, Device> && GameLogic<Game>
    void run(Game& game, const Settings& settings)
    {
        using State = typename Game::State;
        using RendererT = Render::Renderer<Device, Game>;

        // Poradi deklaraci je poradi vlastnictvi: co je deklarovano pozdeji,
        // zanika driv. Render vlakno saha na okno, assety, hru, buffer stavu
        // a renderControl - vsechno to musi prezit jeho join.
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

        // stav behu vykreslovaci smycky a pozadavek na zmenu velikosti:
        // jedine, cim ostatni vlakna do vykreslovani mluvi
        Render::RenderLoopControl renderControl;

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
        window.setOnResizeCallback([&renderControl](uint32_t width, uint32_t height) {
            renderControl.resizeRequest.set({ width, height });
            std::cout << "resized: " << width << " ; " << height << std::endl;
        });

        window.registerRawInputDevices();

        LogicPipeline<Game> logic(game, input, states);

        // hra pripravi assety a pocatecni stav; ten je venku driv, nez render
        // vlakno zacne cist
        SetupContext setupContext{ resources, window.getClientWidth(), window.getClientHeight() };
        logic.start(setupContext);

        running.start();

        detail::setCurrentThreadPriority(THREAD_PRIORITY_HIGHEST);

        // Vykreslovani zije cele na svem vlakne: Renderer (zarizeni, targety)
        // tam vznikne, nahraje si assety, kresli a nakonec zanikne. Sem se
        // vraci jen zprava "pripraveno / selhalo".
        OwnedThread renderThread(
            [&window, &resources, &game, &states, &settings, &renderControl]()
            {
                detail::setCurrentThreadPriority(THREAD_PRIORITY_ABOVE_NORMAL);

                // Renderer nese draw list a pracovni pole hry - na haldu, ne
                // na zasobnik vlakna
                auto renderer = std::make_unique<RendererT>(window, resources, game, states,
                                                            settings.logicHz, settings.render, renderControl);
                renderer->uploadResources();
                return renderer;
            },
            [](RendererT& renderer) { renderer.runLoop(); },
            [&renderControl]() { renderControl.running.stop(); });

        // pocka, az je vykreslovani pripravene; kdyz se zarizeni nepodarilo
        // vytvorit, vyhodi tu jeho vyjimku
        renderThread.waitUntilReady();

        // spolecny pocatek s hodinami vykreslovani
        Core::TimeManager timer(settings.logicHz, true);

        try
        {
            while (running.isRunning())
            {
                window.pollEvents();

                // pevny krok: probehne tolikrat, kolik kroku od minula ubehlo;
                // tickTime je logicky cas kroku (nasobek delky kroku), ne
                // okamzik vypoctu
                timer.tickAndDispatchAction([&logic](double dt, double tickTime) {
                    logic.step(dt, tickTime);
                });

                if (logic.quitRequested() || renderThread.failed()) running.stop();

                timer.waitUntilNextStep();
            }
        }
        catch (...)
        {
            // logika selhala: uklidit vykreslovani a vyjimku logiky poslat dal.
            // Selhalo-li mezitim i vykreslovani, jeho vyjimka se jen vypise.
            window.hide();
            renderThread.stopAndJoin();
            try { renderThread.rethrowIfFailed(); }
            catch (const std::exception& error) { std::cerr << "vykreslovani take selhalo: " << error.what() << std::endl; }
            catch (...) { std::cerr << "vykreslovani take selhalo" << std::endl; }
            throw;
        }

        // Okno zmizi hned; zrusi se az po dobehnuti render vlakna (zanik
        // zarizeni muze chvili trvat a okno by do te doby jen neodpovidalo).
        window.hide();
        renderThread.stopAndJoin();

        // vyjimka z vykreslovani se preda volajicimu az po uklidu vlakna
        renderThread.rethrowIfFailed();
    }

}
