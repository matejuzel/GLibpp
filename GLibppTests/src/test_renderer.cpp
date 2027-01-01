// Vykreslovaci smycka (Renderer::runLoop) a prezenter bez okna (backlog
// Present-2): Renderer o okne nevi, takze ho jde rozbehnout s prezenterem,
// ktery obrazy jen zapisuje.
//
// Backend v testu nekresli. Kazdy snimek dostane cislo a finishFrame vraci
// obraz s cislem PREDCHOZIHO snimku - stejne zpozdeni jako CUDA (Present-1),
// na kterem je videt, ze smycka pred zmenou rozmeru rozpracovany snimek ukaze.
//
// Co tento test NEHLIDA: skutecne okno a jestli DWM opravdu ceka na obrazovku.

#define NOMINMAX          // jinak makra min/max z windows.h rozbiji std::min/std::max
#include <windows.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "GuardedBackend.h"
#include "RenderTargetBase.h"
#include "BackendDefaults.h"
#include "GuardedBackendDIB.h"
#include "MeshFactory.h"
#include "Renderer.h"
#include "ResourceManager.h"
#include "PresentPacing.h"
#include "PresenterGDI.h"

#include "HeapOps.h"
#include "TestRunner.h"

using namespace GLibpp;
using GLibppTests::check;
using Render::PresentImage;
using Render::RenderTargetDescriptor;

namespace RendererTest
{

    // Prezenter bez obrazovky: cekat neumi (smycka v testech jede bez vsync).
    struct NoDisplay
    {
        double refreshHz() const noexcept
        {
            return 0.0;
        }

        bool waitForDisplay(uint32_t) const noexcept
        {
            return false;
        }
    };

    // co se delo, v poradi: "ukaz <cislo> <sirka>", "ukaz nic", "rozmer <sirka>"
    std::vector<std::string> events;

    class LateTarget : public Render::RenderTargetBase
    {
    public:
        explicit LateTarget(const RenderTargetDescriptor& d) : RenderTargetBase(d) {}
    };

    class LateBackend : public Render::BackendDefaults
    {
        Render::TargetRegistry<LateTarget> targets;
        uint32_t frames = 0;        // kolik snimku uz skoncilo
        uint32_t number[2] = {};    // "pixely" obrazu: cislo snimku
        PresentImage held;          // uzavreny, jeste nevydany snimek

    public:
        using Target = LateTarget;
        static constexpr const char* kBackendName = "LATE";
        static constexpr Render::BackendFeatures kFeatures{ .overlay = true };

        static inline std::vector<uint32_t> samples;   // o kolik vzorku si kdo rekl

        TargetHandle targetCreate(const RenderTargetDescriptor& d)
        {
            samples.push_back(d.samples);
            return targets.add(d);
        }

        TargetHandle targetResize(TargetHandle h, uint32_t width, uint32_t height)
        {
            RenderTargetDescriptor d = targets.get(h).descriptor;
            d.width = width;
            d.height = height;
            targets.reset(h, d);
            if (!Render::isDepthFormat(d.format))
            {
                events.push_back("rozmer " + std::to_string(width));
                held = {};   // obraz zanikl s targetem
            }
            return h;
        }

        Target& targetGet(TargetHandle h)
        {
            return targets.get(h);
        }

        bool targetIsValid(TargetHandle h) const noexcept
        {
            return targets.isValid(h);
        }

        static inline uint32_t quads = 0;          // kolik obdelniku 2D nakreslil

        void drawQuads(const Render::DrawingState&, const Render::OverlayQuad*, uint32_t count) noexcept
        {
            quads += count;
        }

        static inline uint32_t softSamples = 0;   // posledniho kresleni

        void drawMesh(const Render::DrawingState& s, Assets::MeshHandle, const Mtx4&, const Core::Color&, bool)
        {
            softSamples = s.softShadowSamples;
        }

        void drawMeshBatch(const Render::DrawingState& s, Assets::MeshHandle, const Render::MeshDrawItem*, uint32_t, bool)
        {
            softSamples = s.softShadowSamples;
        }
        void drawAxis(const Render::DrawingState&, const Mtx4&) {}
        void clear(const Render::DrawingState&) noexcept {}

        Render::DrawingState createDrawingState() noexcept
        {
            return Render::DrawingState{};
        }

        PresentImage finishFrame(TargetHandle h) noexcept
        {
            const PresentImage previous = held;
            ++frames;
            number[frames % 2] = frames;
            const RenderTargetDescriptor& d = targets.get(h).descriptor;
            held = { &number[frames % 2], d.width, d.height };
            return previous;
        }

        static inline std::vector<uint32_t> prepared;   // mapy stinu a mista na bodova svetla

