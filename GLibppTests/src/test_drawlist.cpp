// Prehrani draw listu a slucovani do davek (backlog Test-6):
// Render::submitDrawList, funkce vytazena z Rendereru.
//
// Testuje se proti FALESNEMU zarizeni, ktere nic nekresli a jen zapisuje, co
// po nem kdo chtel a jaky stav pri tom videlo. Ocekavani se stavi nezavisle
// (trida Script), ne kopii testovane funkce.
//
// Testuje se KONTRAKT z DrawListSubmit.h. Zamerne se nefixuje to, co kontrakt
// neslibuje: poradi instanci uvnitr davky, zda osamoceny draw jde pres
// drawMesh nebo jako davka o jedne polozce, ani zda neplatny handle uprostred
// useku davku rozdeli.

#include "TestRunner.h"

#include <cstdint>
#include "Viewport.h"
#include "DeviceContext.h"
#include "DrawCommand.h"
#include "DrawListSubmit.h"
#include "MeshFactory.h"
#include "ResourceManager.h"
#include "StableRegistry.h"

#include <cmath>
#include <string>
#include <vector>

using namespace GLibpp;
using Assets::MeshHandle;
using Assets::MeshInstanceHandle;
using Assets::TextureHandle;
using Render::Color;
using Render::FragmentShaderId;
using Render::MeshDrawItem;
using Render::Viewport;

namespace {

    bool sameMtx(const Mtx4& a, const Mtx4& b)
    {
        for (int i = 0; i < 16; ++i)
            if (std::fabs(a.data[i] - b.data[i]) > 1e-5f) return false;
        return true;
    }

    bool sameColor(const Color& a, const Color& b)
    {
        return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
    }

    // ---- falesne zarizeni ----

    struct FakeTarget {};

    struct FakeDevice {

        using TargetRegistry = Core::StableRegistry<FakeTarget>;
        using TargetHandle = TargetRegistry::Handle;
        static constexpr TargetHandle TARGET_INVALID = TargetRegistry::INVALID;
        using Context = Render::DeviceContext<FakeDevice>;

        // stav pruchodu, jak ho zarizeni videlo v okamziku volani
        struct State {
            FragmentShaderId shader = FragmentShaderId::Lambert;
            TextureHandle texture = Assets::TEXTURE_HANDLE_INVALID;
            TargetHandle framebuffer = TARGET_INVALID;
            TargetHandle depthbuffer = TARGET_INVALID;
            Viewport viewport = { 0, 0, 0, 0 };
            Mtx4 viewProjection = Mtx4::Identity();
            Color clearColor = Color::Black();
        };

        struct Call {
            enum class Type { Mesh, Axis, Clear };
            Type type = Type::Mesh;
            MeshHandle mesh = Assets::MESH_HANDLE_INVALID;
            bool wired = false;
            std::vector<MeshDrawItem> items;
            Mtx4 axisWorld = Mtx4::Identity();
            State state;
        };

        std::vector<Call> calls;

        static State snapshot(const Context& ctx)
        {
            State s;
            s.shader = ctx.fragmentShader;
            s.texture = ctx.texture;
            s.framebuffer = ctx.framebufferHandle;
            s.depthbuffer = ctx.depthbufferHandle;
            s.viewport = ctx.getViewport();
            s.viewProjection = ctx.getViewProjection();
            s.clearColor = ctx.clearColor;
            return s;
        }

        void drawMesh(const Context& ctx, MeshHandle h, const Mtx4& transform, const Color& color, bool wired)
        {
            Call c;
            c.type = Call::Type::Mesh; c.mesh = h; c.wired = wired;
            c.items.push_back(MeshDrawItem{ transform, color });
            c.state = snapshot(ctx);
            calls.push_back(c);
        }

        void drawMeshBatch(const Context& ctx, MeshHandle h, const MeshDrawItem* items, uint32_t count, bool wired)
        {
            Call c;
            c.type = Call::Type::Mesh; c.mesh = h; c.wired = wired;
            c.items.assign(items, items + count);
            c.state = snapshot(ctx);
            calls.push_back(c);
        }

        void drawAxis(const Context& ctx, const Mtx4& world)
        {
            Call c;
            c.type = Call::Type::Axis; c.axisWorld = world;
            c.state = snapshot(ctx);
            calls.push_back(c);
        }

