// Rostouci stav hry (backlog Engine-18): objekty za behu pribyvaji a mizi,
// stav je ma ve std::vector. Hlida se kontrakt z DrawListSource.h a
// LogicSnapshot.h: vsechno zvetsovani dela logika pri publikovani,
// vykreslovani se haldy nedotkne, a pritom kresli spravny pocet objektu na
// spravnych mistech.
//
// Cisla jsou presne binarni zlomky: logika 4 kroky za sekundu, objekt cislo n
// je v case t na x = n + 4 t, za krok se tedy posune o 1.

#define NOMINMAX
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "FramePipeline.h"
#include "GuardedBackendDIB.h"
#include "LogicPipeline.h"
#include "MeshFactory.h"

#include "HeapOps.h"
#include "TestRunner.h"

using namespace GLibpp;
using GLibppTests::check;
using GLibppTests::HeapOpsScope;

namespace GrowingTest
{

    // kopie stavu selze, jako by dosla pamet
    bool outOfMemory = false;
    struct Fuse
    {
        Fuse() = default;
        Fuse(const Fuse&) = default;

        Fuse& operator=(const Fuse&)
        {
            if (outOfMemory)
            {
                throw std::bad_alloc();
            }
            return *this;
        }
    };

    struct Item
    {
        uint32_t id;
        float x;
    };

    struct SwarmState
    {
        std::vector<Item> items;   // podle id vzestupne
        Fuse fuse;

        friend void SlerpInto(SwarmState& out, const SwarmState& a, const SwarmState& b, float t)
        {
            size_t j = 0;
            for (size_t i = 0; i < b.items.size(); ++i)
            {
                while (j < a.items.size() && a.items[j].id < b.items[i].id)
                {
                    ++j;
                }
                if (j < a.items.size() && a.items[j].id == b.items[i].id)
                {
                    out.items[i].x = a.items[j].x + (b.items[i].x - a.items[j].x) * t;
                }
            }
        }
    };

    constexpr size_t kSetupCommands = 6;

    struct SwarmGame
    {
        using State = SwarmState;

        Assets::MeshInstance square;

        // co ma byt ve stavu po pristim kroku (nastavuje test): id first..last
        uint32_t first = 1, last = 1;

        // co videla stavba posledniho snimku
        mutable size_t seenCount = 0, seenCapacity = 0;
        mutable Item seenFirst{}, seenLast{};

        size_t drawListCapacity(const SwarmState& state) const
        {
            return kSetupCommands + state.items.size();
        }

        void fill(SwarmState& state, float at) const
        {
            state.items.clear();
            for (uint32_t id = first; id <= last; ++id)
            {
                state.items.push_back({ id, float(id) + 4.0f * at });
            }
        }

        void setup(Host::SetupContext& context, SwarmState& initial)
        {
            square = Assets::MeshInstance{ .mesh = context.resources.meshRegister(Geometry::MeshFactory::CreateQuad(0.5f)) };
            fill(initial, 0.0f);
        }

        mutable float time = 0.0f;

        void update(SwarmState& state, Host::LogicStep& step) const
        {
            time += step.dt;
            fill(state, time);
        }

        void buildDrawList(Render::DrawList& out, const SwarmState& state, const Render::FrameInfo& frame) const
        {
            seenCount = state.items.size();
            seenCapacity = out.capacity();
            if (!state.items.empty())
            {
                seenFirst = state.items.front();
                seenLast = state.items.back();
            }

            out.setFramebuffer(frame.framebuffer);
            out.setDepthbuffer(frame.depthbuffer);
            out.setViewport(frame.viewport);
            out.setView(Mtx4::Identity());
            out.setProjection(Mtx4::Perspective(1.0f, 1.0f, 0.1f, 100.0f));
            out.clear(Core::Color(0, 0, 0));
            for (const Item& item : state.items)
            {
                out.drawMesh(Mtx4::Translation(item.x, 0.0f, -4.0f), square);
            }
        }
    };

    static_assert(Render::DrawListSource<SwarmGame> && Host::GameLogic<SwarmGame>);

    // rostouci stav bez SlerpInto, nebo s kapacitou bez stavu, hra byt nesmi
    struct NoInterpolation
    {
        std::vector<int> v;
    };

    struct NoInterpolationGame
    {
        using State = NoInterpolation;

        size_t drawListCapacity(const State&) const
        {
            return 1;
        }

        void buildDrawList(Render::DrawList&, const State&, const Render::FrameInfo&) const {}
    };
    struct FixedCapacityGame
    {
        using State = SwarmState;

        size_t drawListCapacity() const
        {
            return 1;
        }

        void buildDrawList(Render::DrawList&, const State&, const Render::FrameInfo&) const {}
    };
    void testConcept()
    {
        check(!Render::DrawListSource<NoInterpolationGame>, "roste: rostouci stav bez SlerpInto nevyhovuje");
        check(!Render::DrawListSource<FixedCapacityGame>, "roste: rostouci stav s kapacitou bez stavu nevyhovuje");
    }