        void pointLightsReserve(uint32_t capacity)
        {
            prepared.push_back(capacity);
        }

        TargetHandle shadowMapCreate(uint32_t width, uint32_t height)
        {
            prepared.push_back(width);
            prepared.push_back(height);
            return targets.add(RenderTargetDescriptor::ShadowMap32F(width, height));
        }

        static inline bool panels = true;

        bool depthPanels() const noexcept
        {
            return panels;
        }

        void drawDepthPanel(TargetHandle, TargetHandle depth, const Render::DepthPanel& panel) noexcept
        {
            const bool map = targets.get(depth).descriptor.usage == Render::TextureUsage::ShaderResource;
            events.push_back(std::string("panel ") + (map ? panel.range.farZ > 0.0f ? "svetla " + std::to_string(int(panel.range.farZ + 0.5f)) : std::string("stiny") : panel.image.width ? "hloubka " + std::to_string(int(panel.range.nearZ + 0.5f)) : "prazdny"));
        }

        bool targetRead(TargetHandle h, Render::TargetCopy& out)
        {
            const RenderTargetDescriptor& d = targets.get(h).descriptor;
            const bool depth = Render::isDepthFormat(d.format);
            events.push_back(!depth ? "cti barvu" : d.usage == Render::TextureUsage::ShaderResource ? "cti stiny" : "cti hloubku");
            out.width = out.height = 1;
            if (depth)
            {
                out.depth.assign(1, 0.5f);
            }
            else
            {
                out.color.assign(1, 0u);
            }
            return true;
        }

        PresentImage pendingFrame() noexcept
        {
            const PresentImage image = held;
            held = {};
            return image;
        }
    };
    using GuardedLateBackend = Render::GuardedBackend<LateBackend>;

    struct EmptyState
    {
        int value = 0;

        friend EmptyState Slerp(const EmptyState& a, const EmptyState&, float)
        {
            return a;
        }
    };

    struct EmptyGame
    {
        using State = EmptyState;

        size_t drawListCapacity() const
        {
            return 1;
        }

        void buildDrawList(Render::DrawList&, const EmptyState&, const Render::FrameInfo&) const {}
    };

    using Control = Render::RenderLoopControl<GuardedLateBackend>;

    // zapise, co ma ukazat; pri zadanem snimku pozada o zmenu rozmeru nebo o konec
    struct RecordingPresenter : NoDisplay
    {
        Control* control;
        uint32_t resizeAt = 0;   // po ukazani tohoto poctu obrazu (i prazdnych), 0 = nikdy
        uint32_t stopAt = 0;
        uint32_t shown = 0;

        RecordingPresenter(Control* control, uint32_t resizeAt, uint32_t stopAt) : control(control), resizeAt(resizeAt), stopAt(stopAt) {}

        void show(const PresentImage& image) noexcept
        {
            events.push_back(image.empty() ? "ukaz nic"
                : "ukaz " + std::to_string(*image.pixels) + " " + std::to_string(image.width));
            ++shown;
            if (shown == resizeAt)
            {
                control->links.resizeRequest.set({ 32, 16 });
            }
            if (shown == stopAt)
            {
                control->running.stop();
            }
        }
    };

    struct Rig
    {
        Render::RenderLinks links;
        Control control{ links };
        Assets::ResourceManager resources;
        EmptyGame game;
        Render::LogicSnapshotBuffer<EmptyState> states;
        Render::RenderSettings settings;
        Render::RunNames names;

        Rig()
        {
            events.clear();
            settings.vsync = false;
        }

        void run(uint32_t resizeAt, uint32_t stopAt)
        {
            Render::Renderer<GuardedLateBackend, EmptyGame, RecordingPresenter, Core::ThreadSleeper> renderer(
                RecordingPresenter{ &control, resizeAt, stopAt }, 64, 48, resources, game, states, 60.0f, settings, control, names);
            renderer.uploadResources();
            renderer.runLoop();
        }
    };

    // ---- 1) co a v jakem poradi se ukazuje ----
    void testOrder()
    {
        Rig rig;
        rig.run(3, 6);
        const std::vector<std::string> expected = {
            "ukaz nic",              // snimek 1 hotovy, k ukazani jeste nic
            "ukaz 1 64",
            "ukaz 2 64",             // tady prisel pozadavek na zmenu rozmeru
            "ukaz 3 64",             // rozpracovany snimek jeste ve stare velikosti...
            "rozmer 32",             // ...a teprve pak zmena
            "ukaz nic",
            "ukaz 4 32" };
        check(events == expected,
            "smycka: obrazy jdou po snimcich a rozpracovany se ukaze pred zmenou rozmeru");
    }

