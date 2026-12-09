// Rotujici krychle - druhe pouziti enginu vedle dema (backlog Engine-9).
//
// K cemu to je: engine dosud znal jedineho klienta, demo s autem, a rozhrani
// navrzene podle jedineho klienta se ohne podle nej. Krychle je nejmensi
// program, ktery engine pouziva stejnym zpusobem jako demo (dve vlakna, pevny
// krok logiky, interpolace mezi stavy), a ukazuje, co z toho engine nabizi
// hotove a co si klient dnes musi napsat sam.
//
// Soubor ma dve casti:
//   1) KRYCHLE  - to, co je na teto aplikaci jejiho: stav, krok logiky,
//                 assety a stavba draw listu. Tolik kodu by mel klient psat.
//   2) HOSTITEL - opsano z App::initialize a App::run (App.h).
// Cast 2 je kopie. Kazdy jeji radek je kod, ktery ma byt v enginu. Je to
// kopie ZKRACENA na to, co krychle potrebuje: z App chybi stav klavesnice,
// reakce na ztratu fokusu, cela obrazovka a konfigurace. Rozsah hostitele v
// enginu je tedy vetsi nez to, co je videt tady.
//
// ---------------------------------------------------------------------------
// CO SLO POUZIT TAK, JAK TO JE
// ---------------------------------------------------------------------------
//   - vykreslovaci smycka (Render::Renderer<Device, Game>): targety okna a
//     jejich zmena velikosti, nahrani assetu do zarizeni, prijem stavu od
//     logiky a interpolace v case, prehrani draw listu, present, cekani na
//     obrazovku. Krychle k ni doda jen typ hry (CubeGame nize) - od Engine-3;
//     do te doby mela celou smycku opsanou
//   - obalka publikovaneho stavu s casem kroku a jeji trojity buffer
//     (Core::LogicSnapshot, Core::LogicSnapshotBuffer)
//   - okno a jeho udalosti (Platform::WindowWin32)
//   - zarizeni (Render::DeviceDIB) - krychle na nej sama nesaha
//   - uloziste assetu (Assets::ResourceManager) a MeshFactory
//   - draw list (Render::DrawList)
//   - hodiny a pevny krok (Core::TimeManager), stav smycky (Core::RunState)
//   - matematika (Mtx4, Vec4, Quaternion) a kamera (Geometry::Camera)
//   - nastaveni prekladu: projekt zadne vlastni nema (Directory.Build.props)
//
// ---------------------------------------------------------------------------
// CO KRYCHLE MUSELA OBEJIT NEBO OPSAT  (zadani pro Engine-5 a dalsi)
// ---------------------------------------------------------------------------
//  1. Hostitel neexistuje - dela ho App, a App je demo.
//     Opsano odtud (cast 2): stavba okna a napojeni jeho udalosti na
//     Renderer (zmena velikosti, zavreni, klavesy), spolecny pocatek hodin
//     obou vlaken, prvni publikovani pred startem render vlakna,
//     publikovani s casem kroku, start vlakna a priority, smycka pevneho
//     kroku, poradi ukonceni (zastavit vykreslovani, pockat na vlakno) a
//     poradi vlastnictvi (okno -> assety -> hra -> Renderer).
//     -> Engine-5.
//
//  2. Vyber monitoru ("nejmensi obrazovka") je v App::resolveMonitorName.
//     Opsano ve zkracene podobe (smallestMonitor). Patri k oknu nebo
//     hostiteli, ne do dema. -> Engine-5.
//
//  3. Titulek okna nema krychle v ruce. Renderer do nej jednou za sekundu
//     pise statistiky pevnym formatem, ve kterem pro jmeno aplikace neni
//     misto, takze "Krychle" je v titulku videt jen prvni sekundu; okno
//     navic vznika s pevnym textem "Moje WinAPI okno".
//     -> Engine-7 (text titulku), Engine-5 (titulek pise smycka Rendereru;
//     ta patri hostiteli).
//
//  4. Hlavicky enginu, ktere se neprelozi samy o sobe: DeviceDIB.h potrebuje
//     pred sebou WindowWin32.h a RenderTargetDescriptor.h (oboje prinese
//     Renderer.h, proto musi byt prvni). Dalsi takove jsou DeviceBase.h,
//     DeviceTargetBase.h, Viewport.h a TimeManager.h. -> Build-3.
//
//  5. Backend je napevno DIB. Demo ho voli makrem v App.h a cela cast buildu
//     pro CUDA je v GLibpp.vcxproj; priklad by ji musel opsat. -> Build-9.
//
//  6. DrawList je sablona nad typem zarizeni a kapacitou, takze je typ
//     zarizeni videt i v signature stavby draw listu a kapacitu musi hra
//     urcit pri prekladu. -> Engine-1.
//
//  7. Ktere .cpp enginu je potreba prelozit (Mtx4, Vec4, Mesh, MeshFactory,
//     WindowWin32), musi klient vedet a vypsat ve svem projektu. -> Build-11.
//
// S kopii hostitele krychle zdedila i jeho zname potize, zamerne beze zmeny:
// zarizeni vznika na hlavnim vlakne a kresli se na render vlakne
// (Stabilita-3), pri tazeni okna simulace stoji (Stabilita-7), okno se pri
// zavreni zrusi driv, nez render vlakno dobehne (Stabilita-4) a vyjimka na
// render vlakne neni zachycena (Stabilita-5). Vyjimka na hlavnim vlakne po
// startu render vlakna by program ukoncila bez uklidu (std::thread, na ktery
// nikdo nepockal); dnes ji tam nic nevyhodi.
// Pres Renderer z enginu se krychle tyka i Chyba-3: nepovedene vytvoreni nebo
// zmena velikosti targetu okna dnes ukonci proces.
//
// Ovladani: ESC nebo zavreni okna ukonci program.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

