#pragma once

#include "RenderTargetDescriptor.h"
#include "Screenshot.h"
#include "SplitView.h"
#include "Viewport.h"
#include "Color.h"
#include "DrawCommand.h"
#include "DrawListSource.h"
#include "DrawListSubmit.h"
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <utility>
#include "DrawingState.h"
#include "ConsolePanel.h"
#include "FpsCounter.h"

#include "ResourceManager.h"
#include "Log.h"
#include "LogicSnapshot.h"
#include "ZeroAllocStateHistory.h"
#include "SnapshotInterpolation.h"

namespace GLibpp::Render
{

    // Co krok snimku zjistil. Sam nic nevypisuje ani nepocita - diagnostiku
    // z toho dela ten, kdo krok vola (smycka v Rendereru).
    struct FrameStepInfo
    {
        // poradi kroku od vytvoreni FramePipeline; prvni krok ma 1
        uint32_t frameIndex = 0;

        // Neorezana alfa interpolace (Render::SnapshotPair::alphaRaw): > 1
        // znamena, ze dalsi stav od logiky neprisel vcas a snimek se opakuje,
        // < 0, ze vizualni cas lezi pred nejstarsim stavem v historii.
        // Dokud od logiky nic neprislo (kresli se vychozi stav hry) a s
        // jedinym stavem je 1.
        double alphaRaw = 1.0;

        // kolik commandu hra dala do tohoto snimku, i s temi, co se nevesly
        size_t drawCommands = 0;
    };

    // Jeden snimek jako krok: prijme od logiky novy stav, vybere a slozi stav
    // pro zadany cas, necha hru postavit draw list a prehraje ho do backendu.
    // Vysledkem je obraz v barevnem targetu (frameInfo().framebuffer).
    //
    // Krok nema vlastni hodiny, na nic neceka a nesaha na okno: cas dostava
    // parametrem a obraz na obrazovku posila az volajici
    // (Renderer pres FramePresenter).
    // Proto jde volat i z testu bez okna a s vymyslenym casem. Hodiny, cekani
    // na obrazovku, titulek okna a vypisy patri smycce (Renderer::runLoop).
    //
    // Vlakna: cely objekt patri vlaknu vykreslovani - konstruktor (vytvari
    // targety v backendu), uploadResources, resize, step i frameInfo. Za behu
    // ho tak vytvari Renderer na render vlakne; v testu je vsechno na jednom.
    // Backend, uloziste assetu, hra i buffer stavu musi FramePipeline prezit.
    template <typename Backend, typename Game>
        requires DrawListSource<Game>
    class FramePipeline
    {

    public:

        using State = typename Game::State;
        using Snapshot = Render::LogicSnapshot<State>;
        using SnapshotBuffer = Render::LogicSnapshotBuffer<State>;

    private:

        // target ma pamet a presne tenhle rozmer
        bool hasSize(TargetHandle h, uint32_t width, uint32_t height)
        {
            const auto& t = backend.targetGet(h);
            return t.isUsable() && t.descriptor.width == width && t.descriptor.height == height;
        }

        using LogicStateHistory = Core::ZeroAllocStateHistory<std::unique_ptr<Snapshot>, InterpolationDelay::kMostStates>;

        Backend& backend;

        // kanonicke uloziste assetu - vlastni ho hostitel, plni hra; tady se z nej cte
        // a uploadResources ho zmrazi
        Assets::ResourceManager& resources;

        // hra: stavi draw list kazdeho snimku; po startu vykreslovani se nemeni
        const Game& game;

        SnapshotBuffer& logicStates;

        // delka jednoho kroku logiky v sekundach
        double fixedDelta;

        // o kolik sekund je obraz pozadu za simulaci (InterpolationDelay)
        double visualDelay;

        // targety okna vlastni FramePipeline - jsou to stavy vykreslovani, ne assety
        TargetHandle framebufferHandle;
        TargetHandle depthbufferHandle;
        Viewport viewport;
        BackendFeatures visibleFeatures;   // po vzniku se nemeni