    void testAfterResize()
    {
        Rig rig;
        rig.run(1, 5);   // 1: nic, 2: rozpracovany 1, rozmer, 3: nic, 4 a 5: obrazy v novem rozmeru
        check(!events.empty() && events.back() == "ukaz 3 32", "smycka: po zmene rozmeru se kresli v novem");
        check(events.size() == 6, "smycka: kazdy snimek ukaze prave jeden obraz, zmena rozmeru jeden navic");
    }

    // vyhlazovani hran dojde z nastaveni az k obema targetum
    void testSamples()
    {
        Rig rig;
        rig.settings.samples = 8;
        LateBackend::samples.clear();
        rig.run(0, 1);
        check(LateBackend::samples == std::vector<uint32_t>{ 8, 8 }, "smycka: pocet vzorku na pixel z nastaveni dostane barva i hloubka");
    }

    // pozadavek na mereni smycka vybere a vysledek vrati pod stejnym cislem
    void testMeasuring()
    {
        Rig rig;
        rig.links.measureRequest.set({ .id = 7, .milliseconds = 0 });
        rig.run(0, 5);
        rig.links.measured.update_reader();
        const Core::FrameMeasurementResult result = rig.links.measured.get_read_buffer();
        check(result.id == 7 && result.frames >= 1 && result.fps > 0.0, "smycka: zmeri usek a preda vysledek pod stejnym cislem");
    }

    // ---- 2) konec ----
    void testStop()
    {
        Rig rig;
        rig.run(0, 1);
        check(events.size() == 1, "smycka: po stop() uz dalsi snimek nezacne");

        Rig stopped;
        stopped.control.running.stop();
        stopped.run(0, 1);
        check(events.empty(), "smycka: stop() pred zacatkem = ani jeden snimek");
    }

    // ---- 3) titulek (prijde az po sekunde behu) ----
    void testTitle()
    {
        Rig rig;
        rig.settings.fpsLimit = 100.0;
        rig.names.appName = "Zkouska";
        std::string title;
        rig.links.postTitle = [&](const char* text)
        {
            title = text;
            rig.control.running.stop();
        };
        rig.run(0, 400);   // pojistka: nejvys ~4 s
        check(title.starts_with("Zkouska \u00b7 [LATE] FPS: "), "smycka: titulek jde funkci postTitle a zacina jmenem aplikace a backendem");
    }

    std::string joined(const std::vector<std::string>& lines)
    {
        std::string all;
        for (const std::string& line : lines)
        {
            all += (all.empty() ? "" : ", ") + line;
        }
        return all;
    }

    // prvni snimek kresli i mapu stinu, dalsi ne
    struct ShadowOnceGame
    {
        using State = EmptyState;
        Assets::StaticSetHandle set;
        bool lamp = false;   // prvni snimek ma i bodove svetlo
        mutable int frames = 0;
        mutable uint32_t width = 0;   // co hra dostala v poslednim snimku

        size_t drawListCapacity() const
        {
            return 8;
        }

        void buildDrawList(Render::DrawList& out, const EmptyState&, const Render::FrameInfo& frame) const
        {
            width = frame.viewport.width;
            out.setDepthbuffer(frame.depthbuffer);
            out.setView(Mtx4::Identity());
            out.setProjection(Mtx4::Perspective(1.0f, 1.0f, 2.0f, 50.0f));
            out.setLight(Vec4(0.0f, 1.0f, 0.0f, 0.0f), 0.3f);
            if (++frames == 1)
            {
                out.castShadows(set, 20.0f);
                if (lamp)
                {
                    out.addPointLight({ .position = Vec4(0.0f, 1.0f, -5.0f, 1.0f), .range = 9.0f }, set);
                }
            }
            out.drawStatic(set);
        }
    };

