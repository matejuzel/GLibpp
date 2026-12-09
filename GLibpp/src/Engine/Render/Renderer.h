#pragma once

#include "RenderTargetDescriptor.h"
#include "Viewport.h"
#include "Color.h"
#include "DrawCommand.h"
#include "DrawListSource.h"
#include "DrawListSubmit.h"
#include "WindowWin32.h"
#include <cstdint>
#include <cstring>
#include <format>
#include <iostream>
#include <windows.h>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")
#include <memory>
// Backend Common
#include "DeviceContext.h"
#include "DeviceBase.h"
#include "DeviceTargetBase.h"

#include "ResourceManager.h"
#include "LogicSnapshot.h"
#include "AtomicMailbox.h"
#include "StableRegistry.h"
#include "RunState.h"
#include "TimeManager.h"
#include "ZeroAllocStateHistory.h"
#include "SnapshotInterpolation.h"
#include <iterator>
#include <utility>

namespace GLibpp::Render {

    // pozadavek na resize z logickeho vlakna (WM_SIZE); do render vlakna
    // cestuje pres Core::AtomicMailbox - oba rozmery se prenaseji nedelitelne
    // jednim atomikem a novejsi pozadavek prepise starsi (posledni vyhrava).
    // Minimalizace (0x0) se pakuje na nulu = prazdna schranka; to nevadi,
    // resize(0,0) se stejne ignoruje.
    struct ResizeRequest {
        uint32_t width = 0;
        uint32_t height = 0;
    };

    // Nastaveni vykreslovaci smycky. Plni je aplikace (demo z configu) a
    // Renderer si drzi kopii - zadne citani configu za behu. Nastaveni
    // VZHLEDU sceny (barva pozadi, shadery) sem nepatri: ta zna jen hra a
    // pouzije je pri stavbe draw listu.
    struct RenderSettings {
        // vsync: false = render vlakno neceka na DwmFlush. Teprve bez stropu
        // panelu je videt skutecny vykon backendu (viz skill glib-detect-machine)
        bool vsync = true;

        // 1x/s vypis pocitadel clampu interpolacni alfy (zaseky logiky)
        bool interpClampLog = true;
    };

    // Vykreslovaci smycka nad zarizenim Device pro hru Game.
    //
    // O obsahu sceny nevi nic: stav sveta, jeho interpolaci, stavbu draw
    // listu i jeho kapacitu dodava typ Game (pozadavky viz DrawListSource).
    // Renderer k tomu pridava to, co je pro kazdou hru stejne: targety okna
    // a jejich zmenu velikosti, nahrani assetu do zarizeni, prijem stavu od
    // logiky a jejich interpolaci v case, prehrani draw listu, present a
    // cekani na obrazovku.
    //
    // Vlakna: konstruktor a resizeRequestSet/stop se volaji z vlakna, ktere
    // vlastni okno; runLoop je telo render vlakna.
    template <typename Device, typename Game>
        requires DrawListSource<Game, Device>
    class Renderer {

    private:

        using State = typename Game::State;
        using Snapshot = Core::LogicSnapshot<State>;
        using SnapshotBuffer = Core::LogicSnapshotBuffer<State>;

        // ---- ladeni snapshot interpolace ----
        // rezerva: o kolik logickych tiku se vizualni cas drzi za simulaci.
        // Vetsi hodnota = odolnost proti pozde prichozimu publishi (t > 1 ->
        // opakovany snimek = mikrozaskub); cena = (k - 1) x 16,7 ms latence navic.
        static constexpr double kInterpDelayTicks = 2.0;

        // hloubka okna historie stavu: (N - 1) tiku musi pokryt rezervu, aby vzdy
        // existoval par stavu obklopujici visualTime -> strop(rezervy) + 1.
        // Odvozuje se automaticky - pri zmene kInterpDelayTicks se prizpusobi.
        static constexpr size_t kInterpHistoryDepth =
            static_cast<size_t>(kInterpDelayTicks)
            + ((kInterpDelayTicks > static_cast<double>(static_cast<size_t>(kInterpDelayTicks))) ? 1u : 0u) // strop
            + 1u;
        static_assert(static_cast<double>(kInterpHistoryDepth - 1) >= kInterpDelayTicks,
            "okno historie musi pokryvat interpolacni rezervu");

        using LogicStateHistory = Core::ZeroAllocStateHistory<Snapshot, kInterpHistoryDepth>;

        // ---- draw command stream ----
        // kapacitu command listu urcuje hra (nejhorsi pripad jejiho snimku);
        // pri preteceni DrawList v release tise zahazuje
        static constexpr size_t kDrawListCapacity = Game::kDrawListCapacity;