// Renderer.h musi byt pred DeviceDIB.h (bod 4).
#include "Renderer.h"
#include "DeviceDIB.h"

#include "DrawCommand.h"
#include "DrawListSource.h"
#include "LogicSnapshot.h"
#include "ResourceManager.h"
#include "MeshFactory.h"
#include "Camera.h"
#include "Mathematics.h"
#include "Mtx4.h"
#include "Vec4.h"
#include "Quaternion.h"
#include "Keymap.h"
#include "TimeManager.h"
#include "RunState.h"
#include "WindowWin32.h"

namespace {

    namespace Assets = GLibpp::Assets;
    namespace Core = GLibpp::Core;
    namespace Geometry = GLibpp::Geometry;
    namespace Platform = GLibpp::Platform;
    namespace Render = GLibpp::Render;

    // backend je dan pri prekladu (bod 5)
    using Device = Render::DeviceDIB;

    // =======================================================================
    // 1) KRYCHLE - to, co je na teto aplikaci jejiho
    // =======================================================================

    // Stav sveta: jedine, co se v case meni, je natoceni krychle.
    // Kopiruje se pri kazdem publikovani i interpolaci, proto zadna halda.
    struct CubeState {
        Quaternion orientation;

        // Stav mezi dvema kroky logiky. Skryty friend nalezeny pres ADL -
        // konvence interpolace enginu (viz Vec4.h); vola ho Renderer.
        friend CubeState Slerp(const CubeState& a, const CubeState& b, float t)
        {
            CubeState r;
            r.orientation = Slerp(a.orientation, b.orientation, t);
            return r;
        }
    };

    // Handly na to, co se kresli. Vzniknou pred startem render vlakna a pak
    // se uz nemeni, takze nemusi cestovat ve stavu.
    struct CubeAssets {
        Assets::MeshInstanceHandle cube = Assets::MESH_INSTANCE_HANDLE_INVALID;
    };

    // Registrace assetu. Vola se na hlavnim vlakne pred startem render
    // vlakna - po zmrazeni uz uloziste registraci neprijima.
    CubeAssets registerAssets(Assets::ResourceManager& resources)
    {
        const Assets::MeshHandle mesh = resources.meshRegister(Geometry::MeshFactory::CreateCube(2.0f));

        CubeAssets assets;
        assets.cube = resources.meshInstanceRegister(mesh, Mtx4::Identity(), Render::Color(200, 120, 40), false);
        return assets;
    }

    // Jeden krok logiky (pevny krok dt sekund). Dve ruzne rychlosti kolem
    // dvou os sveta, aby se krychle prevalovala a ukazala vsechny steny.
    void update(CubeState& state, float dt)
    {
        constexpr float kSpinY = 0.9f; // rad/s
        constexpr float kSpinX = 0.5f; // rad/s

        state.orientation.rotateY(kSpinY * dt);
        state.orientation.rotateX(kSpinX * dt);

        // skladani po krocich pomalu ztraci jednotkovou delku
        state.orientation.normalize();
    }

    // Hra z pohledu vykreslovani: typ, kterym se parametrizuje Renderer
    // (pozadavky viz DrawListSource.h). Rika, jaky stav se publikuje, kolik
    // commandu ma nejvys jeden snimek a jak se ze stavu postavi draw list.
    struct CubeGame {

        using State = CubeState;

        // snimek krychle ma 9 commandu
        static constexpr size_t kDrawListCapacity = 16;

        CubeAssets assets;

