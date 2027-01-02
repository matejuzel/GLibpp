// Simulace oddelena od stavu pro kresleni (backlog Engine-19). Hlida se
// kontrakt z GameLogic.h: hra se Simulation ji meni v setup a update,
// vykreslovani dostane jen to, co zapise publishState, a simulace sama se
// nikdy nekopiruje. Hra bez Simulation jede postaru - to hlida test_host.cpp.
//
// Cisla jsou presne binarni zlomky: krok 0,25 s, za krok se castice posune o 1.

#define NOMINMAX
#include <windows.h>

#include <cstdint>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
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

namespace SimulationTest
{

    // nejde kopirovat ani presouvat: kdyby to engine zkusil, test se neprelozi
    struct World
    {
        std::vector<float> x;
        std::vector<float> speed;
        uint32_t steps = 0;

        World() = default;
        World(const World&) = delete;
        World& operator=(const World&) = delete;
    };

    struct Picture
    {
        std::vector<float> x;
        uint32_t steps = 0;

        friend void SlerpInto(Picture& out, const Picture& a, const Picture& b, float t)
        {
            for (size_t i = 0; i < b.x.size() && i < a.x.size(); ++i)
            {
                out.x[i] = a.x[i] + (b.x[i] - a.x[i]) * t;
            }
        }
    };

    constexpr double kTick = 0.25;
    constexpr size_t kParticles = 100;
    constexpr size_t kSetupCommands = 6;

    struct ParticleGame
    {
        using Simulation = World;
        using State = Picture;

        Assets::MeshInstance square;
        size_t visible = kParticles;      // kolik castic je v obraze (nastavuje test)
        mutable bool outOfMemory = false;
        mutable int published = 0;
        mutable bool leftovers = false;   // prisel nekdy do publishState snimek se starym obsahem?
        mutable size_t askedFor = 0;      // pro kolik castic se engine ptal na kapacitu
        mutable Picture seen;             // co dostal posledni snimek

        size_t drawListCapacity(const Picture& picture) const
        {
            askedFor = picture.x.size();
            return kSetupCommands + picture.x.size();
        }

        void setup(Host::SetupContext& context, World& world)
        {
            square = Assets::MeshInstance{ .mesh = context.resources.meshRegister(Geometry::MeshFactory::CreateQuad(0.5f)) };
            for (size_t i = 0; i < kParticles; ++i)
            {
                world.x.push_back(float(i));
                world.speed.push_back(4.0f);
            }
        }

        void update(World& world, Host::LogicStep& step) const
        {
            ++world.steps;
            for (size_t i = 0; i < world.x.size(); ++i)
            {
                world.x[i] += world.speed[i] * step.dt;
            }
        }

        void publishState(const World& world, Picture& out) const
        {
            if (outOfMemory)
            {
                throw std::bad_alloc();
            }
            ++published;
            if (!out.x.empty())
            {
                leftovers = true;
            }
            out.x.assign(world.x.begin(), world.x.begin() + visible);
            out.steps = world.steps;
        }

        void buildDrawList(Render::DrawList& out, const Picture& picture, const Render::FrameInfo& frame) const
        {
            seen = picture;
            out.setFramebuffer(frame.framebuffer);
            out.setDepthbuffer(frame.depthbuffer);
            out.setViewport(frame.viewport);
            out.setView(Mtx4::Identity());
            out.setProjection(Mtx4::Perspective(1.0f, 1.0f, 0.1f, 100.0f));
            out.clear(Core::Color(0, 0, 0));
            for (float x : picture.x)
            {
                out.drawMesh(Mtx4::Translation(x, 0.0f, -4.0f), square);
            }
        }
    };

    static_assert(Host::GameLogic<ParticleGame> && Render::DrawListSource<ParticleGame>);
    static_assert(std::is_same_v<Host::SimulationOf<ParticleGame>, World>);

    // ---- 1) co koncept prijme a co ne ----
    struct Fixed
    {
        float x = 0.0f;
    };

    struct Base
    {
        using State = Fixed;
        using Simulation = World;
        void setup(Host::SetupContext&, World&) {}
        void update(World&, Host::LogicStep&) const {}
    };

    struct FixedPicture : Base
    {
        void publishState(const World&, Fixed&) const {}
    };

    struct Missing : Base {};