        void clear(const Context& ctx)
        {
            Call c;
            c.type = Call::Type::Clear;
            c.state = snapshot(ctx);
            calls.push_back(c);
        }
    };

    using State = FakeDevice::State;
    using Call = FakeDevice::Call;
    using TargetHandle = FakeDevice::TargetHandle;

    bool sameState(const State& a, const State& b)
    {
        return a.shader == b.shader
            && a.texture == b.texture
            && a.framebuffer == b.framebuffer
            && a.depthbuffer == b.depthbuffer
            && a.viewport.x == b.viewport.x && a.viewport.y == b.viewport.y
            && a.viewport.width == b.viewport.width && a.viewport.height == b.viewport.height
            && sameMtx(a.viewProjection, b.viewProjection)
            && sameColor(a.clearColor, b.clearColor);
    }

    // ---- assety pro testy ----

    // lokalni transformace instance: posun i rotace, aby zalezelo na poradi nasobeni
    Mtx4 localOf(int i)
    {
        return Mtx4::Identity().translate(3.0f + i, 2.0f, 1.0f).rotateY(0.7f + 0.1f * i);
    }

    // world matice k-teho drawu - kazda jina, aby sly instance rozlisit
    Mtx4 worldOf(int k)
    {
        return Mtx4::Identity().translate(10.0f * k + 1.0f, 0.5f, -2.0f).rotateY(0.3f);
    }

    struct World {
        Assets::ResourceManager res;

        MeshHandle meshA, meshB;
        MeshInstanceHandle a[3];        // plnene instance meshe A, kazda jine barvy
        MeshInstanceHandle b[2];        // plnene instance meshe B
        MeshInstanceHandle aWire;       // drateny model meshe A
        MeshInstanceHandle bWire;

        // dve instance, jejichz meshe sdili slot registru a lisi se jen generaci
        MeshHandle meshStale, meshReused;
        MeshInstanceHandle staleInst, reusedInst;

        World()
        {
            meshA = res.meshRegister(Geometry::MeshFactory::CreateTriangle());
            meshB = res.meshRegister(Geometry::MeshFactory::CreateQuad());

            meshStale = res.meshRegister(Geometry::MeshFactory::CreateTriangle());
            staleInst = res.meshInstanceRegister(meshStale, localOf(7), Color(70, 70, 70), false);
            res.meshRemove(meshStale);
            meshReused = res.meshRegister(Geometry::MeshFactory::CreateTriangle());
            reusedInst = res.meshInstanceRegister(meshReused, localOf(8), Color(80, 80, 80), false);

            for (int i = 0; i < 3; ++i)
                a[i] = res.meshInstanceRegister(meshA, localOf(i), Color(static_cast<uint8_t>(10 + i), 20, 30), false);
            for (int i = 0; i < 2; ++i)
                b[i] = res.meshInstanceRegister(meshB, localOf(3 + i), Color(40, static_cast<uint8_t>(50 + i), 60), false);
            aWire = res.meshInstanceRegister(meshA, localOf(5), Color(200, 0, 0), true);
            bWire = res.meshInstanceRegister(meshB, localOf(6), Color(0, 200, 0), true);

            res.freeze();
        }
    };

    const TargetHandle kFb{ 0, 0 };
    const TargetHandle kDepth{ 1, 0 };
    const TargetHandle kOtherFb{ 2, 0 };

    // ---- scenar: plni skutecny DrawList a soucasne stavi ocekavani ----

    struct Event {
        enum class Type { Draw, Axis, Clear };
        Type type = Type::Draw;
        MeshHandle mesh = Assets::MESH_HANDLE_INVALID;
        bool wired = false;
        Mtx4 transform = Mtx4::Identity();   // Draw: world * local; Axis: world
        Color color = Color::Black();
        State state;                         // stav nastaveny PRED timto commandem

        // Cislo useku: zvysi se s kazdym commandem, ktery neni DrawMesh, a s
        // kazdym neplatnym DrawMesh. Dva drawy tehoz useku nic nedeli.
        int segment = 0;
    };

    class Script {

    public:

        static constexpr size_t kCapacity = 512;

        Render::DrawList<FakeDevice, kCapacity> list;
        std::vector<Event> events;

        explicit Script(const World& world) : world(world)
        {
            // vychozi stav cisteho kontextu, se kterym se scenar prehrava
            state = FakeDevice::snapshot(FakeDevice::Context{});
        }

