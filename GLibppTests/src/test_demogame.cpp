// Hra jako typ pro Renderer (backlog Engine-3).
//
// 1) Pozadavky na typ hry (koncept Render::DrawListSource): co musi typ mit,
//    aby s nim sel Renderer<Device, Game> prelozit, a ze typ, kteremu neco
//    chybi, koncept odmitne.
// 2) Stavba draw listu dema (DemoGame::buildDrawList). Do Engine-3 byla
//    soukromou metodou Rendereru a bez okna se neda zavolat; ted je to
//    samostatna funkce, takze jde zkontrolovat, co demo do snimku vydava.
//    Hlida se jen to, na cem neco stoji: ze se snimek ridi tim, co dostal od
//    Rendereru (targety, rozmer), ze se scenerie vydava souvisle a jen do
//    sveho poctu (jinak se neslouci do davek), ze se vejde do kapacity a ze
//    zachyceni snimku prijde az po vsem kresleni. Poradi a vyber objektu
//    sceny se nefixuje.
// 3) Krok logiky dema (DemoGame::update). Od Engine-5 je to metoda hry, ne
//    aplikace s oknem, takze jde zavolat primo: ESC pozada o ukonceni (vedle
//    zavreni okna jedina cesta, jak demo ukoncit) a plyn zrychluje - i pri
//    1000 Hz logiky (Chyba-7).
// Paprsek ICR (Chyba-6) se kresli jen v zatacce; fyzika auta a kamery je
// v test_car.cpp.

#include "TestRunner.h"

#include <cstdint>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "DemoGame.h"
#include "DrawCommand.h"
#include "DrawListSource.h"
#include "LogicSnapshot.h"
#include "StableRegistry.h"

using namespace GLibpp;
using Assets::MeshInstanceHandle;
using Assets::TextureHandle;
using GLibppTests::check;
using Core::Color;
using Render::FragmentShaderId;
using Render::Viewport;

namespace {

    using Frame = Render::FrameInfo;
    using Cmd = Render::DrawCommand;
    using Kind = Cmd::Kind;

    // ---- 1) typy pro koncept ----

    struct GoodState {
        float x = 0.0f;
        friend GoodState Slerp(const GoodState& a, const GoodState&, float) { return a; }
    };

    template <typename S>
    struct GameOf {
        using State = S;
        size_t drawListCapacity() const { return 4; }
        void buildDrawList(Render::DrawList&, const S&, const Frame&) const {}
    };

    struct NoSlerpState { float x = 0.0f; };

    struct HeapState {
        std::vector<int> items;
        friend HeapState Slerp(const HeapState& a, const HeapState&, float) { return a; }
    };

    // trivialne kopirovatelny, ale bez prirazeni - Renderer stav prirazuje
    struct NoAssignState {
        float x = 0.0f;
        NoAssignState() = default;
        NoAssignState(const NoAssignState&) = default;
        NoAssignState& operator=(const NoAssignState&) = delete;
        friend NoAssignState Slerp(const NoAssignState& a, const NoAssignState&, float) { return a; }
    };

    struct NoDefaultState {
        float x;
        explicit NoDefaultState(float v) : x(v) {}
        friend NoDefaultState Slerp(const NoDefaultState& a, const NoDefaultState&, float) { return a; }
    };

    struct NoCapacityGame {
        using State = GoodState;
        void buildDrawList(Render::DrawList&, const GoodState&, const Frame&) const {}
    };

    // kapacita, ktera neni const - Renderer drzi hru jako const
    struct MutatingCapacityGame {
        using State = GoodState;
        size_t drawListCapacity() { return 4; }
        void buildDrawList(Render::DrawList&, const GoodState&, const Frame&) const {}
    };

    // stavba, ktera si draw list bere hodnotou: plnila by kopii a seznam
    // Rendereru by zustal prazdny
    struct ByValueGame {
        using State = GoodState;
        size_t drawListCapacity() const { return 4; }
        void buildDrawList(Render::DrawList, const GoodState&, const Frame&) const {}
    };

