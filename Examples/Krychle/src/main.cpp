// Rotujici krychle - druhe pouziti enginu vedle dema (backlog Engine-9).
//
// K cemu to je: engine dosud znal jedineho klienta, demo s autem, a rozhrani
// navrzene podle jedineho klienta se ohne podle nej. Krychle je nejmensi
// program, ktery engine pouziva stejnym zpusobem jako demo (dve vlakna, pevny
// krok logiky, interpolace mezi stavy), a ukazuje, co z toho engine nabizi
// hotove a co si klient dnes musi napsat sam.
//
// Soubor ma tri casti:
//   1) KRYCHLE   - to, co je na teto aplikaci jejiho: stav, krok logiky,
//                  assety a stavba draw listu. Tolik kodu by mel klient psat.
//   2) VYKRESLOVACI SMYCKA - opsano z Renderer::runLoop (Renderer.h).
//   3) HOSTITEL  - opsano z App::initialize a App::run (App.h).
// Casti 2 a 3 jsou kopie. Kazdy jejich radek je kod, ktery ma byt v enginu.
// Jsou to kopie ZKRACENE na to, co krychle potrebuje: z Rendereru chybi
// diagnostika zaseku logiky a moznost vypnout vsync, z App stav klavesnice,
// reakce na ztratu fokusu, cela obrazovka a konfigurace. Rozsah hostitele
// a smycky v enginu je tedy vetsi nez to, co je videt tady.
//
// ---------------------------------------------------------------------------
// CO SLO POUZIT TAK, JAK TO JE
// ---------------------------------------------------------------------------
//   - okno a jeho udalosti (Platform::WindowWin32)
//   - zarizeni pres rozhrani DeviceBase (targety, registrace meshe, present)
//   - uloziste assetu (Assets::ResourceManager) a MeshFactory
//   - draw list a jeho prehrani (Render::DrawList, Render::submitDrawList)
//   - hodiny a pevny krok (Core::TimeManager), stav smycky (Core::RunState)
//   - predani stavu mezi vlakny (Core::ZeroAllocTripleBuffer), historie stavu
//     a vyber dvojice pro interpolaci (ZeroAllocStateHistory, selectSnapshotPair)
//   - schranka pro zmenu velikosti (Core::AtomicMailbox)
//   - titulek okna obecnymi funkcemi setTitle a postMessageSetTitle(text)
//   - matematika (Mtx4, Vec4, Quaternion) a kamera (Geometry::Camera)
//   - nastaveni prekladu: projekt zadne vlastni nema (Directory.Build.props)
// Zarizeni, assety ani draw list nebylo potreba kvuli krychli nijak menit.
//
// ---------------------------------------------------------------------------
// CO KRYCHLE MUSELA OBEJIT NEBO OPSAT  (zadani pro Engine-3, Engine-4, Engine-5)
// ---------------------------------------------------------------------------
//  1. Renderer<Device> nejde pouzit vubec.
//     - Renderer.h vklada Scene.h ze slozky dema; priklad tu slozku v cestach
//       nema, takze se hlavicka ani neprelozi.
//     - Konstruktor chce BufferedLogicState, tedy trojity buffer s herni
//       scenou dema (auto, kamera, handly dema).
//     - buildDrawList kresli scenu dema, captureFrame cte jeji capture
//       textury, RenderSettings nese shadery jejich panelu a kapacita draw
//       listu se pocita z poli dema.
//     Opsano odtud (cast 2): vytvoreni a zmena velikosti targetu, struktura
//     ResizeRequest, zmrazeni assetu a jejich nahrani do zarizeni, cteni
//     stavu a historie, vizualni cas a interpolace, draw list s arenou pro
//     davky a jeho prehrani, present, titulek jednou za sekundu, cekani na
//     kompozitor (vsync) i nahradni casovani.
//     -> Engine-3 (draw list stavi hra), Engine-4 (casovani a interpolace
//        ven ze smycky), Engine-2 (capture jako prikazy).
//
//  2. Hostitel neexistuje - dela ho App, a App je demo.
//     Opsano odtud (cast 3): stavba okna a napojeni jeho udalosti, spolecny
//     pocatek hodin obou vlaken, prvni publikovani pred startem render
//     vlakna, publikovani s casem kroku, start vlakna a priority, smycka
//     pevneho kroku, poradi ukonceni (zastavit vykreslovani, pockat na
//     vlakno) a poradi vlastnictvi (okno -> assety -> zarizeni).
//     -> Engine-5.
//
//  3. Obalka stavu s casem kroku (LogicState) a typ trojiteho bufferu jsou
//     definovane ve Scene.h dema. Klient si musi napsat vlastni a vedet, ze
//     cas kroku ma byt cas z TimeManager::dispatchAction, ne cas hodin.
//     -> Engine-5.
//
//  4. Vyber monitoru ("nejmensi obrazovka") je v App::resolveMonitorName.
//     Opsano ve zkracene podobe (smallestMonitor). Patri k oknu nebo
//     hostiteli, ne do dema. -> Engine-5.
//
//  5. Titulek okna se statistikami si krychle sklada sama. Hotova funkce
//     postMessageSetTitle(backend, timer, frameIndex) ma format radku pevny
//     a pro jmeno aplikace v nem neni misto; okno navic vznika s pevnym
//     textem "Moje WinAPI okno". Obnovovani titulku je soucast vykreslovaci
//     smycky. -> Engine-7 (text titulku), Engine-4 (titulek ven ze smycky).
//
//  6. Hlavicky enginu, ktere se neprelozi samy o sobe (zjisteno prekladem
//     kazde zvlast):
//       - DeviceDIB.h, DeviceBase.h: pred nimi musi byt WindowWin32.h
//       - DeviceDIB.h, DeviceTargetBase.h: pred nimi RenderTargetDescriptor.h
//       - Viewport.h: pred nim <cstdint>
//       - TimeManager.h: pred nim <iostream> a NOMINMAX pred windows.h
//     Proto ma blok #include niz pevne poradi. -> Build-3.
//
//  7. Backend je napevno DIB. Demo ho voli makrem v App.h a cela cast buildu
//     pro CUDA je v GLibpp.vcxproj; priklad by ji musel opsat. -> Build-9.
//
//  8. DrawList i DrawCommand jsou sablony nad typem zarizeni a kapacitu
//     draw listu musi klient urcit pri prekladu. Pracovni pole pro davky
//     (batchArena) si drzi klient a predava ho pri kazdem prehrani; je
//     nepovinne (bez nej se kresli po jednom), krychle ho ma, aby sla
//     stejnou cestou jako demo. -> Engine-1, Engine-3.
//
//  9. Ktere .cpp enginu je potreba prelozit (Mtx4, Vec4, Mesh, MeshFactory,
//     WindowWin32), musi klient vedet a vypsat ve svem projektu. -> Build-11.
//
// S kopii hostitele krychle zdedila i jeho zname potize, zamerne beze zmeny:
// zarizeni vznika na hlavnim vlakne a kresli se na render vlakne
// (Stabilita-3), pri tazeni okna simulace stoji (Stabilita-7), okno se pri
// zavreni zrusi driv, nez render vlakno dobehne (Stabilita-4) a vyjimka na
// render vlakne neni zachycena (Stabilita-5). Vyjimka na hlavnim vlakne po
// startu render vlakna by program ukoncila bez uklidu (std::thread, na ktery
// nikdo nepockal); dnes ji tam nic nevyhodi. Nepovedene vytvoreni nebo zmena
// velikosti targetu dnes ukonci proces (noexcept, Chyba-3); az noexcept
// zmizi, resize() by si handle prepsal neplatnym.
//
// Ovladani: ESC nebo zavreni okna ukonci program.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")