    constexpr double kTick = 0.25;
    using Pipeline = Render::FramePipeline<Render::GuardedBackendDIB, SwarmGame>;

    struct Rig
    {
        Render::GuardedBackendDIB backend;
        Assets::ResourceManager resources;
        SwarmGame game;
        Render::LogicSnapshotBuffer<SwarmState> states;
        Input::InputState input;
        Render::TextureStreaming streaming{ resources, {} };
        Render::MeshStreaming meshStreaming{ resources };
        Host::LogicPipeline<SwarmGame> logic{ game, input, streaming, meshStreaming, states };
        std::unique_ptr<Pipeline> pipeline;
        double tick = 0.0;

        void start()
        {
            Assets::AssetLoader assets(resources, {}, {});
            GLibpp::Core::TaskSystem tasks(1);
            Host::SetupContext context{ resources, 32, 32, assets, tasks };
            logic.start(context);
            pipeline = std::make_unique<Pipeline>(backend, resources, game, states, 1.0 / kTick, 32, 32);
            pipeline->uploadResources();
        }

        void logicStep(uint32_t first, uint32_t last)
        {
            game.first = first;
            game.last = last;
            tick += kTick;
            logic.step(kTick, tick);
        }

        // snimek s danym vizualnim casem; vraci pocet operaci haldy
        long frame(double visualTime)
        {
            HeapOpsScope heap;
            pipeline->step(visualTime + GLibpp::Render::InterpolationDelay::kDefault * kTick);
            return heap.ops();
        }
    };

    // ---- 1) rust, ubytek a parovani objektu ----
    void testGrowth()
    {
        Rig rig;
        rig.start();
        const SwarmGame& g = rig.game;

        rig.frame(0.0);   // zahrati: pracovni pole backendu vzniknou pri prvnim kresleni
        check(g.seenCount == 1 && g.seenFirst.x == 1.0f, "roste: pocatecni stav se kresli tak, jak je");

        rig.logicStep(1, 600);
        long ops = rig.frame(0.125);
        check(g.seenCount == 600 && g.seenLast.id == 600, "roste: snimek ma tolik objektu co novejsi stav");
        check(g.seenFirst.x == 1.5f, "roste: objekt z obou stavu se interpoluje");
        check(g.seenLast.x == 601.0f, "roste: novy objekt zustane na miste z novejsiho stavu");
        check(g.seenCapacity >= kSetupCommands + 600, "roste: draw list ma misto pro vsechny objekty");
        check(ops == 0, "roste: vykreslovani pri rustu z 1 na 600 objektu nesahne na haldu (operaci " + std::to_string(ops) + ")");

        ops = rig.frame(0.1875);
        check(g.seenFirst.x == 1.75f && ops == 0, "roste: dalsi snimek z tehoz paru stavu se slozi znovu, ne z minuleho slozeni");

        rig.logicStep(2, 601);   // prvni zmizel, na konci pribyl: indexy se posunuly
        ops = rig.frame(0.375);
        check(g.seenCount == 600 && g.seenFirst.id == 2 && g.seenFirst.x == 3.5f && g.seenLast.x == 603.0f && ops == 0,
            "roste: po odebrani se paruji titiz objekty, ne stejne indexy");

        rig.logicStep(300, 302);
        ops = rig.frame(0.625);
        check(g.seenCount == 3 && g.seenFirst.x == 302.5f && ops == 0, "roste: ubytek objektu vykresleni nezdrzi ani nesplete");
    }

    // ---- 2) dlouhy beh s nepravidelnym rustem: snimky obihaji ----
    void testManySteps()
    {
        Rig rig;
        rig.start();
        rig.frame(0.0);

        long ops = 0;
        int wrong = 0;
        for (uint32_t n = 1; n <= 60; ++n)
        {
            const uint32_t count = (n * 37) % 200 + n * 4;
            rig.logicStep(n, n + count - 1);
            if (n % 5 == 0)
            {
                rig.logicStep(n, n + count - 1);   // vykreslovani jeden stav preskoci
            }
            ops += rig.frame(rig.tick);   // presne nejnovejsi stav
            if (rig.game.seenCount != count || rig.game.seenFirst.id != n
                || rig.game.seenFirst.x != float(n) + 4.0f * float(rig.tick))
            {
                ++wrong;
            }
        }
        check(wrong == 0, "roste: 60 kroku s menicim se poctem - kazdy snimek kresli spravny stav (chyb " + std::to_string(wrong) + ")");
        check(ops == 0, "roste: vykreslovani za celou dobu nesahlo na haldu (operaci " + std::to_string(ops) + ")");
    }