        Device device;
        Viewport viewport;
        Core::AtomicMailbox<ResizeRequest> resizeRequest;

        // command list - plni ho hra (buildDrawList), prehrava submit faze (reuse, zadne alokace za behu)
        DrawList<Device, kDrawListCapacity> drawList;

        // arena davky: souvisly run DrawMesh commandu se rozbali do instanci
        // pro jedno volani backendu. Kapacita = kapacita command listu, takze
        // se kazdy run vejde cely (delsi by submitDrawList rozdelil do vice
        // davek). Clen Rendereru => zadna alokace za behu.
        MeshDrawItem batchArena[kDrawListCapacity];

        // kanonicke uloziste assetu - vlastni ho App, renderer je jen konzument/orchestrator
        Assets::ResourceManager& resources;

        // render targety vlastni Renderer - jsou to stavy render pipeline, ne assety
        typename Device::TargetHandle framebufferHandle;
        typename Device::TargetHandle depthbufferHandle;

        float logicHz;

        // nastaveni z configu (viz RenderSettings) - kopie, cte se jen odsud
        RenderSettings settings;

        // hra: stavi draw list kazdeho snimku; vlastni ji aplikace a po
        // startu render vlakna se nemeni
        const Game& game;

        SnapshotBuffer& logicStateBuffered;
        Core::RunState running;

    public:

        // Okno uz musi byt postavene; game, resources i logicStateBuffered
        // musi Renderer prezit.
        Renderer(Platform::WindowWin32& window, Assets::ResourceManager& resources, const Game& game,
                 SnapshotBuffer& logicStateBuffered, float logicHz,
                 const RenderSettings& settings = RenderSettings{})
            : device(window)
			, viewport{ 0, 0, window.getClientWidth(), window.getClientHeight() }
			, resources(resources)
            , logicHz(logicHz)
            , settings(settings)
            , game(game)
            , logicStateBuffered(logicStateBuffered)
        {
            auto width = window.getClientWidth();
            auto height = window.getClientHeight();
            framebufferHandle = device.targetCreate(RenderTargetDescriptor::FramebufferRGBA32bit(width, height));
            depthbufferHandle = device.targetCreate(RenderTargetDescriptor::Depthbuffer32F(width, height));

			resize(width, height);

            std::cout << "frame buffer: " << framebufferHandle << std::endl;
            std::cout << "depth buffer: " << depthbufferHandle << std::endl;
        }

        // Jeden snimek: stav -> draw list (stavi hra) -> zarizeni -> okno.
        // Snimek nedela zadnou spravu resourcu; device.meshUpdate zustava
        // jako schopnost backendu pro dynamicke meshe, jen ji dnes nikdo
        // nevola (dvirka: budouci UpdateMesh command).
        void renderFrame(const State& state, uint32_t frameIndex)
        {
            auto ctx = device.createContext();
            ctx.frameIndex = frameIndex;

            drawList.reset();
            game.buildDrawList(drawList, state, FrameInfo<Device>{ framebufferHandle, depthbufferHandle, viewport });
            submitDrawList(ctx);

            device.present(framebufferHandle);
        }