#include <cstdint>
#include <exception>
#include <format>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>

// Poradi prvnich tri hlavicek je dane tim, ze nejsou sobestacne (bod 6).
#include "RenderTargetDescriptor.h"
#include "WindowWin32.h"
#include "DeviceDIB.h"

#include "Viewport.h"
#include "Color.h"
#include "DrawCommand.h"
#include "DrawListSubmit.h"
#include "MeshDrawItem.h"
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
#include "AtomicMailbox.h"
#include "ZeroAllocTripleBuffer.h"
#include "ZeroAllocStateHistory.h"
#include "SnapshotInterpolation.h"

namespace {

    namespace Assets = GLibpp::Assets;
    namespace Core = GLibpp::Core;
    namespace Geometry = GLibpp::Geometry;
    namespace Platform = GLibpp::Platform;
    namespace Render = GLibpp::Render;

    // backend je dan pri prekladu (bod 7)
    using Device = Render::DeviceDIB;

    // =======================================================================
    // 1) KRYCHLE - to, co je na teto aplikaci jejiho
    // =======================================================================

    // Stav sveta: jedine, co se v case meni, je natoceni krychle.
    // Kopiruje se pri kazdem publikovani i interpolaci, proto zadna halda.
    struct CubeState {
        Quaternion orientation;