    // Ulozeni snimku (Funkce-48): precte se dokonceny snimek pred ukazanim, jen
    // na zadost, i s rozsahem hloubky; mapa stinu jen z kroku, ktery ji kreslil.
    void testScreenshot()
    {
        Rig rig;
        rig.settings.shadowMapSize = 256;
        rig.settings.softShadowSamples = 30;
        Assets::MeshInstance quad;
        quad.mesh = rig.resources.meshRegister(Geometry::MeshFactory::CreateQuad(2.0f));
        quad.localTransform = Mtx4::Translation(0.0f, 0.0f, -5.0f);
        ShadowOnceGame game;
        game.set = rig.resources.staticSetRegister({ quad });
        std::vector<Render::DepthRange> ranges;
        uint32_t soft = 0;
        rig.links.screenshotRequest = true;
        rig.links.saveScreenshot = [&](Render::Screenshot&& shot)
        {
            ranges.push_back(shot.range);
            soft = std::max(soft, LateBackend::softSamples);
            rig.links.screenshotRequest = ranges.size() < 2;
        };
        Render::Renderer<GuardedLateBackend, ShadowOnceGame, RecordingPresenter, Core::ThreadSleeper> renderer(
            RecordingPresenter{ &rig.control, 0, 3 }, 64, 48, rig.resources, game, rig.states, 60.0f, rig.settings, rig.control);
        renderer.uploadResources();
        renderer.runLoop();
        const std::vector<std::string> expected = {
            "cti barvu", "cti hloubku", "cti stiny", "ukaz nic",
            "cti barvu", "cti hloubku", "ukaz 1 64",
            "ukaz 2 64" };
        check(events == expected, "smycka: snimek se cte jen na zadost, pred ukazanim, a mapa stinu jen kdyz se kreslila (" + joined(events) + ")");
        check(soft == 36, "smycka: pocet cteni mekkeho stinu jde z nastaveni a zaokrouhli se (" + std::to_string(soft) + ")");
        check(ranges.size() == 2 && ranges[0].valid() && std::fabs(ranges[0].nearZ - 2.0f) < 0.01f, "smycka: ulozeny snimek zna near a far");

        Rig nobody;
        nobody.links.screenshotRequest = true;
        nobody.run(0, 2);
        check(!nobody.links.screenshotRequest && events == std::vector<std::string>{ "ukaz nic", "ukaz 1 64" },
              "smycka: bez ukladani se zadost jen zahodi");
    }

    // Bodova svetla (Funkce-41): co chce nastaveni, to se pripravi pri startu;
    // vypnuta nestoji nic a stinicich neni vic nez svetel.
    void testPointLightSettings()
    {
        const auto prepared = [](uint32_t lights, uint32_t shadowed, uint32_t tile)
        {
            Rig rig;
            rig.settings.pointLights = lights;
            rig.settings.pointShadowLights = shadowed;
            rig.settings.pointShadowTile = tile;
            ShadowOnceGame game;
            LateBackend::prepared.clear();
            Render::Renderer<GuardedLateBackend, ShadowOnceGame, RecordingPresenter, Core::ThreadSleeper> renderer(
                RecordingPresenter{ &rig.control, 0, 1 }, 64, 48, rig.resources, game, rig.states, 60.0f, rig.settings, rig.control);
            return LateBackend::prepared;
        };
        using Sizes = std::vector<uint32_t>;
        check(prepared(20, 2, 128) == Sizes{ 20, 6 * 128, 2 * 128 } && prepared(6, 9, 128) == Sizes{ 6, 6 * 128, 6 * 128 }, "smycka: pocet svetel, stinicich a stena mapy jdou z nastaveni");
        check(prepared(0, 2, 128).empty() && prepared(5, 0, 128) == Sizes{ 5 } && prepared(5, 2, 0) == Sizes{ 5 } && prepared(100000, 0, 128) == Sizes{ 256 },
              "smycka: vypnuta svetla a stiny nic nepripravi, nesmyslny pocet se snizi");
        bool refused = false;
        try
        {
            prepared(256, 256, 512);
        }
        catch (const std::runtime_error&)
        {
            refused = true;
        }
        check(refused && prepared(1, 1, 2700) == Sizes{ 1, 16200, 2700 } && prepared(1, 1, 5000) == Sizes{ 1, 15000, 10000 } && prepared(3, 3, 3000) == Sizes{ 3, 15000, 12000 }, "smycka: mapa stinu vetsi, nez karta dovoli, je chyba pri startu");
    }

