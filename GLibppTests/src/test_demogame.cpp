// Hra jako typ pro Renderer (backlog Engine-3).
//
// 1) Pozadavky na typ hry (koncept Render::DrawListSource): co musi typ mit,
//    aby s nim sel Renderer<Backend, Game> prelozit, a ze typ, kteremu neco
//    chybi, koncept odmitne.
// 2) Stavba draw listu dema (DemoGame::buildDrawList). Do Engine-3 byla
//    soukromou metodou Rendereru a bez okna se neda zavolat; ted je to
//    samostatna funkce, takze jde zkontrolovat, co demo do snimku vydava.
//    Hlida se jen to, na cem neco stoji: ze se snimek ridi tim, co dostal od
//    Rendereru (targety, rozmer), ze se vyda sada stojicich objektu
//    (sloupy, kostel, scenerie), ze se snimek vejde do kapacity a ze
//    zachyceni snimku prijde az po vsem kresleni. Poradi a vyber objektu
//    sceny se nefixuje.
// 3) Krok logiky dema (DemoGame::update). Od Engine-5 je to metoda hry, ne
//    aplikace s oknem, takze jde zavolat primo: ESC pozada o ukonceni (vedle
//    zavreni okna jedina cesta, jak demo ukoncit) a plyn zrychluje - i pri
//    1000 Hz logiky (Chyba-7).
// 4) Rozhlizeni mysi kolem auta (OrbitLook, Funkce-21): bez mysi se pohled
//    nemeni, mys kameru obehne kolem auta a po klidu se kamera vrati.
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
using Assets::MeshInstance;
using Assets::TextureHandle;
using GLibppTests::check;
using Core::Color;
using Render::Viewport;

namespace
{

    using Frame = Render::FrameInfo;
    using Cmd = Render::DrawCommand;
    using Kind = Cmd::Kind;

    // ---- 1) typy pro koncept ----

    struct GoodState
    {
        float x = 0.0f;

        friend GoodState Slerp(const GoodState& a, const GoodState&, float)
        {
            return a;
        }
    };

    template <typename S>
    struct GameOf
    {
        using State = S;

        size_t drawListCapacity() const
        {
            return 4;
        }

        void buildDrawList(Render::DrawList&, const S&, const Frame&) const {}
    };

    struct NoSlerpState
    {
        float x = 0.0f;
    };

    struct HeapState
    {
        std::vector<int> items;

        friend HeapState Slerp(const HeapState& a, const HeapState&, float)
        {
            return a;
        }
    };

    // trivialne kopirovatelny, ale bez prirazeni - Renderer stav prirazuje
    struct NoAssignState
    {
        float x = 0.0f;
        NoAssignState() = default;
        NoAssignState(const NoAssignState&) = default;
        NoAssignState& operator=(const NoAssignState&) = delete;

        friend NoAssignState Slerp(const NoAssignState& a, const NoAssignState&, float)
        {
            return a;
        }
    };

    struct NoDefaultState
    {
        float x;
        explicit NoDefaultState(float v) : x(v) {}

        friend NoDefaultState Slerp(const NoDefaultState& a, const NoDefaultState&, float)
        {
            return a;
        }
    };

    struct NoCapacityGame
    {
        using State = GoodState;
        void buildDrawList(Render::DrawList&, const GoodState&, const Frame&) const {}
    };

    // kapacita, ktera neni const - Renderer drzi hru jako const
    struct MutatingCapacityGame
    {
        using State = GoodState;

        size_t drawListCapacity()
        {
            return 4;
        }

        void buildDrawList(Render::DrawList&, const GoodState&, const Frame&) const {}
    };

    // stavba, ktera si draw list bere hodnotou: plnila by kopii a seznam
    // Rendereru by zustal prazdny
    struct ByValueGame
    {
        using State = GoodState;

        size_t drawListCapacity() const
        {
            return 4;
        }

        void buildDrawList(Render::DrawList, const GoodState&, const Frame&) const {}
    };

    struct NoBuildGame
    {
        using State = GoodState;

        size_t drawListCapacity() const
        {
            return 4;
        }
    };

    // stavba draw listu, ktera meni hru - Renderer drzi hru jako const
    struct MutatingBuildGame
    {
        using State = GoodState;