    struct NoBuildGame {
        using State = GoodState;
        size_t drawListCapacity() const { return 4; }
    };

    // stavba draw listu, ktera meni hru - Renderer drzi hru jako const
    struct MutatingBuildGame {
        using State = GoodState;
        size_t drawListCapacity() const { return 4; }
        void buildDrawList(Render::DrawList&, const GoodState&, const Frame&) {}
    };

    void testConcept()
    {
        check(Render::DrawListSource<GameOf<GoodState>>,
            "typ hry: uplny typ (stav, interpolace, kapacita, stavba draw listu) vyhovuje");
        check(Render::DrawListSource<DemoGame>,
            "typ hry: demo vyhovuje");

        check(!Render::DrawListSource<GameOf<NoSlerpState>>,
            "typ hry: stav bez interpolace Slerp nevyhovuje");
        check(!Render::DrawListSource<GameOf<HeapState>>,
            "typ hry: stav, ktery neni trivialne kopirovatelny, nevyhovuje");
        check(!Render::DrawListSource<GameOf<NoDefaultState>>,
            "typ hry: stav bez vychoziho konstruktoru nevyhovuje");
        check(!Render::DrawListSource<GameOf<NoAssignState>>,
            "typ hry: stav, ktery nejde priradit, nevyhovuje");
        check(!Render::DrawListSource<GameOf<const GoodState>>,
            "typ hry: konstantni typ stavu nevyhovuje");
        check(!Render::DrawListSource<NoCapacityGame>,
            "typ hry: bez kapacity draw listu nevyhovuje");
        check(!Render::DrawListSource<MutatingCapacityGame>,
            "typ hry: kapacita draw listu, ktera neni const, nevyhovuje");
        check(!Render::DrawListSource<ByValueGame>,
            "typ hry: stavba, ktera si draw list bere hodnotou, nevyhovuje");
        check(!Render::DrawListSource<NoBuildGame>,
            "typ hry: bez stavby draw listu nevyhovuje");
        check(!Render::DrawListSource<MutatingBuildGame>,
            "typ hry: stavba draw listu, ktera neni const, nevyhovuje");

        check(std::is_trivially_copyable_v<Render::LogicSnapshot<Scene>>,
            "publikovany stav dema (scena + cas kroku) je trivialne kopirovatelny");
    }

    // ---- 2) stavba draw listu dema ----

    using List = Render::DrawList;

    const Render::TargetHandle kFramebuffer{ 7, 3 };
    const Render::TargetHandle kDepthbuffer{ 9, 1 };

    // draw list o kapacite, kterou si hra rekne (jako FramePipeline)
    std::unique_ptr<List> listFor(const DemoGame& game)
    {
        return std::make_unique<List>(game.drawListCapacity());
    }

    // demo s nejvetsim svetem: jeho kapacita pokryje i plna pole scenerie
    DemoGame largestWorld()
    {
        DemoGame game;
        game.world = WorldParams::ForScale(WorldParams::kScaleMax);
        return game;
    }

    const uint32_t kColumnBase = 100;
    const uint32_t kSceneryBase = 1000;

    MeshInstanceHandle inst(uint32_t i) { return MeshInstanceHandle{ i, 0 }; }