    // Rozdeleny pohled (Funkce-49): hra dostane uzsi obraz a po ni se nakresli
    // panely; bez mapy stinu ve snimku je jeji panel prazdny, backend bez
    // panelu kresli jako vzdy.
    void testSplitView()
    {
        uint32_t width[5] = {};
        std::vector<std::string> seen[5];
        for (int i = 0; i < 5; ++i)   // zapnuty, vypnuty, neumi, maly obraz, s mapou bodovych svetel
        {
            Rig rig;
            rig.settings.pointShadowLights = i == 4 ? 1 : 0;
            rig.settings.shadowMapSize = 256;
            Assets::MeshInstance quad;
            quad.mesh = rig.resources.meshRegister(Geometry::MeshFactory::CreateQuad(2.0f));
            quad.localTransform = Mtx4::Translation(0.0f, 0.0f, -5.0f);
            ShadowOnceGame game;
            game.set = rig.resources.staticSetRegister({ quad });
            game.lamp = i == 4;
            rig.links.splitView = i != 1;
            LateBackend::panels = i != 2;
            Render::Renderer<GuardedLateBackend, ShadowOnceGame, RecordingPresenter, Core::ThreadSleeper> renderer(
                RecordingPresenter{ &rig.control, 0, 2 }, i == 3 ? 100 : 400, 200, rig.resources, game, rig.states, 60.0f, rig.settings, rig.control);
            renderer.uploadResources();
            renderer.runLoop();
            width[i] = game.width;
            seen[i] = events;
        }
        LateBackend::panels = true;
        check(seen[4] == std::vector<std::string>{ "panel hloubka 2", "panel stiny", "panel svetla 9", "ukaz nic", "panel hloubka 2", "panel prazdny", "panel prazdny", "ukaz 1 400" },
              "rozdeleny pohled: treti panel ukazuje stiny bodovych svetel (" + joined(seen[4]) + ")");
        check(seen[0] == std::vector<std::string>{ "panel hloubka 2", "panel stiny", "ukaz nic", "panel hloubka 2", "panel prazdny", "ukaz 1 400" } && width[0] == 300,
              "rozdeleny pohled: hra kresli do trech ctvrtin, pak hloubka se svym rozsahem a stiny (" + joined(seen[0]) + ")");
        const std::vector<std::string> plain{ "ukaz nic", "ukaz 1 400" };
        check(seen[1] == plain && seen[2] == plain && width[1] == 400 && width[2] == 400, "rozdeleny pohled: vypnuty nebo bez podpory nic nemeni");
        check(seen[3] == std::vector<std::string>{ "ukaz nic", "ukaz 1 100" } && width[3] == 100, "rozdeleny pohled: maly obraz zustane cely");
    }

    struct Named : NoDisplay
    {
        static constexpr const char* kName = "POJMENOVANY";

        void show(const PresentImage&) noexcept {}
    };

    // jmeno prezenteru stoji v titulku za backendem
    void testTitlePresenter()
    {
        Rig rig;
        rig.settings.fpsLimit = 100.0;
        std::string title;
        rig.links.postTitle = [&](const char* text)
        {
            title = text;
            rig.control.running.stop();
        };
        Render::Renderer<GuardedLateBackend, EmptyGame, Named, Core::ThreadSleeper> renderer(
            Named{}, 64, 48, rig.resources, rig.game, rig.states, 60.0f, rig.settings, rig.control,
            Render::RunNames{ .backendAutomatic = true });
        renderer.uploadResources();
        renderer.runLoop();
        check(title.starts_with("[LATE \u00b7 auto \u00b7 POJMENOVANY] FPS: "), "titulek: za backendem a poznamkou auto stoji jmeno prezenteru");
    }

    // ---- 3b) smycka za behu nesaha na haldu (Chyba-22, Chyba-27) ----
    // Pocita se od 3. snimku po titulek vcetne: hodiny, krok snimku, statistika
    // FPS i text titulku.
    void testLoopNoHeap()
    {
        struct QuietPresenter : NoDisplay
        {
            Control* control;
            std::optional<GLibppTests::HeapOpsScope>* heap;
            uint32_t* shown;
            QuietPresenter(Control* control, std::optional<GLibppTests::HeapOpsScope>* heap, uint32_t* shown) : control(control), heap(heap), shown(shown) {}

            void show(const PresentImage&) noexcept
            {
                if (++*shown == 3)
                {
                    heap->emplace();
                }
                if (*shown == 4000)
                {
                    control->running.stop();   // pojistka
                }
            }
        };

        Rig rig;
        rig.settings.fpsLimit = 200.0;
        std::optional<GLibppTests::HeapOpsScope> heap;
        uint32_t shown = 0;
        long ops = -1;
        rig.links.postTitle = [&](const char*)
        {
            if (heap)
            {
                ops = heap->ops();
            }
            rig.control.running.stop();
        };
        {
            Render::Renderer<GuardedLateBackend, EmptyGame, QuietPresenter, Core::ThreadSleeper> renderer(
                QuietPresenter{ &rig.control, &heap, &shown }, 64, 48, rig.resources, rig.game, rig.states, 60.0f, rig.settings, rig.control);
            renderer.uploadResources();
            renderer.runLoop();
            heap.reset();
        }
        check(shown > 20 && ops == 0, "smycka: za behu se nedotkne haldy (snimku " + std::to_string(shown)
            + ", operaci haldy " + std::to_string(ops) + ")");
    }