        size_t drawListCapacity() const
        {
            return 4;
        }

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
            "typ hry: stav s haldou, ktery ma jen Slerp a pevnou kapacitu, nevyhovuje");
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

    // demo s nejvetsim svetem (nejvic sloupu a scenerie)
    DemoGame largestWorld()
    {
        DemoGame game;
        game.world = WorldParams::ForScale(WorldParams::kScaleMax);
        return game;
    }

    const Assets::StaticSetHandle kStaticObjects{ 5, 2 };

    // objekt rozlisitelny podle meshe; lokalni transformace je Identity, takze
    // command nese primo svetovou matici
    MeshInstance inst(uint32_t i)
    {
        return MeshInstance{ .mesh = Assets::MeshHandle{ i, 0 } };
    }

    // Vyplni objekty hry, jako by je zalozil setup.
    void fillObjects(DemoGame& game)
    {
        DemoGame::Objects& r = game.objects;
        r = {};
        r.gridWave = inst(1);
        r.carBody = { inst(2), inst(11), inst(12), inst(13), inst(14) };
        r.wheelLeft = { inst(3), inst(15) };
        r.icosphere = inst(4);
        r.icrBeam = inst(5);
        r.texPanel = inst(6);
        r.fbPanel = inst(7);
        r.depthPanel = inst(8);
        r.fbPanelFrame = inst(9);
        r.wheelRight = { inst(10), inst(16) };
        r.staticObjects = kStaticObjects;

        r.fbTexture = TextureHandle{ 3, 0 };
        r.depthTexture = TextureHandle{ 4, 0 };
    }

    Scene makeScene()
    {
        Scene s;
        s.camera = demoCamera();

        // auto v zatacce: nejvetsi snimek - kresli se i paprsek ICR, ktery
        // pri rovne jizde chybi (pocty commandu a kapacita se meri na nem)
        s.car.steerFrontWheels(0.2f);
        return s;
    }

    bool sameMtx(const Mtx4& a, const Mtx4& b)
    {
        for (int i = 0; i < 16; ++i)
        {
            if (std::fabs(a.data[i] - b.data[i]) > 1e-5f)
            {
                return false;
            }
        }
        return true;
    }

    std::vector<const Cmd*> stepsOf(const List& list)
    {
        std::vector<const Cmd*> steps;
        for (const Cmd* c = list.begin(); c != list.end(); ++c)
        {
            steps.push_back(c);
        }
        return steps;
    }

    size_t count(const List& list, Kind kind)
    {
        size_t n = 0;
        for (const Cmd* c = list.begin(); c != list.end(); ++c)
        {
            if (c->kind == kind)
            {
                ++n;
            }
        }
        return n;
    }

    // index prvniho commandu daneho druhu; size() = neni
    size_t firstOf(const List& list, Kind kind)
    {
        size_t i = 0;
        for (const Cmd* c = list.begin(); c != list.end(); ++c, ++i)
        {
            if (c->kind == kind)
            {
                return i;
            }
        }
        return list.size();
    }

    // draw dane instance; nullptr = v seznamu neni
    const Cmd* drawOf(const std::vector<const Cmd*>& steps, const MeshInstance& h)
    {
        for (const Cmd* s : steps)
        {
            if (s->kind == Kind::DrawMesh && s->drawMesh.mesh == h.mesh)
            {
                return s;
            }
        }
        return nullptr;
    }