        // Stav mezi dvema kroky logiky. Skryty friend nalezeny pres ADL -
        // konvence interpolace enginu (viz Vec4.h).
        friend CubeState Slerp(const CubeState& a, const CubeState& b, float t)
        {
            CubeState r;
            r.orientation = Slerp(a.orientation, b.orientation, t);
            return r;
        }
    };

    // Handly na to, co se kresli. Vzniknou pred startem render vlakna a pak
    // se uz nemeni, takze je render vlakno smi cist bez synchronizace a
    // nemusi cestovat ve stavu (demo je ve stavu nosi, protoze Renderer
    // jinou cestu nenabizi).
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

    // Kapacita draw listu: snimek krychle ma 9 prikazu.
    constexpr size_t kDrawListCapacity = 16;
    using CubeDrawList = Render::DrawList<Device, kDrawListCapacity>;

    // Jeden snimek: stav -> seznam prikazu. Vola se na render vlakne.
    void buildDrawList(CubeDrawList& list, const CubeState& state, const CubeAssets& assets,
                       Device::TargetHandle framebuffer, Device::TargetHandle depthbuffer,
                       const Render::Viewport& viewport)
    {
        // kamera stoji, takze neni soucasti stavu
        const Geometry::Camera camera(
            Vec4(0.0f, 1.8f, 6.0f, 1.0f),   // odkud
            Vec4(0.0f, 0.0f, 0.0f, 1.0f),   // kam
            Vec4(0.0f, 1.0f, 0.0f, 0.0f),   // nahoru
            GLibpp::Math::deg2rad(45.0f), 0.1f, 50.0f);

        list.setFramebuffer(framebuffer);
        list.setDepthbuffer(depthbuffer);
        list.setView(camera.calculateViewMatrix());
        list.setProjection(Mtx4::Perspective(camera.fovRad, viewport.computeAspectRatio(), camera.nearZ, camera.farZ));
        list.setViewport(viewport);
        list.clear(Render::Color(24, 28, 40));

        const Mtx4 world = state.orientation.toMatrix();

        list.setShader(Render::FragmentShaderId::Lambert);
        list.drawMesh(world, assets.cube);

        // osy vlastniho prostoru krychle, o kus delsi nez pul hrany, aby
        // vycnivaly ze sten; cary hloubku neresi, kresli se pres krychli
        list.drawAxis(Mtx4(world).scale(1.6f));
    }

    // =======================================================================
    // 2) VYKRESLOVACI SMYCKA - opsano z Renderer<Device> (bod 1)
    // =======================================================================

    // Stav publikovany logikou: stav sveta a cas kroku, ve kterem vznikl
    // (bod 3). Cas je logicky cas kroku od spolecneho pocatku hodin.
    struct LogicState {
        double tickTime = 0.0;
        CubeState cube;
    };

    // Kopiruje se pri kazdem publikovani a v historii - nesmi vlastnit nic
    // na halde (assety patri do uloziste, stav nese nejvys handly).
    static_assert(std::is_trivially_copyable_v<LogicState>);

    // jediny sdileny stav mezi vlakny: logika zapisuje, vykreslovani cte
    using LogicStateBuffer = Core::ZeroAllocTripleBuffer<LogicState>;