    // ---- 3b2) pocitadlo snimku ----
    const Assets::Font* testFont(Assets::ResourceManager& resources)
    {
        Assets::FontData data;
        data.atlas = Assets::TextureData{ .width = 1, .height = 1, .pixels = { 0xFFFFFFFFu } };
        data.lineHeight = 10.0f;
        for (char32_t character = U'0'; character <= U'Z'; ++character)
        {
            data.glyphs.push_back({ .character = character, .width = 6.0f, .height = 8.0f, .advance = 7.0f, .u1 = 1.0f, .v1 = 1.0f });
        }
        return resources.fontRegister(std::move(data));
    }

    // Kresli se od prvni zmerene sekundy, bez haldy a jen dokud je zapnute.
    // Zaroven bezi mereni useku.
    void testFpsCounterInLoop()
    {
        struct SwitchingPresenter : NoDisplay
        {
            Control* control;
            bool* switchedOff;
            uint32_t framesAfter = 0;

            SwitchingPresenter(Control* control, bool* switchedOff) : control(control), switchedOff(switchedOff) {}

            void show(const PresentImage&) noexcept
            {
                if (*switchedOff && ++framesAfter == 5)
                {
                    control->running.stop();
                }
            }
        };

        Rig rig;
        rig.settings.fpsLimit = 200.0;
        rig.links.fpsFont = testFont(rig.resources);
        rig.links.fpsCounter = true;
        rig.links.measureRequest.set({ .id = 3, .milliseconds = 500 });
        std::optional<GLibppTests::HeapOpsScope> heap;
        bool switchedOff = false;
        uint32_t titles = 0;
        uint32_t quadsShown = 0;
        uint32_t quadsAtSwitch = 0;
        long ops = -1;
        LateBackend::quads = 0;
        rig.links.postTitle = [&](const char*)
        {
            ++titles;
            if (titles == 1)
            {
                heap.emplace();
            }
            if (titles == 2)
            {
                ops = heap->ops();
                quadsShown = LateBackend::quads;
                rig.links.fpsCounter = false;
                quadsAtSwitch = LateBackend::quads;
                switchedOff = true;
            }
        };
        Render::Renderer<GuardedLateBackend, EmptyGame, SwitchingPresenter, Core::ThreadSleeper> renderer(
            SwitchingPresenter{ &rig.control, &switchedOff }, 64, 48, rig.resources, rig.game, rig.states, 60.0f, rig.settings, rig.control);
        renderer.uploadResources();
        renderer.runLoop();
        heap.reset();
        check(quadsShown > 0 && ops == 0, "pocitadlo snimku: kresli se a nesaha na haldu (obdelniku "
            + std::to_string(quadsShown) + ", operaci haldy " + std::to_string(ops) + ")");
        check(LateBackend::quads == quadsAtSwitch, "pocitadlo snimku: vypnute se nekresli");
    }

    void testFpsCounterUnderConsole()
    {
        Assets::ResourceManager resources;
        GuardedLateBackend backend;
        EmptyGame game;
        Render::LogicSnapshotBuffer<EmptyState> states;
        const Assets::Font* const font = testFont(resources);
        Render::ConsoleViewBuffer views;
        Render::FramePipeline<GuardedLateBackend, EmptyGame> pipeline(backend, resources, game, states, 60.0, 640, 480);
        pipeline.enableFpsCounter(*font);
        pipeline.showConsole({ .views = &views, .font = font });
        pipeline.uploadResources();

        auto quadsOfStep = [&pipeline, now = 1.0](double fps) mutable
        {
            now += 0.1;
            pipeline.setShownFps(fps);
            LateBackend::quads = 0;
            pipeline.step(now);
            return LateBackend::quads;
        };
        const auto openConsole = [&views](bool open)
        {
            views.get_write_buffer().open = open;
            views.publish();
        };
        const uint32_t closed = quadsOfStep(200.0);
        openConsole(true);
        const uint32_t consoleOnly = quadsOfStep(0.0);
        const uint32_t both = quadsOfStep(200.0);
        openConsole(false);
        check(closed > 0 && quadsOfStep(0.0) == 0, "pocitadlo snimku: bez cisla se nekresli");
        check(consoleOnly > 0 && both == consoleOnly, "pocitadlo snimku: pod otevrenou konzoli se nekresli");
        check(quadsOfStep(200.0) == closed, "pocitadlo snimku: po zavreni konzole je zpatky");
    }

    // ---- 3c) takt podle obrazovky ----
    // Prezenter s obrazovkou refresh Hz; zapisuje, o co smycka zada.
    struct Display
    {
        double refresh = 0.0;
        bool works = true;
        uint32_t stopAt = 5;
        std::vector<uint32_t> waits;   // count kazdeho volani
        std::vector<std::string> order;
        uint32_t asked = 0;            // kolikrat se smycka ptala na frekvenci
        Control* control = nullptr;
    };

    struct DisplayPresenter
    {
        Display* display;