        void mesh(int k, MeshInstanceHandle h)
        {
            const Mtx4 w = worldOf(k);
            list.drawMesh(w, h);

            if (!world.res.meshInstanceIsValid(h)) { ++segment; return; }

            const Geometry::MeshInstance& inst = world.res.meshInstanceGet(h);
            Event e;
            e.type = Event::Type::Draw;
            e.mesh = inst.mesh; e.wired = inst.wireframe;
            e.transform = w * inst.localTransform; e.color = inst.color;
            e.state = state; e.segment = segment;
            events.push_back(e);
        }

        void axis(int k)
        {
            ++segment;
            const Mtx4 w = worldOf(k);
            list.drawAxis(w);
            Event e;
            e.type = Event::Type::Axis; e.transform = w; e.state = state; e.segment = segment;
            events.push_back(e);
        }

        void clear(const Color& color)
        {
            ++segment;
            list.clear(color);
            state.clearColor = color;
            Event e;
            e.type = Event::Type::Clear; e.state = state; e.segment = segment;
            events.push_back(e);
        }

        // sloupcova konvence: bod se transformuje jako projection * view * model
        void setView(const Mtx4& m) { ++segment; list.setView(m); view = m; state.viewProjection = projection * view; }
        void setProjection(const Mtx4& m) { ++segment; list.setProjection(m); projection = m; state.viewProjection = projection * view; }
        void setViewport(const Viewport& v) { ++segment; list.setViewport(v); state.viewport = v; }
        void setFramebuffer(TargetHandle t) { ++segment; list.setFramebuffer(t); state.framebuffer = t; }
        void setDepthbuffer(TargetHandle t) { ++segment; list.setDepthbuffer(t); state.depthbuffer = t; }
        void setShader(FragmentShaderId s) { ++segment; list.setShader(s); state.shader = s; }
        void setTexture(TextureHandle t) { ++segment; list.setTexture(t); state.texture = t; }

        // bezny zacatek pruchodu: targety vcetne hloubky, tedy podminky pro slucovani
        void beginPassWithDepth()
        {
            setFramebuffer(kFb);
            setDepthbuffer(kDepth);
        }

    private:

        const World& world;
        State state;
        Mtx4 view = Mtx4::Identity();
        Mtx4 projection = Mtx4::Identity();
        int segment = 0;
    };

    // ---- prehrani a porovnani ----

    struct Played {
        FakeDevice device;
        std::string problem;            // prazdne = zarizeni dostalo presne to, co melo
        std::vector<size_t> meshCalls;  // pocty instanci v jednotlivych volanich kresleni meshe
    };

    // Projde zaznam zarizeni proti ocekavani. Volani kresleni meshe s n
    // instancemi musi pokryt n PO SOBE JDOUCICH ocekavanych drawu; uvnitr
    // volani se instance paruji bez ohledu na poradi.
    std::string compare(const std::vector<Event>& events, const FakeDevice& device)
    {
        size_t e = 0;
        for (size_t c = 0; c < device.calls.size(); ++c)
        {
            const Call& call = device.calls[c];
            const std::string where = "volani " + std::to_string(c) + ": ";

            if (call.type == Call::Type::Mesh)
            {
                const size_t n = call.items.size();
                if (n == 0) return where + "davka bez instanci";
                if (e + n > events.size()) return where + "vic instanci, nez bylo commandu";
                if (call.wired && n != 1) return where + "drateny model v davce";
                if (n > 1 && call.state.depthbuffer == FakeDevice::TARGET_INVALID)
                    return where + "davka bez nastaveneho depth bufferu";

                std::vector<bool> used(n, false);
                for (size_t k = 0; k < n; ++k)
                {
                    const Event& x = events[e + k];
                    if (x.type != Event::Type::Draw) return where + "davka presahla pres jiny command nez DrawMesh";
                    if (!(x.mesh == call.mesh)) return where + "instance jineho meshe";
                    if (x.wired != call.wired) return where + "nesouhlasi priznak drateneho modelu";
                    if (!sameState(x.state, call.state)) return where + "kresleni videlo jiny stav, nez byl nastaven";

                    bool found = false;
                    for (size_t j = 0; j < n && !found; ++j)
                    {
                        if (used[j]) continue;
                        if (sameMtx(call.items[j].transform, x.transform) && sameColor(call.items[j].color, x.color))
                        {
                            used[j] = true;
                            found = true;
                        }
                    }
                    if (!found) return where + "chybi instance se spravnou transformaci a barvou";
                }
                e += n;
                continue;
            }

            if (e >= events.size()) return where + "volani navic";
            const Event& x = events[e];

            if (call.type == Call::Type::Axis)
            {
                if (x.type != Event::Type::Axis) return where + "osy mimo poradi";
                if (!sameMtx(call.axisWorld, x.transform)) return where + "osy s jinou transformaci";
            }
            else
            {
                if (x.type != Event::Type::Clear) return where + "clear mimo poradi";
            }
            if (!sameState(x.state, call.state)) return where + "volani videlo jiny stav, nez byl nastaven";
            ++e;
        }

        if (e != events.size())
            return "nevykresleno " + std::to_string(events.size() - e) + " z " + std::to_string(events.size()) + " commandu";
        return "";
    }