    // ---- 3) pamet, kterou pripravuje logika ----
    void testFill()
    {
        SwarmGame game;
        SwarmState state;
        Render::LogicSnapshot<SwarmState> snapshot;

        state.items.resize(10);
        Render::fillSnapshot(snapshot, game, state, 1.5);
        const size_t before = snapshot.work.draw->list.capacity();
        check(snapshot.tickTime == 1.5 && snapshot.state.items.size() == 10 && snapshot.work.blended.items.size() == 10,
            "roste: snimek nese stav, cas i misto na slozeni");
        check(before == kSetupCommands + 10, "roste: prvni draw list ma presne pozadovanou kapacitu");

        state.items.resize(11);
        Render::fillSnapshot(snapshot, game, state, 1.75);
        const Render::DrawStorage* grown = snapshot.work.draw.get();
        check(grown->list.capacity() == before * 2, "roste: draw list roste na dvojnasobek, ne po jednom");

        long ops = -1;
        SwarmState smaller;
        smaller.items.resize(3);
        {
            HeapOpsScope heap;
            Render::fillSnapshot(snapshot, game, smaller, 2.0);
            ops = heap.ops();
        }
        check(snapshot.work.draw.get() == grown && ops == 0, "roste: kdyz misto staci, nealokuje ani logika");
    }

    // ---- 4) dojde pamet ----
    void testOutOfMemory()
    {
        Rig rig;
        rig.start();
        rig.frame(0.0);
        rig.logicStep(1, 5);
        rig.frame(rig.tick);

        bool threw = false;
        outOfMemory = true;
        try
        {
            rig.logicStep(1, 50);
            rig.logicStep(1, 60);
        }
        catch (...)
        {
            threw = true;
        }
        outOfMemory = false;
        check(!threw, "roste: nedostatek pameti pri publikovani logiku neshodi");
        rig.frame(rig.tick);
        check(rig.game.seenCount == 5, "roste: nez se to povede, kresli se posledni publikovany stav");
        check(rig.game.seenFirst.x == 1.0f + 4.0f * 0.25f, "roste: za nejnovejsim stavem se poloha nedopocitava");
        rig.logicStep(1, 70);
        rig.frame(rig.tick);
        check(rig.game.seenCount == 70 && rig.game.seenFirst.x == 1.0f + 4.0f * float(rig.tick),
            "roste: dalsi krok publikuje znovu a stav mezitim bezel dal");

        Rig failing;
        std::string message;
        outOfMemory = true;
        try
        {
            failing.start();
        }
        catch (const std::runtime_error& e)
        {
            message = e.what();
        }
        catch (...) {}
        outOfMemory = false;
        check(message.find("pamet") != std::string::npos, "roste: nedostatek pameti pri startu je chyba startu s popisem");
    }

    // ---- 5) dve vlakna: logika roste, vykreslovani si snimky odnasi ----
    void testTwoThreads()
    {
        constexpr uint32_t kSteps = 3000;
        SwarmGame game;
        Render::LogicSnapshotBuffer<SwarmState> buffer;
        std::atomic<bool> done{ false };

        std::thread logic([&]
        {
            SwarmState state;
            for (uint32_t n = 1; n <= kSteps; ++n)
            {
                state.items.assign((n * 31) % 97 + n / 10 + 1, Item{ n, float(n) });
                Render::fillSnapshot(buffer.get_write_buffer(), game, state, double(n));
                buffer.publish();
            }
            done.store(true, std::memory_order_release);
        });

        std::unique_ptr<Render::LogicSnapshot<SwarmState>> kept[3];
        for (auto& k : kept)
        {
            k = std::make_unique<Render::LogicSnapshot<SwarmState>>();
        }
        size_t head = 0;
        uint32_t torn = 0, backwards = 0;
        double last = 0.0;
        long ops = 0;
        {
            HeapOpsScope heap;
            for (;;)
            {
                const bool finished = done.load(std::memory_order_acquire);
                if (!buffer.update_reader())
                {
                    if (finished)
                    {
                        break;
                    }
                    std::this_thread::yield();
                    continue;
                }
                head = (head + 1) % 3;
                buffer.takeInto(kept[head]);
                if (kept[head]->tickTime <= last)
                {
                    ++backwards;
                }
                last = kept[head]->tickTime;
                // i starsi snimky v historii patri vykreslovani: logika na ne nesmi sahat
                for (const auto& k : kept)
                {
                    const uint32_t n = static_cast<uint32_t>(k->tickTime);
                    if (n == 0)
                    {
                        continue;
                    }
                    if (k->state.items.size() != (n * 31) % 97 + n / 10 + 1)
                    {
                        ++torn;
                    }
                    for (const Item& item : k->state.items)
                    {
                        if (item.id != n)
                        {
                            ++torn;
                            break;
                        }
                    }
                }
            }
            ops = heap.ops();
        }
        logic.join();
        check(torn == 0 && backwards == 0 && last == double(kSteps), "roste (2 vlakna): kazdy snimek je cely, casy rostou a posledni dorazi");
        check(ops == 0, "roste (2 vlakna): ctenar nesahne na haldu");
    }

}

namespace GLibppTests
{

    void runGrowingStateTests()
    {
        section("Rostouci stav hry (Engine-18)");
        GrowingTest::testConcept();
        GrowingTest::testGrowth();
        GrowingTest::testManySteps();
        GrowingTest::testFill();
        GrowingTest::testOutOfMemory();
        GrowingTest::testTwoThreads();
    }

}