    struct IntoCopy : Base
    {
        void publishState(const World&, Fixed) const {}
    };

    struct IntoConst : Base
    {
        void publishState(const World&, const Fixed&) const {}
    };

    struct NotConst : Base
    {
        void publishState(const World&, Fixed&) {}
    };

    struct ChangesWorld : Base
    {
        void publishState(World&, Fixed&) const {}
    };

    struct ReturnsPicture : Base
    {
        Fixed publishState(const World&, Fixed&) const
        {
            return {};
        }
    };

    struct UpdatesPicture
    {
        using State = Fixed;
        using Simulation = World;
        void setup(Host::SetupContext&, World&) {}
        void update(Fixed&, Host::LogicStep&) const {}
        void publishState(const World&, Fixed&) const {}
    };
    struct ReadsWorld : Base
    {
        void update(const World&, Host::LogicStep&) const {}
        void publishState(const World&, Fixed&) const {}
    };
    struct Plain
    {
        using State = Fixed;
        void setup(Host::SetupContext&, Fixed&) {}
        void update(Fixed&, Host::LogicStep&) const {}
    };

    void testConcept()
    {
        check(Host::GameLogic<FixedPicture>, "simulace: vyhovuje i s pevnym stavem a se simulaci, ktera nejde kopirovat");
        check(Host::GameLogic<Plain> && std::is_same_v<Host::SimulationOf<Plain>, Fixed> && !Host::hasSimulation<Plain>,
            "simulace: bez Simulation pracuje logika primo se State");
        check(!Host::GameLogic<Missing>, "simulace: bez publishState nevyhovuje");
        check(!Host::GameLogic<IntoCopy> && !Host::GameLogic<IntoConst>, "simulace: publishState do kopie nebo konstantniho stavu nevyhovuje");
        check(!Host::GameLogic<NotConst>, "simulace: publishState, ktery meni hru, nevyhovuje");
        check(!Host::GameLogic<ChangesWorld>, "simulace: publishState, ktery chce simulaci menit, nevyhovuje");
        check(!Host::GameLogic<ReturnsPicture>, "simulace: publishState s navratovou hodnotou nevyhovuje");
        check(!Host::GameLogic<UpdatesPicture> && !Host::GameLogic<ReadsWorld>, "simulace: update musi dostat simulaci, a menitelnou");
    }

    struct Rig
    {
        Render::GuardedBackendDIB backend;
        Assets::ResourceManager resources;
        ParticleGame game;
        Render::LogicSnapshotBuffer<Picture> states;
        Input::InputState input;
        Render::TextureStreaming streaming{ resources, {} };
        Render::MeshStreaming meshStreaming{ resources };
        Host::LogicPipeline<ParticleGame> logic{ game, input, streaming, meshStreaming, states };
        double tick = 0.0;

        void start()
        {
            Assets::AssetLoader assets(resources, {}, {});
            GLibpp::Core::TaskSystem tasks(1);
            Host::SetupContext context{ resources, 32, 32, assets, tasks };
            logic.start(context);
        }

        void step()
        {
            tick += kTick;
            logic.step(kTick, tick);
        }
    };

    // ---- 2) co se publikuje ----
    void testPublish()
    {
        Rig rig;
        rig.start();
        check(rig.states.update_reader(), "simulace: pocatecni obraz se publikuje");
        const auto& first = rig.states.get_read_buffer();
        check(first.tickTime == 0.0 && first.state.x.size() == kParticles && first.state.x[7] == 7.0f && first.state.steps == 0,
            "simulace: pocatecni obraz odpovida tomu, co pripravil setup, s casem 0");

        rig.game.visible = 3;
        rig.step();
        rig.step();
        check(rig.states.update_reader(), "simulace: krok publikuje");
        const auto& second = rig.states.get_read_buffer();
        check(second.tickTime == 0.5 && second.state.x.size() == 3 && second.state.x[2] == 4.0f && second.state.steps == 2,
            "simulace: obraz je z posledniho kroku a jen to, co hra vybrala");
        check(rig.game.askedFor == 3 && second.work.draw->list.capacity() >= kSetupCommands + 3,
            "simulace: kapacita draw listu se ridi obrazem, ne simulaci");
        check(second.work.blended.x == second.state.x, "simulace: misto na slozeni nese tentyz obraz");
        check(rig.game.published == 3, "simulace: publishState se vola jednou po setup a jednou za krok");
    }