        // poslednich par stavu od logiky (nejnovejsi ma stari 0); snimky se s
        // bufferem logiky jen vymenuji, nic se nekopiruje
        LogicStateHistory history;

        // slozeny stav, ktery se kresli; dokud od logiky nic neprislo, vychozi
        // stav hry (rostouci stav se sklada primo ve snimku, SnapshotWorkspace)
        State stateInterpolated{};

        uint32_t frameIndex = 0;

        // uploadResources uz probehlo (hlida poradi volani)
        bool uploaded = false;

        // preteceni draw listu uz bylo nahlaseno (hlasi se jen prvni)
        bool overflowReported = false;
        // co si prehrani drzi mezi snimky: chyby hry, ktere uz nahlasilo
        // (jednou za beh), a nepovedene zmeny rozmeru obrazu zachyceni
        SubmitState submitState;
        bool splitViewReported = false;
        DepthRange depthRange;   // projekce posledniho snimku; plni se jen na zadost (step)

        // Draw list (plni ho hra v buildDrawList) a arena davek. Kapacitu
        // urcuje hra jednou pri startu; za behu se nealokuje. U rostouciho
        // stavu slouzi, jen dokud od logiky nic neprislo - pak ma kazdy snimek
        // vlastni, kterou pripravila logika.
        std::unique_ptr<DrawStorage> startStorage;

        // Obdelniky 2D kresleni; spolecne vsem draw listum, protoze se plni a
        // prehraji v jednom kroku.
        OverlayBuffer overlay;
        bool overlayReported = false;   // nevesly se; hlasi se jednou

        size_t largestFrame = 0;   // nejvic commandu, ktere hra dala do jednoho snimku

        std::unique_ptr<ConsolePanel> console;   // nullptr = bez konzole
        std::unique_ptr<FpsCounter> fpsCounter;   // nullptr = neni cim psat
        double shownFps = 0.0;                   // 0 = pocitadlo se nekresli

        static OverlayBuffer createOverlayAtStart(uint32_t quads)
        {
            try
            {
                return OverlayBuffer(quads);
            }
            catch (const std::bad_alloc&)
            {
                throw std::runtime_error("vykreslovani: pamet na " + std::to_string(quads)
                                         + " obdelniku 2D se nepodarilo alokovat (RenderSettings::overlayQuads)");
            }
        }

        // Co backend umi a zaroven to ma nastaveni zapnute.
        BackendFeatures findVisibleFeatures(uint32_t overlayQuads)
        {
            BackendFeatures visible = Backend::kFeatures;
            visible.shadows = visible.shadows && submitState.shadowMap != TARGET_INVALID;
            visible.pointLights = visible.pointLights && submitState.pointLights > 0;
            visible.pointShadows = visible.pointShadows && submitState.pointShadowMap != TARGET_INVALID;
            visible.overlay = visible.overlay && overlayQuads > 0;
            // karta muze vzorku dat min, nez se chtelo
            visible.multisampling = visible.multisampling && backend.targetGet(framebufferHandle).descriptor.samples > 1;
            return visible;
        }

        bool splitViewWorks() noexcept
        {
            if (!backend.depthPanels())
            {
                if (!std::exchange(splitViewReported, true))
                {
                    Core::Log::warning("rozdeleny pohled: backend %s ho neumi", Backend::kBackendName);
                }
                return false;
            }
            return SplitView::possible(viewport.width, viewport.height);
        }

        void drawPanels(SplitView& split) noexcept
        {
            split.depth.range = depthRange;
            backend.drawDepthPanel(framebufferHandle, depthbufferHandle, split.depth);
            drawMapPanel(split.shadows, submitState.shadowMap, submitState.shadowMapDrawn);
            if (split.pointShadows.area.height > 0)
            {
                const float range = submitState.pointShadowRange;
                split.pointShadows.range = PointShadowFace::depthRange(range, submitState.pointShadowNear);
                drawMapPanel(split.pointShadows, submitState.pointShadowMap, range > 0.0f);
            }
        }