        // Jeden snimek: stav -> seznam commandu. Vola se na render vlakne;
        // cte jen svuj parametr a assets, ktere se po startu vlakna nemeni.
        void buildDrawList(Render::DrawList<Device, kDrawListCapacity>& out, const CubeState& state,
                           const Render::FrameInfo<Device>& frame) const
        {
            // kamera stoji, takze neni soucasti stavu
            const Geometry::Camera camera(
                Vec4(0.0f, 1.8f, 6.0f, 1.0f),   // odkud
                Vec4(0.0f, 0.0f, 0.0f, 1.0f),   // kam
                Vec4(0.0f, 1.0f, 0.0f, 0.0f),   // nahoru
                GLibpp::Math::deg2rad(45.0f), 0.1f, 50.0f);

            out.setFramebuffer(frame.framebuffer);
            out.setDepthbuffer(frame.depthbuffer);
            out.setView(camera.calculateViewMatrix());
            out.setProjection(Mtx4::Perspective(camera.fovRad, frame.viewport.computeAspectRatio(), camera.nearZ, camera.farZ));
            out.setViewport(frame.viewport);
            out.clear(Render::Color(24, 28, 40));

            const Mtx4 world = state.orientation.toMatrix();

            out.setShader(Render::FragmentShaderId::Lambert);
            out.drawMesh(world, assets.cube);

            // osy vlastniho prostoru krychle, o kus delsi nez pul hrany, aby
            // vycnivaly ze sten; cary hloubku neresi, kresli se pres krychli
            out.drawAxis(Mtx4(world).scale(1.6f));
        }
    };

    // =======================================================================
    // 2) HOSTITEL - opsano z App (body 1 a 2)
    // =======================================================================

    // Jmeno obrazovky s nejmensi plochou; pri shode ma prednost ta, ktera
    // neni hlavni. Okno prikladu tak nezabira hlavni obrazovku.
    // Prazdny retezec = vychozi umisteni.
    std::wstring smallestMonitor(Platform::WindowWin32& window)
    {
        const auto monitors = window.getMonitorInfoList();
        if (monitors.empty()) return L"";

        const auto* best = &monitors.front();
        for (const auto& m : monitors)
        {
            const int64_t area = int64_t(m.width) * m.height;
            const int64_t bestArea = int64_t(best->width) * best->height;
            if (area < bestArea || (area == bestArea && best->isPrimary && !m.isPrimary)) best = &m;
        }
        return best->name;
    }

    // priorita volajiciho vlakna; neuspech se nehlasi, program bezi dal
    void setCurrentThreadPriority(int priority)
    {
        SetThreadPriority(GetCurrentThread(), priority);
    }

}

int main()
{
    try
    {
        constexpr float kLogicHz = 60.0f;

        // Poradi deklaraci je poradi vlastnictvi: Renderer drzi odkaz na okno,
        // assety, hru i buffer stavu, takze musi zaniknout pred nimi.
        Platform::WindowWin32 window(800, 600, false);
        if (!window.build(smallestMonitor(window)))
        {
            throw std::runtime_error("Okno se nepodarilo vytvorit");
        }
        window.setTitle(std::string("Krychle"));

        Assets::ResourceManager resources;
        const CubeGame game{ registerAssets(resources) };

        // jediny sdileny stav mezi vlakny: logika zapisuje, vykreslovani cte
        Core::LogicSnapshotBuffer<CubeState> logicStates;

        Render::Renderer<Device, CubeGame> renderer(window, resources, game, logicStates, kLogicHz);

        // Smycka hlavniho vlakna a vykreslovani maji kazda svuj stav behu;
        // hlavni vlakno zastavuje vykreslovani, nikdy naopak.
        Core::RunState running;

        window.setOnCloseCallback([&]() { running.stop(); });

        window.setKeyCallback([&](Core::KeyMap key, bool pressed) {
            if (key == Core::KeyMap::KEY_ESC && pressed) running.stop();
        });

        // velikost se zmeni na render vlakne, na zacatku dalsiho snimku
        window.setOnResizeCallback([&](uint32_t width, uint32_t height) {
            renderer.resizeRequestSet(width, height);
        });

        Core::TimeManager clock(kLogicHz, true); // spolecny pocatek s hodinami vykreslovani

        CubeState state;

        auto publish = [&](double tickTime) {
            Core::LogicSnapshot<CubeState>& out = logicStates.get_write_buffer();
            out.state = state;
            out.tickTime = tickTime;
            logicStates.publish();
        };

        // prvni stav musi byt venku driv, nez render vlakno zacne cist
        publish(0.0);

        running.start();

        setCurrentThreadPriority(THREAD_PRIORITY_HIGHEST);

        std::thread renderThread([&]() {
            setCurrentThreadPriority(THREAD_PRIORITY_ABOVE_NORMAL);
            renderer.runLoop();
        });

        while (running.isRunning())
        {
            window.pollEvents();

            // pevny krok: probehne tolikrat, kolik kroku od minula ubehlo;
            // tickTime je logicky cas kroku, ne okamzik vypoctu
            clock.tickAndDispatchAction([&](double dt, double tickTime) {
                update(state, static_cast<float>(dt));
                publish(tickTime);
            });

            clock.waitUntilNextStep();
        }

        renderer.stop();
        renderThread.join();
    }
    catch (const std::exception& error)
    {
        std::cout << error.what() << std::endl;
        return 1;
    }

    return 0;
}