    // Scena se vsemi handly vyplnenymi. Pole sloupu a scenerie jsou vyplnena
    // CELA (i za poctem), aby bylo poznat, kdyby se kreslilo za pocet.
    Scene makeScene(uint32_t columns, uint32_t scenery)
    {
        Scene s;
        s.camera = demoCamera();

        SceneRenderables& r = s.renderables;
        r.gridWave = inst(1);   r.carBody = inst(2);   r.wheel = inst(3);
        r.icosphere = inst(4);  r.icrBeam = inst(5);   r.texPanel = inst(6);
        r.fbPanel = inst(7);    r.depthPanel = inst(8); r.fbPanelFrame = inst(9);
        r.church = inst(10);

        for (uint32_t i = 0; i < SceneRenderables::kColumnCapacity; ++i) r.columns[i] = inst(kColumnBase + i);
        for (uint32_t i = 0; i < SceneRenderables::kSceneryCapacity; ++i) r.scenery[i] = inst(kSceneryBase + i);
        r.columnCount = columns;
        r.sceneryCount = scenery;

        r.terrainTexture = TextureHandle{ 1, 0 };
        r.panelTexture = TextureHandle{ 2, 0 };
        r.fbTexture = TextureHandle{ 3, 0 };
        r.depthTexture = TextureHandle{ 4, 0 };

        // auto v zatacce: nejvetsi snimek - kresli se i paprsek ICR, ktery
        // pri rovne jizde chybi (pocty commandu a kapacita se meri na nem)
        s.car.steerFrontWheels(0.2f);
        return s;
    }

    bool sameMtx(const Mtx4& a, const Mtx4& b)
    {
        for (int i = 0; i < 16; ++i)
            if (std::fabs(a.data[i] - b.data[i]) > 1e-5f) return false;
        return true;
    }

    // command + shader a textura, ktere pro nej plati (nastavene pred nim)
    struct Step {
        const Cmd* cmd = nullptr;
        FragmentShaderId shader = FragmentShaderId::Lambert;
        TextureHandle texture = Assets::TEXTURE_HANDLE_INVALID;
    };

    std::vector<Step> stepsOf(const List& list)
    {
        std::vector<Step> steps;
        Step state;
        for (const Cmd* c = list.begin(); c != list.end(); ++c)
        {
            if (c->kind == Kind::SetShader) state.shader = c->shader.shader;
            if (c->kind == Kind::SetTexture) state.texture = c->texture.texture;
            Step s = state;
            s.cmd = c;
            steps.push_back(s);
        }
        return steps;
    }

    size_t count(const List& list, Kind kind)
    {
        size_t n = 0;
        for (const Cmd* c = list.begin(); c != list.end(); ++c) if (c->kind == kind) ++n;
        return n;
    }

    // index prvniho commandu daneho druhu; size() = neni
    size_t firstOf(const List& list, Kind kind)
    {
        size_t i = 0;
        for (const Cmd* c = list.begin(); c != list.end(); ++c, ++i) if (c->kind == kind) return i;
        return list.size();
    }

    // draw dane instance; nullptr = v seznamu neni
    const Step* drawOf(const std::vector<Step>& steps, MeshInstanceHandle h)
    {
        for (const Step& s : steps)
            if (s.cmd->kind == Kind::DrawMesh && s.cmd->drawMesh.instance == h) return &s;
        return nullptr;
    }

    // Jsou instance s indexy base .. base+n-1 vydane kazda prave jednou a
    // jako jeden souvisly usek DrawMesh commandu? A zadna s indexem >= base+n
    // (az do base+capacity)?
    std::string runProblem(const List& list, uint32_t base, uint32_t n, uint32_t capacity)
    {
        std::vector<int> seen(capacity, 0);
        size_t first = list.size(), last = 0, i = 0;
        for (const Cmd* c = list.begin(); c != list.end(); ++c, ++i)
        {
            if (c->kind != Kind::DrawMesh) continue;
            const uint32_t index = c->drawMesh.instance.index;
            if (index < base || index >= base + capacity) continue;
            ++seen[index - base];
            if (i < first) first = i;
            last = i;
        }
        for (uint32_t k = 0; k < capacity; ++k)
        {
            if (k < n && seen[k] != 1) return "instance " + std::to_string(k) + " vydana " + std::to_string(seen[k]) + "x";
            if (k >= n && seen[k] != 0) return "vydana instance " + std::to_string(k) + " za poctem " + std::to_string(n);
        }
        if (n > 0 && last - first + 1 != n) return "usek neni souvisly (" + std::to_string(last - first + 1) + " commandu pro " + std::to_string(n) + " instanci)";
        return "";
    }