        // bez mapy v tomto snimku cerna plocha
        void drawMapPanel(DepthPanel& panel, TargetHandle map, bool drawn) noexcept
        {
            if (drawn)
            {
                backend.drawDepthPanel(framebufferHandle, map, panel);
                return;
            }
            panel.shadowMap = false;
            panel.image = panel.source = {};
            backend.drawDepthPanel(framebufferHandle, depthbufferHandle, panel);
        }

    public:

        // Vytvori barevny a hloubkovy target o rozmeru width x height. Kdyz
        // target vzniknout nemuze (nulovy rozmer, dosla pamet), vyhodi vyjimku - je to selhani pri startu.
        // samples = vzorku na pixel (RenderTargetDescriptor::samples).
        // shadowMapSize = strana mapy stinu (DrawList::castShadows), 0 = bez stinu;
        // backend, ktery stiny neumi, ji nevytvori. pointLights,
        // pointShadowLights, pointShadowTile, softShadowSamples, interpolationDelay a overlayQuads viz RenderSettings.
        // logicHz je frekvence kroku logiky; casy stavu (LogicSnapshot::tickTime)
        // a cas predavany do step() musi mit spolecny pocatek.
        // drawCommands = kapacita draw listu hry, ktera nema drawListCapacity.
        // Jednou se tu zepta hry na kapacitu draw listu (drawListCapacity)
        // a alokuje draw list, arenu davek a historii stavu; pozdeji uz
        // nealokuje nic.
        // Kdyz se alokace nepovede, vyhodi std::runtime_error s popisem
        // (selhani prostredi pri startu, viz CLAUDE.md).
        FramePipeline(Backend& backend, Assets::ResourceManager& resources, const Game& game,
                      SnapshotBuffer& logicStates, double logicHz, uint32_t width, uint32_t height, uint32_t samples = 1,
                      uint32_t shadowMapSize = 0, uint32_t pointLights = 0, uint32_t pointShadowLights = 0, uint32_t pointShadowTile = 512,
                      uint32_t softShadowSamples = 18, double interpolationDelay = InterpolationDelay::kDefault,
                      uint32_t overlayQuads = 4096, size_t drawCommands = DrawList::kDefaultCapacity)
            : backend(backend)
            , resources(resources)
            , game(game)
            , logicStates(logicStates)
            , fixedDelta(1.0 / logicHz)
            , visualDelay(fixedDelta * InterpolationDelay::usable(interpolationDelay))
            , viewport{ 0, 0, width, height }
            , history(typename LogicStateHistory::FilledBy{}, &createSnapshotAtStart<State>,
                      InterpolationDelay::statesNeeded(InterpolationDelay::usable(interpolationDelay)))
            , startStorage(DrawStorage::createAtStart(drawListCapacityOf(game, stateInterpolated, drawCommands)))
            , overlay(createOverlayAtStart(overlayQuads))
        {
            assert(startStorage->list.capacity() > 0
                   && "kapacita draw listu (drawListCapacity, drawCommands) musi byt aspon 1");

            RenderTargetDescriptor color = RenderTargetDescriptor::FramebufferRGBA32bit(width, height);
            RenderTargetDescriptor depth = RenderTargetDescriptor::Depthbuffer32F(width, height);
            color.samples = depth.samples = samples;
            framebufferHandle = backend.targetCreate(color);
            depthbufferHandle = backend.targetCreate(depth);
            submitState.softShadowSamples = softShadowSampleCount(softShadowSamples);
            if (shadowMapSize > 0)
            {
                submitState.shadowMap = backend.shadowMapCreate(shadowMapSize, shadowMapSize);
                submitState.shadowMapSize = shadowMapSize;
            }
            if (pointLights > 0)
            {
                submitState.pointLights = std::min(pointLights, PointLights::kMax);
                backend.pointLightsReserve(submitState.pointLights);
            }
            if (pointLights > 0 && pointShadowLights > 0 && pointShadowTile >= PointLights::kMinTileSize)
            {
                submitState.pointShadowLights = std::min(pointShadowLights, submitState.pointLights);
                submitState.pointShadowTile = pointShadowTile;
                const PointLights::Grid grid = PointLights::gridFor(submitState.pointShadowLights, pointShadowTile);
                const uint64_t width64 = uint64_t(grid.tilesPerRow) * pointShadowTile, height64 = uint64_t(grid.rows) * pointShadowTile;
                if (std::max(width64, height64) > PointLights::kMaxMapSize)
                {
                    throw std::runtime_error("stiny " + std::to_string(submitState.pointShadowLights) + " bodovych svetel se stenou " + std::to_string(pointShadowTile)
                                             + " texelu se nevejdou do jedne mapy (nejvys " + std::to_string(PointLights::kMaxMapSize) + " x " + std::to_string(PointLights::kMaxMapSize) + ")");
                }
                submitState.pointShadowMap = backend.shadowMapCreate(uint32_t(width64), uint32_t(height64));
            }
            visibleFeatures = findVisibleFeatures(overlayQuads);
        }

