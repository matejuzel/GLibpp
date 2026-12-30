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

        // Rozdeleny pohled od zacatku: vpravo zive hloubka a mapa stinu
        // (Render::SplitView). Za behu ho prepina klavesa F8. CUDA ho zatim neumi.
        // F9 pak ulozi obraz i s panely; vpravo v ulozene hloubce je jen to, co hlavni
        // pohled nakreslil pres svuj okraj.
        bool splitView = false;

        // Kam klavesa F9 ulozi snimek (ScreenshotSaver.h): podslozka podle dne
        // a v ni obraz, hloubka a mapa stinu jako PNG. Relativni slozka se
        // hleda jako data hry (AssetLoader::defaultSearchDirectories): prvni misto, kde uz je jeji
        // prvni cast (work), jinak u exe. UTF-8; prazdna = F9 nic neuklada.
        std::string screenshotFolder = "work/screens";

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