    // Mlha dema: v barve pozadi, pred kreslenim, druh podle stavu sceny.
    void testFog()
    {
        DemoGame game;
        game.clearGray = 0.25f;
        game.fogDensity = 0.5f;
        game.fogGroundDensity = 0.75f;
        game.fogGroundFalloff = 2.0f;
        fillObjects(game);
        const auto listOf = [&game](FogMode mode)
        {
            Scene scene = makeScene();
            scene.fog = mode;
            auto list = listFor(game);
            game.buildDrawList(*list, scene, Frame{ kFramebuffer, kDepthbuffer, Viewport{ 0, 0, 800, 600 } });
            return list;
        };
        check(count(*listOf(FogMode::None), Kind::SetFog) == 0, "mlha dema: vypnuta se do seznamu nedostane");
        for (const FogMode mode : { FogMode::Distance, FogMode::Ground })
        {
            const auto list = listOf(mode);
            const size_t i = firstOf(*list, Kind::SetFog);
            const bool before = i < firstOf(*list, Kind::DrawMesh) && i < firstOf(*list, Kind::DrawStatic);
            const auto fog = before ? list->begin()[i].fog : Cmd::FogPayload{ Color(1, 2, 3), -1.0f, 0.0f, 0.0f };
            const bool ground = mode == FogMode::Ground;

            // panely v rozich uz jsou bez mlhy
            float atPanel = -1.0f, current = 0.0f;
            for (const Cmd* c = list->begin(); c != list->end(); ++c)
            {
                if (c->kind == Kind::SetFog)
                {
                    current = c->fog.density;
                }
                if (c->kind == Kind::DrawMesh && c->drawMesh.mesh == game.objects.fbPanel.mesh)
                {
                    atPanel = current;
                }
            }
            check(atPanel == 0.0f, "mlha dema: panely v rozich nezahali");
            check(fog.density == (ground ? 0.75f : 0.5f) && fog.falloff == (ground ? 2.0f : 0.0f) && fog.base == 0.0f
                && fog.color.toRGBA() == Color::Grayscale(0.25f).toRGBA(),
                std::string("mlha dema: ") + (ground ? "pri zemi" : "opar v dalce") + ", v barve pozadi a pred kreslenim");
        }

        // klavesa F: dokola pres vsechny druhy, jednou na stisk
        Scene scene = makeScene();
        const FogMode start = scene.fog;
        Assets::ResourceManager noAssets;
        Render::TextureStreaming streaming(noAssets, {});
        Input::InputState input;
        std::string seen;
        for (int press = 0; press < 3; ++press)
        {
            for (const bool down : { true, true, false })
            {
                input.keyboard.setKeyState(Input::KeyMap::KEY_F, down);
                input.keyboard.update();
                Host::LogicStep step(1.0f / 60.0f, input, streaming);
                game.update(scene, step);
                if (!down)
                {
                    seen += std::to_string(int(scene.fog));
                }
            }
        }
        check(start == FogMode::None && seen == "120", "mlha dema: F prepina opar, mlhu pri zemi a bez mlhy, drzeni nepreskakuje (" + seen + ")");
    }