        // drzi odkazy a velka pole - kopie nedava smysl
        FramePipeline(const FramePipeline&) = delete;
        FramePipeline& operator=(const FramePipeline&) = delete;

        // Zmrazi uloziste assetu (dalsi registrace uz neni dovolena) a nahraje
        // vsechny meshe, vertex shadery materialu a textury do backendu. Vola se prave jednou, pred
        // prvnim step(), na vlakne vykreslovani (u GL backendu tu bude aktivni
        // context); backend si z kanonickych dat postavi vlastni residency.
        // Druhe volani by assety nahralo podruhe - v Debug assert.
        // Pripravi i pamet na nejvetsi davku ze statickych sad; kdyz na ni
        // nestaci pamet, vyhodi std::runtime_error.
        // Kdyz backend asset nahrat nemuze, vyhodi vyjimku (selhani pri startu).
        void uploadResources()
        {
            assert(!uploaded && "uploadResources se vola prave jednou");
            uploaded = true;

            resources.freeze();
            resources.meshForEach([&](Assets::MeshHandle h, const Geometry::MeshData& m)
            {
                if (resources.meshIsStreamed(h))
                {
                    backend.meshReserve(h);
                    return;
                }
                backend.meshRegister(h, m);
            });
            resources.materialForEach([&](const Assets::Material& m) { backend.vertexShaderRegister(*m.vertexShader); });
            resources.textureForEach([&](Assets::TextureHandle h, const Assets::TextureData& t) { backend.textureRegister(h, t); });
            resources.textureStreamedForEach([&](Assets::TextureHandle h) { backend.textureReserve(h); });
            backend.uploadFinish();

            // nejvetsi davka ze statickych sad (DrawList::drawStatic) - at se za behu nealokuje
            try
            {
                submitState.reserveStaticArena(resources.staticSetLargestRun());
            }
            catch (const std::bad_alloc&)
            {
                throw std::runtime_error("vykreslovani: na davky statickych sad (" + std::to_string(resources.staticSetLargestRun())
                                         + " objektu) nestaci pamet");
            }
        }

        // Od pristiho snimku kresli pres obraz konzoli; vola se pri startu.
        // Co source ukazuje, musi FramePipeline prezit.
        void showConsole(const ConsoleSource& source)
        {
            console = std::make_unique<ConsolePanel>(source);
        }

        // Pripravi pocitadlo snimku (setShownFps); pismo musi krok prezit.
        void enableFpsCounter(const Assets::Font& font)
        {
            fpsCounter = std::make_unique<FpsCounter>(font);
        }