    // Pozadavek na zmenu velikosti z vlakna okna. Oba rozmery cestuji jednim
    // atomikem; nula znamena prazdnou schranku (minimalizovane okno).
    struct ResizeRequest {
        uint32_t width = 0;
        uint32_t height = 0;
    };

    class RenderLoop {

        // o kolik kroku logiky se obraz drzi za simulaci, aby mel vzdy dva
        // stavy, mezi kterymi interpoluje; hloubka historie z toho plyne
        static constexpr double kInterpDelayTicks = 2.0;
        static constexpr size_t kInterpHistoryDepth = 3;

        using History = Core::ZeroAllocStateHistory<LogicState, kInterpHistoryDepth>;

        Device device;
        Render::Viewport viewport;
        Core::AtomicMailbox<ResizeRequest> resizeRequest;

        CubeDrawList drawList;
        // pracovni pole pro slucovani kresleni do davek; nepovinne (bod 8)
        Render::MeshDrawItem batchArena[kDrawListCapacity];

        Assets::ResourceManager& resources;
        const CubeAssets assets;
        LogicStateBuffer& logicStates;

        Device::TargetHandle framebuffer;
        Device::TargetHandle depthbuffer;

        double logicHz;
        Core::RunState running;

    public:

        // Vola se na hlavnim vlakne, okno uz musi byt postavene.
        RenderLoop(Platform::WindowWin32& window, Assets::ResourceManager& resources,
                   const CubeAssets& assets, LogicStateBuffer& logicStates, double logicHz)
            : device(window)
            , viewport{ 0, 0, window.getClientWidth(), window.getClientHeight() }
            , resources(resources)
            , assets(assets)
            , logicStates(logicStates)
            , logicHz(logicHz)
        {
            framebuffer = device.targetCreate(Render::RenderTargetDescriptor::FramebufferRGBA32bit(viewport.width, viewport.height));
            depthbuffer = device.targetCreate(Render::RenderTargetDescriptor::Depthbuffer32F(viewport.width, viewport.height));
        }

        // Telo render vlakna; vrati se po stop().
        void run()
        {
            // od ted je registrace assetu zakazana, na data saha jen toto vlakno
            resources.freeze();

            // nahrani assetu do zarizeni
            resources.meshForEach([&](Assets::MeshHandle h, const Geometry::Mesh& m) { device.meshRegister(h, m); });
            resources.textureForEach([&](Assets::TextureHandle h, const Assets::TextureData& t) { device.textureRegister(h, t); });

            Core::TimeManager clock(logicHz, true);     // spolecny pocatek s hodinami logiky
            Core::TimeManager everySecond(1.0);
            Core::TimeManager fallbackPacing(logicHz);  // jen kdyz selze DwmFlush

            History history;
            LogicState shown;
            uint32_t frameIndex = 0;

            running.start();

            while (running.isRunning())
            {
                if (ResizeRequest rq; resizeRequest.consume(rq))
                {
                    resize(rq.width, rq.height);
                }

                // nejnovejsi neprecteny stav z logiky do historie
                if (logicStates.update_reader())
                {
                    history.advance_and_load_current(logicStates.get_read_buffer());
                }

                clock.tickAndFlush();

                // obraz ukazuje okamzik o kInterpDelayTicks kroku zpet
                const double visualTime = clock.sinceStart() - clock.getFixedDelta() * kInterpDelayTicks;

                if (history.size() > 0)
                {
                    const Core::SnapshotPair pick = Core::selectSnapshotPair(
                        history,
                        [](const LogicState& s) { return s.tickTime; },
                        visualTime);

                    const LogicState& older = history.get(pick.olderAge);
                    const LogicState& newer = history.get(pick.newerAge);

                    // jediny stav v historii se pouzije primo
                    shown.cube = (pick.olderAge == pick.newerAge)
                        ? newer.cube
                        : Slerp(older.cube, newer.cube, static_cast<float>(pick.alpha));
                }

                auto ctx = device.createContext();
                ctx.frameIndex = ++frameIndex;

                drawList.reset();
                buildDrawList(drawList, shown.cube, assets, framebuffer, depthbuffer, viewport);
                Render::submitDrawList(device, ctx, drawList.begin(), drawList.end(),
                                       resources, batchArena, std::size(batchArena));

                device.present(framebuffer);

                // titulek zacina jmenem backendu, stejne jako u dema (bod 5)
                everySecond.tickAndDispatchAction([&](double) {
                    device.getWindow().postMessageSetTitle(std::format(
                        "[{}] Krychle ||| FPS: {:.0f} ||| 1% Low: {:.0f} ||| Frame: {}",
                        Device::kBackendName, clock.getFps(), clock.getLow1Percent(), frameIndex));
                });

                // cekani na dalsi kompozici obrazovky; kdyz kompozitor neni
                // k dispozici, drzi se frekvence logiky
                if (FAILED(DwmFlush()))
                {
                    fallbackPacing.tick();
                    fallbackPacing.waitUntilNextStep();
                    fallbackPacing.dispatchAction([](double) {});
                }
            }
        }