    void testFrameSetup()
    {
        DemoGame game;
        game.clearGray = 0.25f;

        fillObjects(game);
        const Scene scene = makeScene();
        const Mtx4 view = scene.camera.calculateViewMatrix();

        for (const Viewport viewport : { Viewport{ 0, 0, 800, 600 }, Viewport{ 0, 0, 300, 600 } })
        {
            const std::string tag = "stavba snimku dema (" + std::to_string(viewport.width) + "x" + std::to_string(viewport.height) + "): ";

            auto list = listFor(game);
            game.buildDrawList(*list, scene, Frame{ kFramebuffer, kDepthbuffer, viewport });

            // prvni kresleni nebo clear: vsechno nastaveni snimku musi byt pred nim
            size_t firstUse = list->size();
            for (const Kind k : { Kind::Clear, Kind::DrawMesh, Kind::DrawStatic, Kind::DrawAxis })
            {
                firstUse = (std::min)(firstUse, firstOf(*list, k));
            }

            const size_t fb = firstOf(*list, Kind::SetFramebuffer);
            const size_t depth = firstOf(*list, Kind::SetDepthbuffer);
            const size_t vp = firstOf(*list, Kind::SetViewport);
            const size_t v = firstOf(*list, Kind::SetView);
            const size_t p = firstOf(*list, Kind::SetProjection);
            const bool all = fb < firstUse && depth < firstUse && vp < firstUse && v < firstUse && p < firstUse;
            check(all, tag + "targety, viewport, view i projekce se nastavi pred prvnim kreslenim a clearem");
            if (!all)
            {
                continue;
            }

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

    void testStaticObjectsAndCapacity()
    {
        // Kapacita draw listu nezavisi na velikosti sveta - co stoji, je jeden command
        DemoGame game = largestWorld();
        fillObjects(game);
        auto list = listFor(game);
        game.buildDrawList(*list, makeScene(), Frame{ kFramebuffer, kDepthbuffer, Viewport{ 0, 0, 800, 600 } });
        check(list->dropped() == 0 && list->size() > 10, "kapacita draw listu dema: nejvetsi snimek se vejde ("
            + std::to_string(list->size()) + " z " + std::to_string(list->capacity()) + ")");

        const size_t at = firstOf(*list, Kind::DrawStatic);
        check(count(*list, Kind::DrawStatic) == 1 && list->begin()[at].staticSet.set == kStaticObjects,
            "stavba snimku dema: sada stojicich objektu se vyda prave jednou");
        check(at > firstOf(*list, Kind::Clear), "stavba snimku dema: sada se kresli az po clearu");
    }

    void testPassesAndCapture()
    {
        DemoGame game;
        fillObjects(game);
        const Scene scene = makeScene();
        const DemoGame::Objects& r = game.objects;

        auto list = listFor(game);
        game.buildDrawList(*list, scene, Frame{ kFramebuffer, kDepthbuffer, Viewport{ 0, 0, 800, 600 } });
        const std::vector<const Cmd*> steps = stepsOf(*list);

        // cim se kresli (material), overuje test setupu dema (test_assetloader.cpp)
        check(drawOf(steps, r.gridWave) && drawOf(steps, r.texPanel) && drawOf(steps, r.fbPanel) && drawOf(steps, r.depthPanel),
            "stavba snimku dema: teren, panel s obrazkem, zrcadlo i panel hloubky se kresli");

        // co jede s autem, kresli se s jeho matici; kola kazde se svou
        {
            Scene moving = scene;
            moving.car.speedUp(4.0f);
            moving.car.steerFrontWheels(0.2f);
            for (int i = 0; i < 30; ++i)
            {
                moving.car.run(1.0f / 60.0f);
            }

            auto movingList = listFor(game);
            game.buildDrawList(*movingList, moving, Frame{ kFramebuffer, kDepthbuffer, Viewport{ 0, 0, 800, 600 } });
            const std::vector<const Cmd*> m = stepsOf(*movingList);

            const Mtx4 carM = moving.car.getCarMatrix();
            check(!sameMtx(carM, Mtx4::Identity()), "auto v demu: predpoklad testu - auto neni ve vychozi poloze");

            bool withCar = true;
            for (const MeshInstance& h : r.carBody)
            {
                const Cmd* s = drawOf(m, h);
                withCar = withCar && s && sameMtx(s->drawMesh.model, carM);
            }
            check(withCar, "auto v demu: vsechny dily karoserie se kresli s matici auta");

            // ctyri kola: leva a prava maji svou instanci, kazda matice kola prave jednou
            const Mtx4 wheels[4] = { moving.car.getFrontLeft(), moving.car.getFrontRight(),
                                     moving.car.getBackLeft(), moving.car.getBackRight() };
            bool eachOnce = true;
            for (size_t part = 0; part < r.wheelLeft.size(); ++part)
            {
                int hits[4] = { 0, 0, 0, 0 };
                int draws = 0;
                for (const Cmd* s : m)
                {
                    if (s->kind != Kind::DrawMesh)
                    {
                        continue;
                    }
                    const bool left = s->drawMesh.mesh == r.wheelLeft[part].mesh;
                    if (!left && !(s->drawMesh.mesh == r.wheelRight[part].mesh))
                    {
                        continue;
                    }
                    ++draws;
                    for (int k = left ? 0 : 1; k < 4; k += 2)
                    {
                        if (sameMtx(s->drawMesh.model, wheels[k]))
                        {
                            ++hits[k];
                        }
                    }
                }
                eachOnce = eachOnce && draws == 4 && hits[0] == 1 && hits[1] == 1 && hits[2] == 1 && hits[3] == 1;
            }
            check(eachOnce, "auto v demu: kazdy dil kola se kresli ctyrikrat, s matici kazdeho kola a na sve strane");
        }

        // zachyceni: jednou barva a jednou hloubka, do spravnych textur, az po vsem kresleni
        size_t lastDraw = 0;
        for (size_t i = 0; i < steps.size(); ++i)
        {
            if (steps[i]->kind == Kind::DrawMesh || steps[i]->kind == Kind::DrawAxis || steps[i]->kind == Kind::Clear)
            {
                lastDraw = i;
            }
        }

        const size_t color = firstOf(*list, Kind::CopyColor);
        const size_t gray = firstOf(*list, Kind::CopyDepthGray);
        const bool once = count(*list, Kind::CopyColor) == 1 && count(*list, Kind::CopyDepthGray) == 1;
        check(once && list->begin()[color].texture.texture == r.fbTexture
            && list->begin()[gray].texture.texture == r.depthTexture,
            "zachyceni dema: barva jde do textury zrcadla a hloubka do textury panelu hloubky, kazda jednou");
        check(once && color > lastDraw && gray > lastDraw,
            "zachyceni dema: zachytava se az po vsem kresleni snimku");
    }

    // Klavesa P: panely zmizi i se zachytavanim obrazu a dalsim stiskem se
    // vrati; zbytek snimku zustane.
    void testPanelsToggle()
    {
        DemoGame game;
        fillObjects(game);
        const DemoGame::Objects& r = game.objects;
        Scene scene;   // auto stoji rovne, takze se snimek mezi kroky jinak nemeni
        scene.camera = demoCamera();
        Assets::ResourceManager noAssets;
        Render::TextureStreaming streaming(noAssets, {});
        Input::InputState input;
        size_t shownSize = 0;
        std::string seen;
        bool complete = true;
        for (int press = 0; press < 3; ++press)
        {
            auto list = listFor(game);
            game.buildDrawList(*list, scene, Frame{ kFramebuffer, kDepthbuffer, Viewport{ 0, 0, 800, 600 } });
            const std::vector<const Cmd*> steps = stepsOf(*list);
            const int drawn = (drawOf(steps, r.fbPanel) != nullptr) + (drawOf(steps, r.depthPanel) != nullptr)
                + (drawOf(steps, r.fbPanelFrame) != nullptr) + (count(*list, Kind::CopyColor) == 1) + (count(*list, Kind::CopyDepthGray) == 1);
            seen += std::to_string(drawn);
            if (press == 0)
            {
                shownSize = list->size();
            }
            // tri panely, dve zachyceni a nastaveni pohledu
            complete = complete && list->size() == (drawn == 5 ? shownSize : shownSize - 6);

            for (const bool down : { true, true, false })   // drzeni nepreskakuje
            {
                input.keyboard.setKeyState(Input::KeyMap::KEY_P, down);
                input.keyboard.update();
                Host::LogicStep step(1.0f / 60.0f, input, streaming);
                game.update(scene, step);
            }
        }
        check(seen == "505", "panely dema: P je skryje i se zachytavanim obrazu a zase ukaze (" + seen + ")");
        check(complete, "panely dema: zbytek snimku se skrytim nezmeni");
    }

    // Panely v rozich: v obraze jsou porad na stejnem miste (zrcadlo vpravo,
    // hloubka vlevo), at kamera stoji kdekoli, maji pomer stran obrazu a jsou
    // tak blizko, ze je nic ve scene nezakryje.
    void testCornerPanels()
    {
        DemoGame game;
        fillObjects(game);
        const DemoGame::Objects& r = game.objects;
        for (const Viewport viewport : { Viewport{ 0, 0, 800, 600 }, Viewport{ 0, 0, 300, 600 } })
        {
            const std::string tag = "panely dema (" + std::to_string(viewport.width) + "x" + std::to_string(viewport.height) + "): ";
            const auto nearlyEqual = [](float a, float b, float eps) { return std::fabs(a - b) <= eps; };
            bool placed = true, frameFits = true, inFront = true, last = true;
            for (const bool moved : { false, true })
            {
                Scene scene = makeScene();
                if (moved)
                {
                    scene.camera.lookAtFrom(Vec4(300.0f, 40.0f, -500.0f, 1.0f), Vec4(280.0f, 10.0f, -450.0f, 1.0f));
                }
                auto list = listFor(game);
                game.buildDrawList(*list, scene, Frame{ kFramebuffer, kDepthbuffer, viewport });

                // prostor kamery plati do konce snimku: po panelech uz se nesmi kreslit svet
                bool panels = false;
                Mtx4 view, projection, mirror, depth, frame;
                for (const Cmd* c = list->begin(); c != list->end(); ++c)
                {
                    if (c->kind == Kind::SetView)
                    {
                        view = c->matrix.matrix;
                    }
                    if (c->kind == Kind::SetProjection)
                    {
                        projection = c->matrix.matrix;
                    }
                    if (c->kind == Kind::DrawStatic || c->kind == Kind::DrawAxis)
                    {
                        last = last && !panels;
                    }
                    if (c->kind != Kind::DrawMesh)
                    {
                        continue;
                    }
                    const bool isPanel = c->drawMesh.mesh == r.fbPanel.mesh || c->drawMesh.mesh == r.depthPanel.mesh || c->drawMesh.mesh == r.fbPanelFrame.mesh;
                    last = last && (isPanel || !panels);
                    panels = panels || isPanel;
                    if (c->drawMesh.mesh == r.fbPanel.mesh)
                    {
                        mirror = view * c->drawMesh.model;
                    }
                    if (c->drawMesh.mesh == r.depthPanel.mesh)
                    {
                        depth = view * c->drawMesh.model;
                    }
                    if (c->drawMesh.mesh == r.fbPanelFrame.mesh)
                    {
                        frame = view * c->drawMesh.model;
                    }
                }
                frameFits = frameFits && sameMtx(frame, mirror);

                // rohy quadu 4 x 4 v obraze (NDC: x doprava, y nahoru, -1 az 1)
                for (const float side : { 1.0f, -1.0f })
                {
                    const Mtx4& model = side > 0.0f ? mirror : depth;
                    const Vec4 a = model * Vec4(-2.0f, -2.0f, 0.0f, 1.0f), b = model * Vec4(2.0f, 2.0f, 0.0f, 1.0f);
                    inFront = inFront && -a.z > scene.camera.nearZ && -b.z < 3.0f * scene.camera.nearZ;
                    const Vec4 p = projection * a, q = projection * b;
                    const float left = p.x / p.w, bottom = p.y / p.w, right = q.x / q.w, top = q.y / q.w;
                    const float outer = side > 0.0f ? right : -left;   // okraj blize kraji obrazu
                    placed = placed && right > left && top > bottom
                        && nearlyEqual(right - left, 0.52f, 1e-3f) && nearlyEqual(top - bottom, 0.52f, 1e-3f)
                        && nearlyEqual(top, 0.94f, 1e-3f)
                        && nearlyEqual(outer, 1.0f - 0.06f * float(viewport.height) / float(viewport.width), 1e-3f);
                }
            }
            check(placed, tag + "zrcadlo vpravo nahore a hloubka vlevo nahore, na poloze kamery nezavisi");
            check(frameFits, tag + "ram je na zrcadle");
            check(last, tag + "kresli se az po celem svete");
            check(inFront, tag + "stoji hned za near rovinou");
        }
    }

    // Paprsek ICR: v zatacce jednou s matici stredu otaceni, pri rovne jizde
    // vubec (stred je v nekonecnu; drive se posilala matice z NaN - Chyba-6)
    void testIcrBeam()
    {
        DemoGame game;
        fillObjects(game);
        const Frame frame{ kFramebuffer, kDepthbuffer, Viewport{ 0, 0, 800, 600 } };

        const Scene turning = makeScene();
        const auto icr = turning.car.getIcrTransformation();
        auto list = listFor(game);
        game.buildDrawList(*list, turning, frame);
        const std::vector<const Cmd*> steps = stepsOf(*list);
        int beams = 0;
        bool matches = true;
        for (const Cmd* s : steps)
        {
            if (s->kind == Kind::DrawMesh && s->drawMesh.mesh == game.objects.icrBeam.mesh)
            {
                ++beams;
                matches = matches && icr && sameMtx(s->drawMesh.model, *icr);
            }
        }
        check(beams == 1 && matches, "paprsek ICR v demu: v zatacce se kresli jednou s matici stredu otaceni");

        Scene straight = turning;
        straight.car = Car{};
        auto straightList = listFor(game);
        game.buildDrawList(*straightList, straight, frame);
        check(drawOf(stepsOf(*straightList), game.objects.icrBeam) == nullptr
            && straightList->size() + 1 == list->size(),
            "paprsek ICR v demu: pri rovne jizde se nekresli (snimek ma o ten jeden command mene)");
    }

    // ---- 4) rozhlizeni mysi ----

    // Svet, kterym jde krokovat s mysi. Kurzor je zamceny, jak ho po kliknuti
    // ohlasi okno.
    struct LookRig
    {
        DemoGame game;
        std::unique_ptr<Scene> scene = std::make_unique<Scene>();
        Input::InputState input;
        Assets::ResourceManager noAssets;
        Render::TextureStreaming streaming{ noAssets, {} };

        explicit LookRig(bool locked = true)
        {
            input.mouse.setLocked(locked);
            scene->camera = demoCamera();
            scene->followPosition = scene->camera.position;
            run(10.0f);   // kamera dojede za auto
        }

        void step(int motionX = 0, int motionY = 0)
        {
            input.mouse.addMotion(motionX, motionY);
            input.keyboard.update();
            input.mouse.update();
            Host::LogicStep s(1.0f / 60.0f, input, streaming);
            game.update(*scene, s);
        }

        void run(float seconds)
        {
            for (int i = 0; i < int(seconds * 60.0f + 0.5f); ++i)
            {
                step();
            }
        }

        // kamera proti autu (auto stoji v pocatku a miri na +z)
        Vec4 offset() const
        {
            return scene->camera.position - scene->car.model.getPosition();
        }

        // vodorovny uhel mezi kamerou a mistem za autem, 0..180 stupnu
        float degreesFromBehind() const
        {
            return static_cast<float>(GLibpp::Math::rad2deg(std::fabs(std::atan2(offset().x, -offset().z))));
        }
    };

    int countsFor(float degrees)
    {
        return int(std::lround(GLibpp::Math::deg2rad(degrees) / OrbitLook::kRadiansPerCount));
    }

    void testMouseLook()
    {
        // bez mysi: presne za autem, a to i po dlouhe dobe
        LookRig still;
        const Vec4 behind = still.offset();
        check(still.degreesFromBehind() < 0.1f && std::fabs(behind.z + 7.0f) < 0.01f && std::fabs(behind.y - 2.1f) < 0.01f,
            "kolem auta: bez mysi stoji kamera 7 za autem ve vysce 2,1");

        // doprava o 90 stupnu: auto miri na +z, vpravo od nej je -x, kamera
        // tedy musi prejit na +x a divat se na -x
        LookRig right;
        right.step(countsFor(90.0f));
        const Vec4 side = right.offset();
        check(side.x > 6.9f && std::fabs(side.z) < 0.2f && std::fabs(side.y - 2.1f) < 0.01f,
            "kolem auta: mys doprava otoci pohled doprava, vyska i vzdalenost zustanou");
        const Vec4 seen = right.scene->camera.calculateViewMatrix() * (right.scene->car.model.getPosition() + Vec4(0.0f, 0.6f, 0.0f, 0.0f));
        check(std::fabs(seen.x) < 0.01f && std::fabs(seen.y) < 0.01f && seen.z < -6.0f, "kolem auta: auto zustava uprostred zaberu");

        // cela otacka po castech: kamera se vrati, odkud vysla
        LookRig around;
        for (int i = 0; i < 8; ++i)
        {
            around.step(countsFor(45.0f));
        }
        check(around.degreesFromBehind() < 1.0f, "kolem auta: jde se otocit kolem dokola");

        // nahoru a dolu: mys nahoru zveda pohled, kamera tedy klesne; vzdy nad zemi
        LookRig vertical;
        vertical.step(0, -countsFor(10.0f));
        check(vertical.offset().y < 1.5f && vertical.offset().y > 0.6f, "kolem auta: mys nahoru zvedne pohled (kamera klesne)");
        const auto heightAt = [](float elevation) { return 0.6f + std::hypot(7.0f, 1.5f) * std::sin(elevation); };
        vertical.step(0, -countsFor(40.0f));
        check(std::fabs(vertical.offset().y - heightAt(OrbitLook::kMinElevation)) < 0.02f, "kolem auta: kamera neklesne pod auto do zeme");
        vertical.step(0, countsFor(20.0f));
        check(vertical.offset().y > 2.5f, "kolem auta: za mezi se pohyb nenabira, mys zpatky zabere hned");
        vertical.step(0, countsFor(120.0f));
        check(vertical.offset().z < -1.0f && std::fabs(vertical.offset().y - heightAt(OrbitLook::kMaxElevation)) < 0.02f,
            "kolem auta: kamera neprejede pres vrchol nad autem");

        // kamera uz bez mysi nad mezi (rychle couvani): otoceni do stran s ni
        // svisle nepohne a po navratu zustane, kde by byla bez rozhlizeni
        OrbitLook steep;
        const Vec4 high(0.0f, 12.0f, -1.0f, 1.0f), center(0.0f, 0.0f, 0.0f, 1.0f);
        steep.update(countsFor(90.0f), 0, 1.0f / 60.0f);
        check(std::fabs(steep.place(high, center).y - 12.0f) < 0.001f, "kolem auta: kamera nad mezi pri otoceni do stran neposkoci");
        for (int i = 0; i < 20 * 60; ++i)
        {
            steep.update(0, 0, 1.0f / 60.0f);
            (void)steep.place(high, center);
        }
        check(!steep.isActive(), "kolem auta: i z kamery nad mezi navrat skonci");

        // navrat: 3 s klid drzi pohled, pak se pomalu a bez skoku vrati
        LookRig back;
        back.step(countsFor(150.0f), countsFor(15.0f));
        back.run(2.9f);
        check(std::fabs(back.degreesFromBehind() - 150.0f) < 0.5f, "kolem auta: necele 3 s bez mysi pohled drzi");
        float fastest = 0.0f, previous = back.degreesFromBehind();
        bool returning = true;
        for (int i = 0; i < 8 * 60; ++i)
        {
            back.step();
            const float now = back.degreesFromBehind();
            returning = returning && now <= previous + 0.01f;
            fastest = (std::max)(fastest, previous - now);
            previous = now;
            if (i == 60)
            {
                check(now > 100.0f, "kolem auta: navrat se rozjizdi pomalu");
            }
        }
        check(returning && fastest < 2.0f, "kolem auta: navrat jde plynule jednim smerem (nejvic " + std::to_string(fastest) + " stupne za krok)");
        check(sameMtx(back.scene->camera.calculateViewMatrix(), still.scene->camera.calculateViewMatrix()), "kolem auta: nakonec je pohled presne ten puvodni");

        // kratsi cestou: 270 stupnu doprava je 90 doleva
        LookRig shorter;
        for (int i = 0; i < 3; ++i)
        {
            shorter.step(countsFor(90.0f));
        }
        shorter.run(4.5f);
        check(shorter.offset().x < 0.0f && shorter.degreesFromBehind() < 89.0f, "kolem auta: navrat jde kratsi cestou");

        // pohyb mysi navrat prerusi a odpocet zacne znovu
        LookRig interrupted;
        interrupted.step(countsFor(150.0f));
        interrupted.run(4.0f);
        interrupted.step(1);
        const float held = interrupted.degreesFromBehind();
        interrupted.run(2.9f);
        check(held < 149.0f && std::fabs(interrupted.degreesFromBehind() - held) < 0.1f, "kolem auta: pohyb mysi navrat prerusi na dalsi 3 s");

        // bez zamceneho kurzoru se nic nedeje
        LookRig unlocked(false);
        unlocked.step(countsFor(90.0f));
        check(unlocked.degreesFromBehind() < 0.1f, "kolem auta: bez zamceneho kurzoru mys kamerou nehybe");
    }

    // Kolecko mysi: k autu a od auta v mezich, i bez zamceneho kurzoru.
    void testCameraDistance()
    {
        LookRig rig(false);
        const auto turn = [&rig](int notches)
        {
            rig.input.mouse.addWheel(120 * notches);
            rig.run(5.0f);   // kamera dojede
            return -rig.offset().z;
        };
        const float start = turn(0);
        const float closer = turn(1), back = turn(-1);
        check(std::fabs(closer - 0.9f * start) < 0.01f && std::fabs(back - start) < 0.01f,
            "vzdalenost kamery: zoubek kolecka od sebe priblizi o desetinu, zpatky vrati");
        check(std::fabs(turn(50) - 4.0f) < 0.01f, "vzdalenost kamery: bliz nez 4 m nejede");
        check(std::fabs(turn(-50) - 25.0f) < 0.01f, "vzdalenost kamery: dal nez 25 m nejede");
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

namespace GLibppTests
{

    void runDemoGameTests()
    {
        section("Hra jako typ pro Renderer");
        testConcept();

        section("Demo: stavba draw listu");
        testFrameSetup();
        testFog();
        testStaticObjectsAndCapacity();
        testPassesAndCapture();
        testIcrBeam();
        testCornerPanels();
        testPanelsToggle();

        section("Demo: krok logiky");
        testUpdate();
        section("Rozhlizeni mysi kolem auta");
        testMouseLook();
        testCameraDistance();
    }

}