        // Jake cislo pocitadlo od pristiho kroku ukazuje; 0 = zadne. Pod otevrenou
        // konzoli se nekresli, psalo by pres ni.
        void setShownFps(double fps) noexcept
        {
            shownFps = fps;
        }

        // Zmenilo by resize neco? Ne pro nulovy rozmer a pro rozmer, ktery uz
        // oba targety maji (obnoveni minimalizovaneho okna).
        bool needsResize(uint32_t width, uint32_t height)
        {
            return width != 0 && height != 0
                && !(hasSize(framebufferHandle, width, height) && hasSize(depthbufferHandle, width, height));
        }

        // Zmeni rozmer obou targetu i viewportu; handly zustavaji stejne.
        // Vrati true, kdyz maji oba targety novy rozmer.
        // Kdyz ho oba uz maji (needsResize), targety se nestavi znovu - nic
        // se nealokuje. Target, kteremu chybi pamet, se postavi vzdy.
        // Nulovy rozmer (minimalizovane okno) se ignoruje a vrati false.
        // Kdyz backend nektery target zmenit nedokaze (selhani nahlasi sam),
        // zustane ten target s puvodnim rozmerem a handly se nemeni. Povedeny
        // target se pak vrati na rozmer nepovedeneho: backend hloubku
        // nesouhlasneho rozmeru nepripoji, takze by se kreslilo bez depth
        // testu. Oba targety i viewport tak zustanou ve stare velikosti a
        // znovu se to zkusi az pri dalsi zmene velikosti okna. Kdyby selhalo
        // i to vraceni, viewport se zmensi na cast spolecnou obema targetum
        // (kresli se pak bez hloubky, dokud se velikost znovu nezmeni).
        bool resize(uint32_t width, uint32_t height)
        {
            if (width == 0 || height == 0)
            {
                return false;
            }
            if (!needsResize(width, height))
            {
                return true;
            }

            const bool colorOk = backend.targetResize(framebufferHandle, width, height) != TARGET_INVALID;
            const bool depthOk = backend.targetResize(depthbufferHandle, width, height) != TARGET_INVALID;
            if (colorOk && depthOk)
            {
                viewport.resize(width, height);
                return true;
            }

            if (colorOk != depthOk)
            {
                // rozmer bokem - zmena rozmeru meni popis targetu, nebo cely objekt
                const auto& failed = backend.targetGet(colorOk ? depthbufferHandle : framebufferHandle).descriptor;
                const uint32_t oldWidth = failed.width;
                const uint32_t oldHeight = failed.height;
                backend.targetResize(colorOk ? framebufferHandle : depthbufferHandle, oldWidth, oldHeight);
            }

            const auto& color = backend.targetGet(framebufferHandle).descriptor;
            const auto& depth = backend.targetGet(depthbufferHandle).descriptor;
            viewport.resize(color.width < depth.width ? color.width : depth.width,
                            color.height < depth.height ? color.height : depth.height);
            return false;
        }

        // Kam se kresli a jak velky je obraz - totez, co dostava hra pri
        // stavbe snimku. Volajici podle toho posila obraz na obrazovku.
        FrameInfo frameInfo() const
        {
            return FrameInfo{
                .framebuffer = framebufferHandle,
                .depthbuffer = depthbufferHandle,
                .viewport = viewport,
                .pointLights = submitState.pointLights,
                .features = visibleFeatures,
            };
        }

        // Kolik commandu mel nejvetsi snimek od zacatku, i s temi, co se nevesly.
        size_t largestDrawList() const noexcept
        {
            return largestFrame;
        }