    void testFrameSetup()
    {
        DemoGame game;
        game.clearGray = 0.25f;

        const Scene scene = makeScene(4, 6);
        const Mtx4 view = scene.camera.calculateViewMatrix();

        for (const Viewport viewport : { Viewport{ 0, 0, 800, 600 }, Viewport{ 0, 0, 300, 600 } })
        {
            const std::string tag = "stavba snimku dema (" + std::to_string(viewport.width) + "x" + std::to_string(viewport.height) + "): ";

            auto list = listFor(game);
            game.buildDrawList(*list, scene, Frame{ kFramebuffer, kDepthbuffer, viewport });

            // prvni kresleni nebo clear: vsechno nastaveni snimku musi byt pred nim
            size_t firstUse = list->size();
            for (const Kind k : { Kind::Clear, Kind::DrawMesh, Kind::DrawAxis })
                firstUse = (std::min)(firstUse, firstOf(*list, k));

            const size_t fb = firstOf(*list, Kind::SetFramebuffer);
            const size_t depth = firstOf(*list, Kind::SetDepthbuffer);
            const size_t vp = firstOf(*list, Kind::SetViewport);
            const size_t v = firstOf(*list, Kind::SetView);
            const size_t p = firstOf(*list, Kind::SetProjection);
            const bool all = fb < firstUse && depth < firstUse && vp < firstUse && v < firstUse && p < firstUse;
            check(all, tag + "targety, viewport, view i projekce se nastavi pred prvnim kreslenim a clearem");
            if (!all) continue;

            const Cmd* c = list->begin();
            check(c[fb].target.target == kFramebuffer && c[depth].target.target == kDepthbuffer,
                tag + "kresli se do targetu, ktere predal Renderer");
            check(c[vp].viewport.viewport.x == viewport.x && c[vp].viewport.viewport.y == viewport.y
                && c[vp].viewport.viewport.width == viewport.width && c[vp].viewport.viewport.height == viewport.height,
                tag + "viewport je ten, ktery predal Renderer");
            check(sameMtx(c[v].matrix.matrix, view), tag + "view matice je z kamery sceny");

            const Mtx4 projection = Mtx4::Perspective(scene.camera.fovRad,
                float(viewport.width) / float(viewport.height), scene.camera.nearZ, scene.camera.farZ);
            check(sameMtx(c[p].matrix.matrix, projection), tag + "pomer stran projekce odpovida rozmeru obrazu");

            const size_t clear = firstOf(*list, Kind::Clear);
            const Color expected = Color::Grayscale(0.25f);
            check(clear < list->size() && c[clear].clear.color.r == expected.r && c[clear].clear.color.g == expected.g
                && c[clear].clear.color.b == expected.b,
                tag + "pozadi ma odstin z nastaveni hry");
        }
    }