    // prehraje scenar pres testovanou funkci; arena ma za koncem hlidany okraj
    Played play(const World& world, const Script& script, size_t arenaCapacity = Script::kCapacity)
    {
        const size_t kGuard = 32;
        const MeshDrawItem sentinel{ Mtx4::Identity(), Color(1, 2, 3, 4) };
        std::vector<MeshDrawItem> arena(arenaCapacity + kGuard, sentinel);

        Played p;
        FakeDevice::Context ctx;
        Render::submitDrawList(p.device, ctx, script.list.begin(), script.list.end(),
                               world.res, arena.data(), arenaCapacity);

        p.problem = compare(script.events, p.device);
        for (size_t i = arenaCapacity; i < arena.size(); ++i)
            if (!sameColor(arena[i].color, sentinel.color)) { p.problem = "zapis za konec areny davky"; break; }

        for (const Call& c : p.device.calls)
            if (c.type == Call::Type::Mesh) p.meshCalls.push_back(c.items.size());
        return p;
    }

    bool sizesAre(const Played& p, std::initializer_list<size_t> expected)
    {
        return p.meshCalls == std::vector<size_t>(expected);
    }

    std::string sizesText(const Played& p)
    {
        std::string s = "[";
        for (size_t i = 0; i < p.meshCalls.size(); ++i) s += (i ? "," : "") + std::to_string(p.meshCalls[i]);
        return s + "]";
    }

    // ok = zarizeni dostalo presne to, co scenar predepsal
    void checkPlayed(const Played& p, const std::string& what)
    {
        GLibppTests::check(p.problem.empty(), what + (p.problem.empty() ? "" : " (" + p.problem + ")"));
    }

    // ---- testy ----