        // Jeden snimek pro okamzik now (sekundy od spolecneho pocatku hodin,
        // stejne jako LogicSnapshot::tickTime):
        //
        //  1. Kdyz logika od minuleho kroku publikovala, zaradi do historie
        //     jeji NEJNOVEJSI stav; publikace mezi tim se preskoci (tak
        //     funguje triple buffer). Bez noveho stavu se historie nemeni.
        //  2. Vizualni cas = now - interpolationDelay kroku logiky. Z historie
        //     vybere dva sousedni stavy kolem nej a slozi je pres Slerp nebo Lerp
        //     (Render::selectSnapshotPair, kontrakt je u ni): uvnitr okna
        //     historie stav odpovidajici vizualnimu casu, za nejnovejsim
        //     stavem presne nejnovejsi, pred nejstarsim presne nejstarsi.
        //     Michaji se jen stavy, ktere skutecne prisly; jediny stav se
        //     pouzije tak, jak je, a bez stavu se kresli vychozi stav hry.
        //     Rostouci stav (LogicSnapshot.h) se sklada pres SlerpInto primo v
        //     novejsim snimku a kresli se s draw listem, ktery ten snimek nese.
        //  3. Hra ze stavu postavi draw list (dostane prazdny seznam a
        //     frameInfo()) a ten se prehraje do backendu; na zacatku jsou
        //     navazane targety okna a jeho viewport. Commandy nad
        //     kapacitu (drawListCapacity hry) jsou chyba hry: v Debug
        //     assert, v Release se zahodi, prehraje se, co se veslo, a prvni
        //     takovy snimek se nahlasi (Core::Log).
        //
        // Na obrazovku nic neposila a neceka. Vraci, co zjistil.
        // Predpoklad: uploadResources uz probehlo (v Debug assert) - bez nej
        // backend assety nezna a kresleni se tise preskoci.
        // wantDepthRange: zapamatuje si, co potrebuje screenshot() po nem.
        // splitView: hra dostane jen levou cast obrazu a vpravo se nakresli
        // hloubka a mapy stinu (SplitView.h). Na maly obraz a na backend, ktery
        // to neumi (nahlasi se jednou), nema vliv.
        FrameStepInfo step(double now, bool wantDepthRange = false, bool splitView = false)
        {
            assert(uploaded && "step az po uploadResources");

            FrameStepInfo info;
            info.frameIndex = ++frameIndex;

            if (logicStates.update_reader())
            {
                // z triple bufferu posledni neprecteny stav; nejstarsi z
                // historie vypadne a vrati se logice k prepsani
                logicStates.takeInto(history.advance_and_get_current());
            }

            const double visualTime = now - visualDelay;

            const State* drawn = &stateInterpolated;
            DrawStorage* storage = startStorage.get();

            if (history.size() > 0)
            {
                const Render::SnapshotPair pick = Render::selectSnapshotPair(
                    history,
                    [](const std::unique_ptr<Snapshot>& s) { return s->tickTime; },
                    visualTime);

                info.alphaRaw = pick.alphaRaw;

                const Snapshot& older = *history.get(pick.olderAge);
                Snapshot& newer = *history.get(pick.newerAge);   // snimky v historii patri tomuhle vlaknu, smi do nich psat

                // interpolaci dodava typ stavu (skryty friend, ADL); jediny
                // stav v historii se kresli tak, jak je
                const bool single = pick.olderAge == pick.newerAge;
                if constexpr (isGrowingState<State>)
                {
                    if (single)
                    {
                        drawn = &newer.state;
                    }
                    else
                    {
                        interpolateStateInto(newer.work.blended, older.state, newer.state, static_cast<float>(pick.alpha));
                        drawn = &newer.work.blended;
                    }
                    // slozeny stav ma tolik objektu co novejsi z dvojice
                    storage = newer.work.draw.get();
                }
                else if (single)
                {
                    drawn = &newer.state;
                }
                else
                {
                    stateInterpolated = interpolateState(older.state, newer.state, static_cast<float>(pick.alpha));
                }
            }

            DrawList& drawList = storage->list;

            auto drawingState = backend.createDrawingState();
            drawingState.frameIndex = info.frameIndex;

            FrameInfo target = frameInfo();
            drawingState.framebufferHandle = target.framebuffer;
            drawingState.depthbufferHandle = target.depthbuffer;
            SplitView split;
            splitView = splitView && splitViewWorks();
            if (splitView) [[unlikely]]
            {
                Viewport pointMap{};
                if (submitState.pointShadowMap != TARGET_INVALID)
                {
                    const PointLights::Grid grid = PointLights::gridFor(submitState.pointShadowLights, submitState.pointShadowTile);
                    pointMap.width = grid.tilesPerRow * submitState.pointShadowTile;
                    pointMap.height = grid.rows * submitState.pointShadowTile;
                }
                split = SplitView::layout(viewport.width, viewport.height, submitState.shadowMapSize, pointMap);
                target.viewport = split.main;
            }
            drawingState.setViewport(target.viewport);

            drawList.useOverlay(&overlay);
            drawList.reset();
            game.buildDrawList(drawList, *drawn, target);
            info.drawCommands = drawList.size() + drawList.dropped();
            largestFrame = std::max(largestFrame, info.drawCommands);

            // hra emitovala vic, nez se vejde: v Debug uz to zastavil assert,
            // v Release se prehraje, co se veslo, a nahlasi se to jednou za beh
            if (drawList.dropped() > 0 && !overflowReported)
            {
                overflowReported = true;
                Core::Log::error("snimek %u: hra vytvorila vic commandu, nez se vejde do draw listu "
                                 "(kapacita %zu, zahozeno %zu) - zvys RenderSettings::drawCommands nebo drawListCapacity hry; "
                                 "dalsi preteceni se nehlasi",
                                 static_cast<unsigned>(info.frameIndex), drawList.capacity(), drawList.dropped());
            }

            if (overlay.dropped() > 0 && !std::exchange(overlayReported, true)) [[unlikely]]
            {
                Core::Log::warning("snimek %u: 2D kresleni ma vic obdelniku a znaku, nez se vejde (%zu, vynechano %zu) - "
                                   "zvys RenderSettings::overlayQuads; dalsi se nehlasi",
                                   static_cast<unsigned>(info.frameIndex), overlay.capacity(), overlay.dropped());
            }

            // prehrani vcetne slucovani souvislych useku DrawMesh do davek
            // (DrawListSubmit.h, kontrakt je u deklarace)
            submitState.shadowMapDrawn = false;
            submitState.pointShadowRange = 0.0f;
            if (wantDepthRange || splitView)
            {
                depthRange = depthRangeOf(drawList.begin(), drawList.end(), depthbufferHandle, true);
            }
            Render::submitDrawList(backend, drawingState, drawList.begin(), drawList.end(),
                                   resources, storage->arena.get(), drawList.capacity(), submitState);
            if (splitView) [[unlikely]]
            {
                drawPanels(split);
            }
            const bool consoleOpen = console && console->draw(backend, framebufferHandle, viewport, now);
            if (fpsCounter && shownFps > 0.0 && !consoleOpen)
            {
                fpsCounter->draw(backend, framebufferHandle, viewport, shownFps);
            }

            return info;
        }

        // Obraz, hloubka a mapa stinu posledniho kroku; aby mel i rozsah hloubky,
        // musi to byt step(now, true). Vola se po GuardedBackend::finishFrame (CUDA
        // teprve pristi snimek ukaze to, co se tu precte). Pomale (GuardedBackend::targetRead); co
        // precist nejde, zustane prazdne. Mapa stinu jen, kdyz se v tom kroku kreslila.
        Screenshot screenshot() noexcept
        {
            Screenshot shot;
            backend.targetRead(framebufferHandle, shot.color);
            backend.targetRead(depthbufferHandle, shot.depth);
            if (submitState.shadowMapDrawn)
            {
                backend.targetRead(submitState.shadowMap, shot.shadowMap);
            }
            shot.range = depthRange;
            return shot;
        }
    };

}