        // Z libovolneho vlakna.
        void stop()
        {
            running.stop();
        }

        // Z vlakna okna; velikost se zmeni na zacatku dalsiho snimku.
        void requestResize(uint32_t width, uint32_t height)
        {
            resizeRequest.set({ width, height });
        }

    private:

        // jen z render vlakna
        void resize(uint32_t width, uint32_t height)
        {
            if (width == 0 || height == 0) return;

            framebuffer = device.targetResize(framebuffer, width, height);
            depthbuffer = device.targetResize(depthbuffer, width, height);
            viewport.resize(width, height);
        }
    };

    // =======================================================================
    // 3) HOSTITEL - opsano z App (body 2 a 4)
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
        constexpr double kLogicHz = 60.0;

        // Poradi deklaraci je poradi vlastnictvi: zarizeni drzi odkaz na okno
        // a vykreslovani odkaz na assety, takze musi zaniknout pred nimi.
        Platform::WindowWin32 window(800, 600, false);
        if (!window.build(smallestMonitor(window)))
        {
            throw std::runtime_error("Okno se nepodarilo vytvorit");
        }
        window.setTitle(std::string("Krychle"));

        Assets::ResourceManager resources;
        const CubeAssets assets = registerAssets(resources);

        LogicStateBuffer logicStates;
        RenderLoop render(window, resources, assets, logicStates, kLogicHz);

        // Smycka hlavniho vlakna a vykreslovani maji kazda svuj stav behu;
        // hlavni vlakno zastavuje vykreslovani, nikdy naopak.
        Core::RunState running;

        window.setOnCloseCallback([&]() { running.stop(); });

        window.setKeyCallback([&](Core::KeyMap key, bool pressed) {
            if (key == Core::KeyMap::KEY_ESC && pressed) running.stop();
        });

        window.setOnResizeCallback([&](uint32_t width, uint32_t height) {
            render.requestResize(width, height);
        });

        Core::TimeManager clock(kLogicHz, true); // spolecny pocatek s hodinami vykreslovani

        LogicState state;

        auto publish = [&](double tickTime) {
            LogicState& out = logicStates.get_write_buffer();
            out = state;
            out.tickTime = tickTime;
            logicStates.publish();
        };

        // prvni stav musi byt venku driv, nez render vlakno zacne cist
        publish(0.0);

        running.start();

        setCurrentThreadPriority(THREAD_PRIORITY_HIGHEST);

        std::thread renderThread([&]() {
            setCurrentThreadPriority(THREAD_PRIORITY_ABOVE_NORMAL);
            render.run();
        });

        while (running.isRunning())
        {
            window.pollEvents();

            // pevny krok: probehne tolikrat, kolik kroku od minula ubehlo;
            // tickTime je logicky cas kroku, ne okamzik vypoctu
            clock.tickAndDispatchAction([&](double dt, double tickTime) {
                update(state.cube, static_cast<float>(dt));
                publish(tickTime);
            });

            clock.waitUntilNextStep();
        }

        render.stop();
        renderThread.join();
    }
    catch (const std::exception& error)
    {
        std::cout << error.what() << std::endl;
        return 1;
    }

    return 0;
}