        void runLoop()
        {
            State stateInterpolated{};
            LogicStateHistory logicStateHistory;

            // diagnostika clampu interpolacni alfy (1 Hz vypis, jen kdyz k necemu doslo)
            uint32_t interpClampHi = 0; // t > 1: stav prisel pozde, snimek se opakuje
            uint32_t interpClampLo = 0; // t < 0: vizualni cas pred prev, hraje se prev

            Core::TimeManager timer(logicHz, true);
            Core::TimeManager timer1Hz(1.0); // pro výpočet FPS každou sekundu
			Core::TimeManager timerSyncV(logicHz); // fallback pacing, pouzije se jen kdyz selze DwmFlush()

			uint32_t frameIndex = 0;

            // od ted je registrace resources zakazana - na data saha uz jen render vlakno
            resources.freeze();

            // upload point - render vlakno (u GL backendu tady bude aktivni context);
            // backend si z kanonickych dat postavi vlastni residency (kopie, offsety, VBO, ...)
            resources.meshForEach([&](Assets::MeshHandle h, const Geometry::Mesh& m) { device.meshRegister(h, m); });
            resources.textureForEach([&](Assets::TextureHandle h, const Assets::TextureData& t) { device.textureRegister(h, t); });

            running.start();

            while (running.isRunning())
            {

                {
                    // budouci seam: resources.uploadQueueConsume() - SPSC fronta pro runtime tvorbu
                    // resources z logickeho vlakna (skutecne add() do registru probehne az tady, na render vlakne)
                    if (ResizeRequest rq; resizeRequest.consume(rq))
                    {
                        this->resize(rq.width, rq.height);
                    }
                }

                if (logicStateBuffered.update_reader())
                {
                    // z tripple bufferu (App -> Renderer) si vezmeme posledni neprecteny stav
                    // a zaradime ho do ringu historie (nejstarsi stav vypadne)
                    logicStateHistory.advance_and_load_current(logicStateBuffered.get_read_buffer());
                }

                timer.tickAndFlush();

                // 1. Vizualni cas = aktualni cas minus rezerva (viz kInterpDelayTicks)
                double visualTime = timer.sinceStart() - timer.getFixedDelta() * kInterpDelayTicks;

                // 2. Snapshot interpolace: dvojici stavu kolem visualTime a alfu vybere
                //    Core::selectSnapshotPair (cista funkce, kontrakt je u ni). Bere jen
                //    stavy, ktere do historie skutecne prisly - sloty s vychozi hodnotou
                //    se do interpolace nedostanou ani pri startu.
                if (logicStateHistory.size() > 0)
                {
                    const Core::SnapshotPair pick = Core::selectSnapshotPair(
                        logicStateHistory,
                        [](const Snapshot& s) { return s.tickTime; },
                        visualTime);

                    // logujeme jen skutecne zaseky logiky (chybejici stav > pul ticku);
                    // drobne pretece alfy se tise orizne - cout na render vlakne je drahy
                    if (pick.alphaRaw >= 1.5) std::cout << "Zaskub: t = " << pick.alphaRaw << std::endl;
                    if (pick.alphaRaw > 1.0) ++interpClampHi; else if (pick.alphaRaw < 0.0) ++interpClampLo;

                    const Snapshot& older = logicStateHistory.get(pick.olderAge);
                    const Snapshot& newer = logicStateHistory.get(pick.newerAge);

                    if (pick.olderAge == pick.newerAge)
                    {
                        // jediny stav v historii - neni co interpolovat
                        stateInterpolated = newer.state;
                    }
                    else
                    {
                        // interpolaci dodava typ stavu (skryty friend, ADL)
                        stateInterpolated = Slerp(
                            older.state,
                            newer.state,
                            static_cast<float>(pick.alpha)
                        );
                    }
                }
                // jinak jeste zadny stav neprisel: kresli se vychozi stav hry

                renderFrame(stateInterpolated, ++frameIndex);

                timer1Hz.tickAndDispatchAction([&](double dt) {
                    device.getWindow().postMessageSetTitle(Device::kBackendName, timer, frameIndex);
                    if (interpClampHi || interpClampLo) {
                        if (settings.interpClampLog) {
                            std::cout << "Interp clamp/s: t>1: " << interpClampHi << " | t<0: " << interpClampLo << std::endl;
                        }
                        interpClampHi = 0; interpClampLo = 0;
                    }
                });

                // Synchronizace s kompozitorem: DwmFlush() blokuje do dalsi kompozice (vblank),
                // takze snimky jdou na obrazovku v pravidelnem rytmu refresh rate monitoru.
                //
                // Vypnuti (config [timing] vsync = false) je merici rezim: bez stropu
                // panelu ukaze titulek skutecny vykon backendu. Pozor, pak se toci
                // naprazdno na 100 % jednoho jadra - neni to rezim pro bezne pouzivani.
                if (settings.vsync)
                {
                    if (FAILED(DwmFlush()))
                    {
                        // fallback kdyz DWM neni k dispozici: pevny pacing na logicHz
                        timerSyncV.tick();
                        timerSyncV.waitUntilNextStep();
                        timerSyncV.dispatchAction([](double dt) {});
                    }
                }
            }

        }

        void stop()
		{
			running.stop();
		}
  
        void resizeRequestSet(uint32_t width, uint32_t height)
        {
            resizeRequest.set({ width, height });
        }

    private:

        // submit faze: prehrani command listu do Device vcetne slucovani
        // souvislych useku DrawMesh do davek - Render::submitDrawList
        // (DrawListSubmit.h, kontrakt je u deklarace)
        void submitDrawList(typename Device::Context& ctx)
        {
            Render::submitDrawList(device, ctx, drawList.begin(), drawList.end(),
                                   resources, batchArena, std::size(batchArena));
        }

        // Metoda resize(w, h) nesmi byt volana z jineho threadu
        void resize(uint32_t width, uint32_t height)
        {
            if (width == 0 || height == 0) return;
            // pozn.: pri selhani targetResize se handle prepise na TARGET_INVALID a target je nenavratne
            // ztraceny (znamy footgun, oprava mimo scope teto zmeny)
            framebufferHandle = device.targetResize(framebufferHandle, width, height);
            depthbufferHandle = device.targetResize(depthbufferHandle, width, height);
            viewport.resize(width, height);
        }

    };

};