    // ---- 3) pamet: kdyz pocet neroste, krok nealokuje ----
    void testNoHeap()
    {
        Rig rig;
        rig.start();
        for (int i = 0; i < 8; ++i)
        {
            rig.step();
            rig.states.update_reader();
        }   // vsechny snimky se naplni
        long ops = -1;
        {
            HeapOpsScope heap;
            for (int i = 0; i < 8; ++i)
            {
                rig.step();
                rig.states.update_reader();
            }
            ops = heap.ops();
        }
        check(rig.game.leftovers && ops == 0, "simulace: snimky obihaji i s pameti, ustaleny krok na haldu nesahne (operaci " + std::to_string(ops) + ")");
    }

    // ---- 4) nedostatek pameti ----
    void testOutOfMemory()
    {
        Rig rig;
        rig.start();
        rig.step();
        rig.states.update_reader();
        rig.game.outOfMemory = true;
        bool threw = false;
        try
        {
            rig.step();
            rig.step();
        }
        catch (...)
        {
            threw = true;
        }
        rig.game.outOfMemory = false;
        check(!threw && !rig.states.update_reader(), "simulace: kdyz obraz nejde zapsat, krok nespadne a nic se nepublikuje");
        rig.step();
        check(rig.states.update_reader() && rig.states.get_read_buffer().state.steps == 4 && rig.states.get_read_buffer().state.x[0] == 4.0f,
            "simulace: mezitim bezela dal a pristi krok publikuje");

        Rig failing;
        failing.game.outOfMemory = true;
        std::string message;
        try
        {
            failing.start();
        }
        catch (const std::runtime_error& e)
        {
            message = e.what();
        }
        catch (...) {}
        check(message.find("pamet") != std::string::npos, "simulace: nedostatek pameti na pocatecni obraz je chyba startu s popisem");
    }

    // ---- pevny stav (bez haldy) se simulaci ----
    struct CounterGame
    {
        using State = Fixed;
        using Simulation = World;

        void setup(Host::SetupContext&, World& world)
        {
            world.steps = 10;
        }

        void update(World& world, Host::LogicStep&) const
        {
            ++world.steps;
        }

        void publishState(const World& world, Fixed& out) const
        {
            out.x = float(world.steps);
        }
    };

    void testFixedState()
    {
        Assets::ResourceManager resources;
        CounterGame game;
        Render::LogicSnapshotBuffer<Fixed> states;
        Input::InputState input;
        Render::TextureStreaming streaming{ resources, {} };
        Render::MeshStreaming meshStreaming{ resources };
        Host::LogicPipeline<CounterGame> logic{ game, input, streaming, meshStreaming, states };
        Assets::AssetLoader assets(resources, {}, {});
        GLibpp::Core::TaskSystem tasks(1);
        Host::SetupContext context{ resources, 32, 32, assets, tasks };
        logic.start(context);
        logic.step(kTick, 0.25);
        states.update_reader();
        check(states.get_read_buffer().state.x == 11.0f && states.get_read_buffer().tickTime == 0.25,
            "simulace: i pevny stav dostane obraz a cas posledniho kroku");
    }

    // ---- 5) az do snimku ----
    void testFrame()
    {
        Rig rig;
        rig.start();
        using Pipeline = Render::FramePipeline<Render::GuardedBackendDIB, ParticleGame>;
        Pipeline pipeline(rig.backend, rig.resources, rig.game, rig.states, 1.0 / kTick, 32, 32);
        pipeline.uploadResources();
        const auto frame = [&](double visual) { pipeline.step(visual + GLibpp::Render::InterpolationDelay::kDefault * kTick); };
        frame(0.0);
        rig.step();
        frame(0.125);
        check(rig.game.seen.x.size() == kParticles && rig.game.seen.x[10] == 10.5f, "simulace: snimek sklada dva publikovane obrazy");
    }

}

namespace GLibppTests
{

    void runSimulationStateTests()
    {
        section("Simulace oddelena od kresleni (Engine-19)");
        SimulationTest::testConcept();
        SimulationTest::testPublish();
        SimulationTest::testNoHeap();
        SimulationTest::testOutOfMemory();
        SimulationTest::testFixedState();
        SimulationTest::testFrame();
    }

}