        void show(const PresentImage&) noexcept
        {
            display->order.push_back("ukaz");
        }

        double refreshHz() const noexcept
        {
            ++display->asked;
            return display->refresh;
        }

        bool waitForDisplay(uint32_t count) noexcept
        {
            display->waits.push_back(count);
            display->order.push_back("cekej");
            if (display->waits.size() == display->stopAt)
            {
                display->control->running.stop();
            }
            return display->works;
        }
    };

    // jak dlouho smycka bezela (s)
    double runWithDisplay(Display& display, bool vsync, double fpsLimit, float logicHz = 60.0f)
    {
        Rig rig;
        rig.settings.vsync = vsync;
        rig.settings.fpsLimit = fpsLimit;
        display.control = &rig.control;
        Render::Renderer<GuardedLateBackend, EmptyGame, DisplayPresenter, Core::ThreadSleeper> renderer(
            DisplayPresenter{ &display }, 64, 48, rig.resources, rig.game, rig.states, logicHz, rig.settings, rig.control);
        renderer.uploadResources();
        const auto start = std::chrono::steady_clock::now();
        renderer.runLoop();
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    }

    void testDisplayPacing()
    {
        using Counts = std::vector<uint32_t>;
        Display plain{ .refresh = 200.0 };
        runWithDisplay(plain, true, 0.0);
        check(plain.waits == Counts(5, 1) && plain.asked == 1, "vsync: na konci kazdeho snimku se ceka na jedno obnoveni obrazovky");
        check(plain.order == std::vector<std::string>{ "ukaz", "cekej", "ukaz", "cekej", "ukaz", "cekej", "ukaz", "cekej", "ukaz", "cekej" },
            "vsync: ceka se az po ukazani obrazu");

        Display limited{ .refresh = 200.0 };
        const double limitedTime = runWithDisplay(limited, true, 70.0);
        check(limited.waits == Counts(5, 3) && limitedTime < 0.06,
            "vsync se stropem: ceka se na cely pocet obnoveni (200 Hz, strop 70 = kazde treti) a strop uz nic nepridava");
        Display unknown;
        runWithDisplay(unknown, true, 70.0);
        check(unknown.waits == Counts(5, 1), "vsync se stropem a neznamou frekvenci: kazde obnoveni");

        // bez obrazovky drzi takt smycka sama: strop, jinak frekvence logiky
        // (frekvence daleko od sebe a od vychozich 60 Hz, aby se zamena poznala)
        Display broken{ .refresh = 200.0, .works = false, .stopAt = 11 };
        const double byLimit = runWithDisplay(broken, true, 100.0, 10.0f);
        check(byLimit > 0.08 && byLimit < 0.5 && broken.waits.size() == 11, "vsync, ktery nejde: takt drzi strop (" + std::to_string(byLimit) + " s na 11 snimku)");
        broken.waits.clear();
        const double byLogic = runWithDisplay(broken, true, 0.0, 20.0f);
        check(byLogic > 0.4, "vsync, ktery nejde, bez stropu: takt drzi frekvence logiky (" + std::to_string(byLogic) + " s na 11 snimku)");
    }

    // Prezenter, ktery na obrazovku ceka uz v show (Platform::PresentPacing).
    void testPresentPacing()
    {
        Platform::PresentPacing pacing;
        check(pacing.syncInterval() == 0 && pacing.mayTear(), "present: bez zadosti o cekani (bez vsync) se neceka a obraz se smi trhat");
        pacing.presented(false);
        check(!pacing.alreadyWaited(2), "present: prvni snimek s vsync v show necekal - pocka volajici");
        check(pacing.syncInterval() == 2 && !pacing.mayTear(), "present: dalsi snimek ceka v show na zadany pocet obnoveni a netrha se");
        pacing.presented(true);
        check(pacing.alreadyWaited(2), "present: po cekani v show uz volajici neceka");
        check(!pacing.alreadyWaited(2), "present: snimek bez obrazu (selhani) - pocka volajici, cekani z minula neplati");
        pacing.presented(true);
        pacing.presented(false);
        check(pacing.alreadyWaited(2), "present: dva obrazy v jednom snimku - staci, ze se cekalo u jednoho");

        constexpr uint32_t most = Platform::PresentPacing::kMaxSyncInterval;
        pacing.alreadyWaited(most);
        check(pacing.syncInterval() == most, "present: nejvyssi pocet obnoveni, ktery Present umi, se mu preda");
        pacing.alreadyWaited(most + 1);
        check(pacing.syncInterval() == 0 && !pacing.mayTear(), "present: vic obnoveni, nez Present umi - neceka, ale ani se netrha");
    }