    void testSceneryAndCapacity()
    {
        const DemoGame game = largestWorld();
        const Frame frame{ kFramebuffer, kDepthbuffer, Viewport{ 0, 0, 800, 600 } };
        const uint32_t columnCapacity = uint32_t(SceneRenderables::kColumnCapacity);
        const uint32_t sceneryCapacity = uint32_t(SceneRenderables::kSceneryCapacity);

        // prazdna scenerie: kolik commandu ma snimek bez sloupu a scenerie
        auto empty = listFor(game);
        game.buildDrawList(*empty, makeScene(0, 0), frame);
        const size_t base = empty->size();
        check(runProblem(*empty, kColumnBase, 0, columnCapacity).empty()
            && runProblem(*empty, kSceneryBase, 0, sceneryCapacity).empty(),
            "scenerie dema: s nulovym poctem se zadny sloup ani objekt scenerie nevyda");

        // castecne obsazena pole: kresli se jen do poctu a souvisle
        {
            auto list = listFor(game);
            game.buildDrawList(*list, makeScene(5, 17), frame);
            const std::string columns = runProblem(*list, kColumnBase, 5, columnCapacity);
            const std::string scenery = runProblem(*list, kSceneryBase, 17, sceneryCapacity);
            check(columns.empty(), "scenerie dema: sloupy se vydaji jen do sveho poctu, kazdy jednou a souvisle"
                + (columns.empty() ? std::string() : " (" + columns + ")"));
            check(scenery.empty(), "scenerie dema: objekty scenerie se vydaji jen do sveho poctu, kazdy jednou a souvisle"
                + (scenery.empty() ? std::string() : " (" + scenery + ")"));
            check(list->size() == base + 5 + 17, "scenerie dema: kazda instance je prave jeden command navic ("
                + std::to_string(list->size()) + " proti " + std::to_string(base + 22) + ")");
        }

        // Kapacita draw listu (drawListCapacity) se ridi skutecnym meritkem
        // sveta. Pro kazde meritko se snimek se vsemi sloupy a celou
        // scenerii toho meritka musi vejit a nic se nesmi zahodit.
        for (uint32_t scale = 1; scale <= WorldParams::kScaleMax; ++scale)
        {
            DemoGame sized;
            sized.world = WorldParams::ForScale(scale);
            const uint32_t columns = uint32_t(sized.world.columnCount);
            const uint32_t scenery = uint32_t(sized.world.sceneryCount);
            const std::string tag = "kapacita draw listu dema (meritko " + std::to_string(scale) + "): ";

            const size_t needed = base + columns + scenery;
            const bool fits = needed <= sized.drawListCapacity();
            check(fits, tag + "pokryje cely svet (potreba " + std::to_string(needed)
                + ", kapacita " + std::to_string(sized.drawListCapacity()) + ")");
            if (!fits) continue; // plny seznam by v Debug skoncil assertem

            auto list = listFor(sized);
            sized.buildDrawList(*list, makeScene(columns, scenery), frame);
            check(list->size() == needed
                && runProblem(*list, kColumnBase, columns, columnCapacity).empty()
                && runProblem(*list, kSceneryBase, scenery, sceneryCapacity).empty(),
                tag + "vyda se vsechno a nic se nezahodi");
        }
    }

