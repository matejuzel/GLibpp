#pragma once

#include "BackendChoice.h"
#include "PresenterChoice.h"
#include "Font.h"
#include "Keymap.h"
#include "Renderer.h"   // Render::RenderSettings

#include <cstdint>
#include <string>

namespace GLibpp::Host
{

    // Konzole ve hre (backlog Funkce-77): klavesa ji otevre pres horni cast
    // obrazu a uzivatel v ni spousti prikazy hry (GameLogic.h, registerCommands) a enginu.
    // Prikazy se pisi "set hour 22", "show hour", "show help".
    // Hra bezi dal, jen nedostava klavesy, mys a psany text. Volant zustava hre.
    struct ConsoleSettings
    {
        bool enabled = false;
        Input::KeyMap key = Input::KEY_GRAVE;   // klavesa pod Esc
        float height = 0.5f;                    // cast vysky obrazu, 0..1

        // Soubor, ze ktereho se za behu ctou dalsi prikazy, jeden na radku
        // (UTF-8, relativni k pracovni slozce); jiny program do nej muze
        // pripisovat; radek se provede, az za nim bude konec radku. Prazdny = nic.
        // Odpovedi pise vedle do souboru s priponou ".answers" (CommandFile.h).
        std::string commandFile;

        // Slozka, kam si konzole uklada historii, pohledy (save view) a zkratky
        // (bind, alias). Relativni se hleda jako screenshotFolder; prazdna =
        // nic si nepamatuje.
        std::string folder;

        // Slozka vedle exe, kam telemetrie zapnuta prikazem "set telemetry on" zapise
        // CSV snimku a kroku logiky, kdyz program jmeno souboru nezadal
        // (RenderSettings::telemetryCsv). Prazdna = jen souhrny do hlaseni.
        std::string telemetryFolder = "telemetrie";

        // pismo musi byt v systemu, jinak je to chyba pri startu
        Assets::FontRequest font{
            .family = "Consolas",
            .pixelHeight = 18,
        };
    };

    // Nastaveni behu: okno a casovani. Aplikace ho vyplni (demo z glibpp.ini)
    // a preda Host::run; hostitel si z nej cte jen pri startu.
    struct Settings
    {
        // klientska plocha okna ve skutecnych pixelech obrazovky, bez ohledu na
        // zvetseni zobrazeni ve Windows
        uint32_t width = 800;
        uint32_t height = 600;

        // Jmeno aplikace v titulku okna: pri startu samotne, pak jako zacatek
        // radku se statistikami, ktery vykreslovaci smycka pise jednou za
        // sekundu (Render::frameTitle). Prazdne = vychozi text okna, pak jen
        // statistiky.
        std::string title;

        // na ktere obrazovce okno vznikne - zapis viz Platform::selectMonitor
        std::string monitor = "smallest";

        // Okno bez ramu pres celou obrazovku, na ktere vzniklo; rozliseni obrazovky
        // se nemeni. Za behu ho prepina klavesa F11 a prikaz konzole "set
        // fullscreen", zpatky se vrati na puvodni misto a velikost. Kurzor je pri
        // tom skryty, jen s mouseLook si ho dal ridi rozhlizeni mysi.
        bool fullscreen = false;
        // okno se po vzniku maximalizuje (s ramem a listou); s fullscreen se do
        // maximalizovaneho vrati
        bool maximized = false;
        // kurzor nad oknem skryty po celou dobu behu (fullscreen ho skryva
        // sam); rozhlizeni mysi (mouseLook) si kurzor ridi samo
        bool hideCursor = false;

        // Rozhlizeni mysi (backlog Funkce-14): kliknuti do okna kurzor zamkne
        // a skryje, hra pak cte relativni pohyb mysi (Input::Mouse::motionX/Y,
        // isLocked); ESC nebo prepnuti do jine aplikace ho pusti - ten ESC hra
        // nedostane, az dalsi. Pravidla podrobne u WindowWin32::enableMouseLook.
        bool mouseLook = false;

        // Konzole s prikazy hry; vychozi vypnuta.
        ConsoleSettings console;

        // Hra cte psany text (Input::TextInput, LogicStep::input.text), treba
        // jmeno hrace. Konzole si ho zapne sama. Okno pak dostava i bezne
        // klavesove zpravy Windows, takze funguje i Alt+F4.
        bool textInput = false;

        // Kroku logiky za sekundu; hra ji smi v setup prepsat (SetupContext::logicHz).
        // Nekladna nebo nekonecna hodnota: Host::run skonci vyjimkou pred kreslenim.
        float logicHz = 60.0f;

        // Kolik vlaken smi naraz pracovat na startu hry (SetupContext::tasks) i s
        // vlaknem logiky; 0 = tolik, kolik ma procesor fyzickych jader, 1 = vsechno
        // udela vlakno logiky. Nejvys Core::TaskSystem::kMostThreads.
        uint32_t workerThreads = 0;

        // Rozdeleny pohled od zacatku: vpravo zive hloubka a mapa stinu
        // (Render::SplitView). Za behu ho prepina klavesa F8. CUDA ho zatim neumi.
        // F9 pak ulozi obraz i s panely; vpravo v ulozene hloubce je jen to, co hlavni
        // pohled nakreslil pres svuj okraj.
        bool splitView = false;

        // Pocet snimku za sekundu vlevo nahore v obraze (Render::FpsCounter), pismem
        // konzole. Za behu ho prepina prikaz konzole "set fpscounter". Je i na
        // snimcich obrazu (F9).
        bool fpsCounter = false;

        // Hledani zaseknuti karty: Direct3D 12 zaznamenava, kam karta dosla, a po jeji
        // ztrate to vypise. Kresleni je pomalejsi, zapinat jen kvuli tomu.
        bool gpuDiagnostics = false;

        // Kam klavesa F9 ulozi snimek (ScreenshotSaver.h): podslozka podle dne
        // a v ni obraz, hloubka a mapa stinu jako PNG. Relativni slozka se
        // hleda jako data hry (AssetLoader::defaultSearchDirectories): prvni misto, kde uz je jeji
        // prvni cast (work), jinak u exe. UTF-8; prazdna = F9 nic neuklada.
        std::string screenshotFolder = "work/screens";

        // nastaveni vykreslovaci smycky (vsync, vypisy)
        Render::RenderSettings render;

        // Cim se kresli; jako presenter ho cte jen Host::runWithBackend.
        BackendRequest backend = BackendRequest::Auto;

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