    void testNoVsync()
    {
        struct Counting : NoDisplay
        {
            Control* control;
            uint32_t* waits;
            uint32_t shown = 0;
            Counting(Control* control, uint32_t* waits) : control(control), waits(waits) {}

            void show(const PresentImage&) noexcept
            {
                if (++shown == 5)
                {
                    control->running.stop();
                }
            }

            bool waitForDisplay(uint32_t) noexcept
            {
                ++*waits;
                return true;
            }
        };
        Rig rig;
        uint32_t waits = 0;
        Render::Renderer<GuardedLateBackend, EmptyGame, Counting, Core::ThreadSleeper> renderer(
            Counting{ &rig.control, &waits }, 64, 48, rig.resources, rig.game, rig.states, 60.0f, rig.settings, rig.control);
        renderer.uploadResources();
        renderer.runLoop();
        check(waits == 0, "bez vsync se na obrazovku neceka");
    }

    // ---- 4) finishFrame backendu DIB ----
    void testFinishFrameDIB()
    {
        Render::GuardedBackendDIB backend;
        const auto color = backend.targetCreate(RenderTargetDescriptor::FramebufferRGBA32bit(8, 4));
        const auto depth = backend.targetCreate(RenderTargetDescriptor::Depthbuffer32F(8, 4));
        const auto texture = backend.targetCreate(RenderTargetDescriptor::Texture(8, 4));

        const PresentImage image = backend.finishFrame(color);
        check(image.pixels == backend.targetGet(color).framebuffer && image.width == 8 && image.height == 4,
            "DIB: finishFrame vrati prave nakresleny obraz");
        check(backend.pendingFrame().empty(), "DIB: zadny snimek nezustava rozpracovany");
        check(backend.finishFrame(depth).empty() && backend.finishFrame(texture).empty()
            && backend.finishFrame(Render::TARGET_INVALID).empty(),
            "DIB: hloubka, textura ani neplatny handle se neukazuji");
    }

    // ---- 5) prezenter GDI: do bitmapy v pameti misto okna ----
    void testPresenterGDI()
    {
        constexpr int kW = 5, kH = 3;
        std::vector<uint32_t> pixels;
        for (uint32_t i = 0; i < kW * kH; ++i)
        {
            pixels.push_back(0xFF000000u | (0x102030u + i * 0x050301u));
        }

        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = kW + 1;
        info.bmiHeader.biHeight = -(kH + 1);
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        const HDC dc = CreateCompatibleDC(nullptr);
        const HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        check(dc && bitmap && bits, "prezenter GDI: bitmapa pro test vznikla");
        if (!dc || !bitmap || !bits)
        {
            return;
        }
        const HGDIOBJ old = SelectObject(dc, bitmap);

        check(Platform::PresenterGDI::draw(dc, { pixels.data(), kW, kH }), "prezenter GDI: nakresleni se povede");
        GdiFlush();

        const uint32_t* result = static_cast<const uint32_t*>(bits);
        bool same = true, outside = true;
        for (int y = 0; y <= kH; ++y)
        {
            for (int x = 0; x <= kW; ++x)
            {
                const uint32_t got = result[y * (kW + 1) + x] & 0xFFFFFFu;
                if (x < kW && y < kH)
                {
                    same = same && got == (pixels[size_t(y) * kW + x] & 0xFFFFFFu);
                }
                else
                {
                    outside = outside && got == 0;
                }
            }
        }
        check(same, "prezenter GDI: obraz je pixel za pixelem stejny (barvy i poradi radku)");
        check(outside, "prezenter GDI: mimo obraz se nic nezmeni");

        SelectObject(dc, old);
        DeleteObject(bitmap);
        DeleteDC(dc);

        check(!Platform::PresenterGDI::draw(nullptr, { pixels.data(), kW, kH }), "prezenter GDI: odmitnute kresleni se pozna");
    }

}

namespace GLibppTests
{

    void runRendererTests()
    {
        section("Vykreslovaci smycka bez okna");
        RendererTest::testOrder();
        RendererTest::testAfterResize();
        RendererTest::testSamples();
        RendererTest::testScreenshot();
        RendererTest::testSplitView();
        RendererTest::testPointLightSettings();
        RendererTest::testStop();
        RendererTest::testTitle();
        RendererTest::testTitlePresenter();
        RendererTest::testLoopNoHeap();
        RendererTest::testFpsCounterInLoop();
        RendererTest::testFpsCounterUnderConsole();
        RendererTest::testDisplayPacing();
        RendererTest::testNoVsync();
        RendererTest::testPresentPacing();
        section("Hotovy obraz a prezenter");
        RendererTest::testFinishFrameDIB();
        RendererTest::testPresenterGDI();
    }

}