    void testPassesAndCapture()
    {
        DemoGame game;
        game.panelShader = FragmentShaderId::Solid;
        game.capturePanelShader = FragmentShaderId::UvDebug;

        const Scene scene = makeScene(3, 3);
        const SceneRenderables& r = scene.renderables;

        auto list = listFor(game);
        game.buildDrawList(*list, scene, Frame{ kFramebuffer, kDepthbuffer, Viewport{ 0, 0, 800, 600 } });
        const std::vector<Step> steps = stepsOf(*list);

        // panely: kazdy se kresli se svou texturou a shaderem z nastaveni hry
        const Step* terrain = drawOf(steps, r.gridWave);
        const Step* asset = drawOf(steps, r.texPanel);
        const Step* mirror = drawOf(steps, r.fbPanel);
        const Step* depth = drawOf(steps, r.depthPanel);
        check(terrain && terrain->texture == r.terrainTexture && terrain->shader == FragmentShaderId::TexturedLit,
            "pruchody dema: teren se kresli se svou texturou osvetlenym shaderem");
        check(asset && asset->texture == r.panelTexture && asset->shader == FragmentShaderId::Solid,
            "pruchody dema: panel s obrazkem pouziva svou texturu a shader panelu z nastaveni");
        check(mirror && mirror->texture == r.fbTexture && mirror->shader == FragmentShaderId::UvDebug,
            "pruchody dema: zrcadlo pouziva texturu zachyceneho obrazu a shader capture panelu z nastaveni");
        check(depth && depth->texture == r.depthTexture && depth->shader == FragmentShaderId::UvDebug,
            "pruchody dema: panel hloubky pouziva texturu zachycene hloubky a shader capture panelu z nastaveni");

        // co jede s autem, kresli se s jeho matici; kola kazde se svou
        {
            Scene moving = scene;
            moving.car.speedUp(4.0f);
            moving.car.steerFrontWheels(0.2f);
            for (int i = 0; i < 30; ++i) moving.car.run(1.0f / 60.0f);

            auto movingList = listFor(game);
            game.buildDrawList(*movingList, moving, Frame{ kFramebuffer, kDepthbuffer, Viewport{ 0, 0, 800, 600 } });
            const std::vector<Step> m = stepsOf(*movingList);

            const Mtx4 carM = moving.car.getCarMatrix();
            check(!sameMtx(carM, Mtx4::Identity()), "auto v demu: predpoklad testu - auto neni ve vychozi poloze");

            bool withCar = true;
            for (const MeshInstanceHandle h : { r.carBody, r.fbPanel, r.depthPanel, r.fbPanelFrame })
            {
                const Step* s = drawOf(m, h);
                withCar = withCar && s && sameMtx(s->cmd->drawMesh.world, carM);
            }
            check(withCar, "auto v demu: karoserie, oba panely i ram zrcadla se kresli s matici auta");

            // ctyri kola: jedna instance kreslena ctyrikrat, kazda matice kola prave jednou
            const Mtx4 wheels[4] = { moving.car.getFrontLeft(), moving.car.getFrontRight(),
                                     moving.car.getBackLeft(), moving.car.getBackRight() };
            int hits[4] = { 0, 0, 0, 0 };
            int wheelDraws = 0;
            for (const Step& s : m)
            {
                if (s.cmd->kind != Kind::DrawMesh || !(s.cmd->drawMesh.instance == r.wheel)) continue;
                ++wheelDraws;
                for (int k = 0; k < 4; ++k) if (sameMtx(s.cmd->drawMesh.world, wheels[k])) ++hits[k];
            }
            check(wheelDraws == 4 && hits[0] == 1 && hits[1] == 1 && hits[2] == 1 && hits[3] == 1,
                "auto v demu: kolo se kresli ctyrikrat, kazde se svou matici");
        }

        // zachyceni: jednou barva a jednou hloubka, do spravnych textur, az po vsem kresleni
        size_t lastDraw = 0;
        for (size_t i = 0; i < steps.size(); ++i)
            if (steps[i].cmd->kind == Kind::DrawMesh || steps[i].cmd->kind == Kind::DrawAxis || steps[i].cmd->kind == Kind::Clear)
                lastDraw = i;

        const size_t color = firstOf(*list, Kind::CopyColor);
        const size_t gray = firstOf(*list, Kind::CopyDepthGray);
        const bool once = count(*list, Kind::CopyColor) == 1 && count(*list, Kind::CopyDepthGray) == 1;
        check(once && list->begin()[color].texture.texture == r.fbTexture
            && list->begin()[gray].texture.texture == r.depthTexture,
            "zachyceni dema: barva jde do textury zrcadla a hloubka do textury panelu hloubky, kazda jednou");
        check(once && color > lastDraw && gray > lastDraw,
            "zachyceni dema: zachytava se az po vsem kresleni snimku");
    }