    void testMerging()
    {
        using GLibppTests::check;
        World w;

        {
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, w.a[0]); s.mesh(1, w.a[1]); s.mesh(2, w.a[2]); s.mesh(3, w.a[0]);
            const Played p = play(w, s);
            checkPlayed(p, "davky: ctyri plnene instance tehoz meshe se vykresli spravne");
            check(sizesAre(p, { 4 }), "davky: ... a to jednim volanim zarizeni " + sizesText(p));
        }
        {
            // ruzne barvy a ruzne lokalni transformace davku nedeli - klicem je jen mesh
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, w.a[0]); s.mesh(1, w.a[1]);
            s.mesh(2, w.b[0]); s.mesh(3, w.b[1]);
            s.mesh(4, w.a[2]);
            const Played p = play(w, s);
            checkPlayed(p, "davky: zmena meshe - kazda instance ma svou transformaci, barvu a mesh");
            check(sizesAre(p, { 2, 2, 1 }), "davky: zmena meshe davku ukonci " + sizesText(p));
        }
        {
            // meshe ve stejnem slotu registru, lisi se jen generaci handlu
            const bool precondition = w.meshStale.index == w.meshReused.index
                && w.meshStale.generation != w.meshReused.generation;
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, w.staleInst); s.mesh(1, w.reusedInst);
            const Played p = play(w, s);
            check(precondition, "davky (generace): predpoklad testu - dva meshe sdili slot a lisi se generaci");
            checkPlayed(p, "davky (generace): instance meshu ze stejneho slotu se nespoji do jedne davky");
        }
    }

    void testRunBoundaries()
    {
        using GLibppTests::check;
        World w;

        {
            Script s(w);
            s.beginPassWithDepth();
            s.setShader(FragmentShaderId::Solid);
            s.mesh(0, w.a[0]); s.mesh(1, w.a[1]);
            s.setShader(FragmentShaderId::Textured);
            s.mesh(2, w.a[2]); s.mesh(3, w.a[0]);
            const Played p = play(w, s);
            checkPlayed(p, "hranice useku: draw pred SetShader vidi stary shader, draw za nim novy");
            check(sizesAre(p, { 2, 2 }), "hranice useku: SetShader davku rozdeli " + sizesText(p));
        }
        {
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, w.a[0]); s.mesh(1, w.a[1]);
            s.setTexture(TextureHandle{ 3, 1 });
            s.mesh(2, w.a[0]); s.mesh(3, w.a[1]);
            s.axis(4);
            s.mesh(5, w.a[0]); s.mesh(6, w.a[1]);
            s.clear(Color(9, 8, 7));
            s.mesh(7, w.a[0]); s.mesh(8, w.a[1]);
            const Played p = play(w, s);
            checkPlayed(p, "hranice useku: SetTexture, DrawAxis a Clear zustavaji na svem miste v poradi");
            check(sizesAre(p, { 2, 2, 2, 2 }), "hranice useku: kazdy z nich davku rozdeli " + sizesText(p));
        }
    }

    void testWireframe()
    {
        using GLibppTests::check;
        World w;

        {
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, w.aWire); s.mesh(1, w.aWire); s.mesh(2, w.aWire);
            const Played p = play(w, s);
            checkPlayed(p, "drateny model: kazdy se kresli zvlast, jako drateny a v poradi");
            check(sizesAre(p, { 1, 1, 1 }), "drateny model: tri draty = tri volani " + sizesText(p));
        }
        {
            // drat mezi dvema plnymi instancemi tehoz meshe: poradi je nosne
            // (drat hloubku ignoruje), takze se pres nej slucovat nesmi
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, w.a[0]); s.mesh(1, w.aWire); s.mesh(2, w.a[1]);
            const Played p = play(w, s);
            checkPlayed(p, "drateny model: uprostred useku zustane na svem miste a neslouci se s plnymi");
            check(sizesAre(p, { 1, 1, 1 }), "drateny model: plny, drat, plny = tri volani " + sizesText(p));
        }
        {
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, w.a[0]); s.mesh(1, w.a[1]); s.mesh(2, w.bWire); s.mesh(3, w.b[0]); s.mesh(4, w.b[1]);
            const Played p = play(w, s);
            checkPlayed(p, "drateny model: davky pred nim a za nim zustavaji spravne");
            check(sizesAre(p, { 2, 1, 2 }), "drateny model: davka, drat, davka " + sizesText(p));
        }
    }

    void testNoDepth()
    {
        using GLibppTests::check;
        World w;

        {
            // bez hloubky rozhoduje o vysledku poradi kresleni - neslucuje se nic
            Script s(w);
            s.setFramebuffer(kFb);
            s.mesh(0, w.a[0]); s.mesh(1, w.a[1]); s.mesh(2, w.a[2]);
            const Played p = play(w, s);
            checkPlayed(p, "bez depth bufferu: instance se kresli spravne a v poradi");
            check(sizesAre(p, { 1, 1, 1 }), "bez depth bufferu: neslucuje se " + sizesText(p));
        }
        {
            // hloubka odpojena uprostred pruchodu
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, w.a[0]); s.mesh(1, w.a[1]);
            s.setDepthbuffer(FakeDevice::TARGET_INVALID);
            s.mesh(2, w.a[0]); s.mesh(3, w.a[1]);
            s.setDepthbuffer(kDepth);
            s.mesh(4, w.a[0]); s.mesh(5, w.a[1]);
            const Played p = play(w, s);
            checkPlayed(p, "depth buffer: odpojeni a opetovne pripojeni vidi kazdy draw spravne");
            check(sizesAre(p, { 2, 1, 1, 2 }), "depth buffer: slucuje se jen tam, kde je pripojeny " + sizesText(p));
        }
    }

    void testInvalidHandles()
    {
        using GLibppTests::check;
        World w;

        const MeshInstanceHandle never{};                           // vychozi = neplatny
        const MeshInstanceHandle wrongGen{ w.a[0].index, w.a[0].generation + 1 };

        {
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, never); s.mesh(1, wrongGen);
            const Played p = play(w, s);
            check(p.problem.empty() && p.device.calls.empty(),
                "neplatny handle: sam o sobe nevyvola zadne volani zarizeni");
        }
        {
            // na zacatku, uprostred i na konci useku
            Script s(w);
            s.beginPassWithDepth();
            s.mesh(0, never); s.mesh(1, w.a[0]); s.mesh(2, wrongGen); s.mesh(3, w.a[1]); s.mesh(4, w.a[2]); s.mesh(5, never);
            s.setShader(FragmentShaderId::Solid);
            s.mesh(6, w.aWire); s.mesh(7, never); s.mesh(8, w.aWire);
            const Played p = play(w, s);
            checkPlayed(p, "neplatny handle: preskoci se a vsechny platne instance kolem nej se vykresli prave jednou");
        }
    }

    void testState()
    {
        using GLibppTests::check;
        World w;

        // view a projekce, ktere spolu nekomutuji
        const Mtx4 view = Mtx4::Identity().translate(1.0f, 2.0f, 3.0f).rotateY(0.4f);
        const Mtx4 projection = Mtx4::Perspective(0.9f, 4.0f / 3.0f, 0.1f, 100.0f);
        const Mtx4 view2 = Mtx4::Identity().translate(-4.0f, 0.0f, 9.0f).rotateY(-1.1f);

        Script s(w);
        s.setFramebuffer(kFb);
        s.setDepthbuffer(kDepth);
        s.setView(view);
        s.setProjection(projection);
        s.setViewport(Viewport{ 0, 0, 640, 480 });
        s.clear(Color(10, 20, 30));
        s.setShader(FragmentShaderId::TexturedLit);
        s.setTexture(TextureHandle{ 5, 2 });
        s.mesh(0, w.a[0]);
        s.axis(1);

        // zmena kazde casti stavu zvlast, po kazde jeden draw
        s.setView(view2);                          s.mesh(2, w.a[0]);
        s.setViewport(Viewport{ 8, 16, 320, 200 }); s.mesh(3, w.b[0]);
        s.setFramebuffer(kOtherFb);                s.mesh(4, w.a[1]);
        s.setTexture(Assets::TEXTURE_HANDLE_INVALID); s.mesh(5, w.aWire);
        s.setShader(FragmentShaderId::UvDebug);    s.mesh(6, w.b[1]);
        s.clear(Color(200, 100, 50));              s.axis(7);

        const Played p = play(w, s);
        checkPlayed(p, "stav: kazde kresleni i clear vidi presne stav nastaveny pred nim");

        // nezavisle na Scriptu: projekce * view, ne naopak
        bool vpOk = false;
        for (const Call& c : p.device.calls)
            if (c.type == Call::Type::Mesh) { vpOk = sameMtx(c.state.viewProjection, projection * view); break; }
        check(vpOk, "stav: prvni draw vidi matici projection * view");

        bool clearOk = false;
        for (const Call& c : p.device.calls)
            if (c.type == Call::Type::Clear) { clearOk = sameColor(c.state.clearColor, Color(10, 20, 30)); break; }
        check(clearOk, "stav: Clear maze barvou ze sveho commandu");
    }

    void testArena()
    {
        using GLibppTests::check;
        World w;

        Script s(w);
        s.beginPassWithDepth();
        for (int k = 0; k < 8; ++k) s.mesh(k, w.a[k % 3]);

        {
            const Played p = play(w, s, 3);
            bool fits = true;
            for (const size_t n : p.meshCalls) fits = fits && n <= 3;
            checkPlayed(p, "arena: usek delsi nez arena se vykresli cely a nezapise se za jeji konec");
            check(fits && p.meshCalls.size() < 8,
                "arena: zadna davka neni vetsi nez arena a porad se slucuje " + sizesText(p));
        }
        {
            const Played p = play(w, s, 0);
            checkPlayed(p, "arena: s prazdnou arenou se vsechno vykresli po jednom");
        }
    }

    // Nahodne scenare: cokoli se da poskladat z commandu, musi zarizeni dostat
    // spravne - a plnene instance tehoz meshe, ktere nic nedeli, slouceny.
    struct Lcg {
        uint32_t state;
        uint32_t next(uint32_t n) { state = state * 1664525u + 1013904223u; return (state >> 8) % n; }
    };

    // dve po sobe jdouci volani, ktera mela byt jednou davkou
    int missedMerges(const std::vector<Event>& events, const FakeDevice& device)
    {
        int missed = 0;
        size_t e = 0;
        const Call* prev = nullptr;
        size_t prevLast = 0;

        for (const Call& call : device.calls)
        {
            const size_t n = (call.type == Call::Type::Mesh) ? call.items.size() : 1;
            if (e + n > events.size()) return -1;

            if (call.type == Call::Type::Mesh && prev && prev->type == Call::Type::Mesh
                && !call.wired && !prev->wired
                && call.mesh == prev->mesh
                && !(call.state.depthbuffer == FakeDevice::TARGET_INVALID)
                && events[prevLast].segment == events[e].segment)
            {
                ++missed;
            }

            prev = &call;
            prevLast = e + n - 1;
            e += n;
        }
        return missed;
    }

    void testRandom()
    {
        using GLibppTests::check;
        World w;

        const MeshInstanceHandle pool[] = {
            w.a[0], w.a[1], w.a[2], w.a[0], w.a[1],      // plnene A casteji, at vznikaji useky
            w.b[0], w.b[1], w.b[0],
            w.aWire, w.bWire,
            MeshInstanceHandle{},
        };
        const size_t poolSize = sizeof(pool) / sizeof(pool[0]);

        int wrong = 0, missed = 0, batches = 0;
        std::string firstProblem;

        for (uint32_t seed = 1; seed <= 300; ++seed)
        {
            Lcg rng{ seed * 2654435761u };
            Script s(w);
            s.setFramebuffer(kFb);
            if (rng.next(8) != 0) s.setDepthbuffer(kDepth);

            for (int k = 0; k < 200; ++k)
            {
                const uint32_t roll = rng.next(100);
                if (roll < 78) s.mesh(k, pool[rng.next(static_cast<uint32_t>(poolSize))]);
                else if (roll < 82) s.setShader(rng.next(2) ? FragmentShaderId::Solid : FragmentShaderId::Lambert);
                else if (roll < 85) s.setTexture(TextureHandle{ rng.next(4), 0 });
                else if (roll < 88) s.axis(k);
                else if (roll < 90) s.clear(Color(static_cast<uint8_t>(rng.next(255)), 0, 0));
                else if (roll < 93) s.setView(worldOf(static_cast<int>(rng.next(50))));
                else if (roll < 95) s.setProjection(Mtx4::Perspective(0.5f + 0.1f * rng.next(5), 1.5f, 0.1f, 50.0f));
                else if (roll < 97) s.setViewport(Viewport{ 0, 0, 100 + rng.next(500), 100 + rng.next(500) });
                else if (roll < 98) s.setFramebuffer(rng.next(2) ? kFb : kOtherFb);
                else s.setDepthbuffer(rng.next(3) ? kDepth : FakeDevice::TARGET_INVALID);
            }

            const Played p = play(w, s);
            if (!p.problem.empty()) {
                ++wrong;
                if (firstProblem.empty()) firstProblem = "seed " + std::to_string(seed) + ": " + p.problem;
            }
            else {
                const int m = missedMerges(s.events, p.device);
                if (m != 0) ++missed;
            }
            for (const size_t n : p.meshCalls) if (n > 1) ++batches;
        }

        check(wrong == 0, "nahodne scenare (300): zarizeni dostalo vzdy presne to, co seznam predepsal"
            + (firstProblem.empty() ? std::string() : " (" + firstProblem + ")"));
        check(missed == 0, "nahodne scenare: zadne dva sousedni drawy tehoz meshe nezustaly zbytecne zvlast (scenaru: "
            + std::to_string(missed) + ")");
        check(batches > 1000, "nahodne scenare: test neni plany - davek vzniklo " + std::to_string(batches));
    }
}

namespace GLibppTests {

    void runDrawListTests()
    {
        section("Draw list: slucovani do davek");
        testMerging();
        testRunBoundaries();
        testWireframe();
        testNoDepth();

        section("Draw list: prehrani a stav");
        testInvalidHandles();
        testState();
        testArena();
        testRandom();
    }

}
