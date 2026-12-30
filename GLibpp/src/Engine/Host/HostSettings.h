#pragma once

#include "PresenterChoice.h"
#include "Renderer.h"   // Render::RenderSettings

#include <cstdint>
#include <string>

namespace GLibpp::Host
{

    // Nastaveni behu: okno a casovani. Aplikace ho vyplni (demo z glibpp.ini)
    // a preda Host::run; hostitel si z nej cte jen pri startu.
    struct Settings
    {
        // klientska plocha okna v pixelech
        uint32_t width = 800;
        uint32_t height = 600;

        // Jmeno aplikace v titulku okna: pri startu samotne, pak jako zacatek
        // radku se statistikami, ktery vykreslovaci smycka pise jednou za
        // sekundu (Render::frameTitle). Prazdne = vychozi text okna, pak jen
        // statistiky.
        std::string title;

        // na ktere obrazovce okno vznikne - zapis viz Platform::selectMonitor
        std::string monitor = "smallest";

        bool fullscreen = false;   // okno bez ramu pres celou obrazovku, bez kurzoru
        // okno se po vzniku maximalizuje (s ramem a listou); s fullscreen
        // nema smysl - kombinace se nezkousela
        bool maximized = false;
        // kurzor nad oknem skryty po celou dobu behu (fullscreen ho skryva
        // sam); rozhlizeni mysi (mouseLook) si kurzor ridi samo
        bool hideCursor = false;

        // Rozhlizeni mysi (backlog Funkce-14): kliknuti do okna kurzor zamkne
        // a skryje, hra pak cte relativni pohyb mysi (Input::Mouse::motionX/Y,
        // isLocked); ESC nebo prepnuti do jine aplikace ho pusti - ten ESC hra
        // nedostane, az dalsi. Pravidla podrobne u WindowWin32::enableMouseLook.
        bool mouseLook = false;

        // frekvence pevneho kroku logiky
        float logicHz = 60.0f;

        // nastaveni vykreslovaci smycky (vsync, vypisy)
        Render::RenderSettings render;

        // Cim se obraz dostane do okna (backlog Present-2). Cte ho jen
        // Host::runWithBackend, ktery podle nej vybere platformu s prezenterem;
        // Host::run ho ignoruje (prezenter urcuje typ platformy).
        PresenterRequest presenter = PresenterRequest::Auto;

        // Hra cte herni volant (Input::RacingWheel, LogicStep::input.wheel).
        // Jen tehdy hostitel spusti vlakno ovladace, ktere zarizeni hleda a
        // cte; bez nej je volant trvale neaktivni.
        bool racingWheel = false;

        // Vypis pro prvni zapojeni volantu: nalezena zarizeni, osy a jejich
        // rozsahy, kazda zmena tlacitka a pohyb osy (Core::Log, uroven info).
        // Podle nej se opravuji profily (Input/Controller/WheelProfiles.h).
        bool racingWheelLog = false;
    };

}