    // Paprsek ICR: v zatacce jednou s matici stredu otaceni, pri rovne jizde
    // vubec (stred je v nekonecnu; drive se posilala matice z NaN - Chyba-6)
    void testIcrBeam()
    {
        const DemoGame game;
        const Frame frame{ kFramebuffer, kDepthbuffer, Viewport{ 0, 0, 800, 600 } };

        const Scene turning = makeScene(0, 0);
        const auto icr = turning.car.getIcrTransformation();
        auto list = listFor(game);
        game.buildDrawList(*list, turning, frame);
        const std::vector<Step> steps = stepsOf(*list);
        int beams = 0;
        bool matches = true;
        for (const Step& s : steps)
            if (s.cmd->kind == Kind::DrawMesh && s.cmd->drawMesh.instance == turning.renderables.icrBeam)
            {
                ++beams;
                matches = matches && icr && sameMtx(s.cmd->drawMesh.world, *icr);
            }
        check(beams == 1 && matches, "paprsek ICR v demu: v zatacce se kresli jednou s matici stredu otaceni");

        Scene straight = turning;
        straight.car = Car{};
        auto straightList = listFor(game);
        game.buildDrawList(*straightList, straight, frame);
        check(drawOf(stepsOf(*straightList), straight.renderables.icrBeam) == nullptr
            && straightList->size() + 1 == list->size(),
            "paprsek ICR v demu: pri rovne jizde se nekresli (snimek ma o ten jeden command mene)");
    }

    // ---- 3) krok logiky dema ----
    void testUpdate()
    {
        const DemoGame game;
        constexpr float dt = 1.0f / 60.0f;

        // dva stejne svety: v jednom se nic nemacka, ve druhem se drzi plyn
        auto still = std::make_unique<Scene>();
        auto driven = std::make_unique<Scene>();

        // krok dema streamovane textury nepouziva - streaming bez nacitani
        Assets::ResourceManager noAssets;
        Render::TextureStreaming streaming(noAssets, {});

        Input::InputState idle;
        idle.keyboard.update();
        Host::LogicStep idleStep(dt, idle, streaming);
        game.update(*still, idleStep);
        check(!idleStep.quitRequested(), "krok dema: bez ESC o ukonceni nezada");

        Input::InputState throttle;
        throttle.keyboard.setKeyState(Input::KeyMap::KEY_UP, true);
        throttle.keyboard.update();
        Host::LogicStep throttleStep(dt, throttle, streaming);
        game.update(*driven, throttleStep);
        check(driven->car.model.getSpeed() > still->car.model.getSpeed(), "krok dema: sipka nahoru zrychluje");
        check(!throttleStep.quitRequested(), "krok dema: plyn o ukonceni nezada");

        // Chyba-7: plyn i couvani se rozjedou pri kazde frekvenci logiky
        // (config dovoli 1000 Hz; drive mrtva zona 0,01 m/s auto zastavila)
        {
            constexpr float fast = 1.0f / 1000.0f;
            auto forward = std::make_unique<Scene>();
            Host::LogicStep fastThrottle(fast, throttle, streaming);
            game.update(*forward, fastThrottle);
            check(forward->car.model.getSpeed() > 0.0f, "krok dema: plyn rozjede auto i pri 1000 Hz logiky");

            Input::InputState reverse;
            reverse.keyboard.setKeyState(Input::KeyMap::KEY_DOWN, true);
            reverse.keyboard.update();
            auto backward = std::make_unique<Scene>();
            Host::LogicStep fastReverse(fast, reverse, streaming);
            game.update(*backward, fastReverse);
            check(backward->car.model.getSpeed() < 0.0f, "krok dema: sipka dolu rozjede couvani i pri 1000 Hz logiky");
        }

        Input::InputState escape;
        escape.keyboard.setKeyState(Input::KeyMap::KEY_ESC, true);
        escape.keyboard.update();
        Host::LogicStep escapeStep(dt, escape, streaming);
        game.update(*still, escapeStep);
        check(escapeStep.quitRequested(), "krok dema: ESC pozada o ukonceni");
    }
}

namespace GLibppTests {

    void runDemoGameTests()
    {
        section("Hra jako typ pro Renderer");
        testConcept();

        section("Demo: stavba draw listu");
        testFrameSetup();
        testSceneryAndCapacity();
        testPassesAndCapture();
        testIcrBeam();

        section("Demo: krok logiky");
        testUpdate();
    }

}
