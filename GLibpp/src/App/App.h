#pragma once
#include <memory>
#include <atomic>
#include <thread>
#include <random>

#include "WindowWin32.h"

#include "Mathematics.h"
#include "Mtx4.h"
#include "Vec4.h"
#include "Quaternion.h"
#include "Mesh.h"
#include "MeshFactory.h"
#include "ModelImporter.h"
#include "ImageLoaderWin32.h"
#include "TextureFactory.h"
#include <fstream>

#include "Scene.h"
#include "DemoGame.h"
#include "Camera.h"
#include "Renderer.h"
#include "ResourceManager.h"
#include "WorldParams.h"
#include "AppConfig.h"
#include "RunState.h"
#include "RenderTargetDescriptor.h"
#include "TimeManager.h"
#include "Input.h"

// volba render backendu - odkomentuj prave jeden RENDER_BACKEND_*.
// CUDA vyzaduje CUDA Toolkit 13.1 (GLIB_HAS_CUDA definuje GLibpp.vcxproj jen kdyz toolkit na stroji existuje)
#define RENDER_BACKEND_DIB
//#define RENDER_BACKEND_CUDA

#if defined(RENDER_BACKEND_CUDA) && !defined(GLIB_HAS_CUDA)
#error "RENDER_BACKEND_CUDA vyzaduje CUDA Toolkit 13.1 - na tomto stroji neni (GLIB_HAS_CUDA nedefinovano), pouzij RENDER_BACKEND_DIB"
#endif

#if defined(RENDER_BACKEND_DIB)
#include "DeviceDIB.h"
using RenderDevice = GLibpp::Render::DeviceDIB;
#elif defined(RENDER_BACKEND_CUDA)
#include "DeviceCUDA.h"
using RenderDevice = GLibpp::Render::DeviceCUDA;
#else
#error "Neni definovan backend!"
#endif

// aliasy do engine namespacu - App je listova aplikacni vrstva, muze si dovolit kratka jmena
using GLibpp::Platform::WindowWin32;
using GLibpp::Core::TimeManager;
using GLibpp::Core::RunState;
using GLibpp::Core::KeyMap;
using GLibpp::Geometry::Camera;
using GLibpp::Geometry::MeshFactory;
using GLibpp::Render::Color;

/*
Implementovat nekdy v budoucnu:
	Origin Rebasing
        pri rozsahlem svete a velkym offsetu kamery se zacne projevovat snizujicici se presnost floatu.
        Resenim je Origin Rebasing, ktery pravidelne posouva svet tak aby kamera byla co nejblize k originu.
*/

class App {
private:

    using RendererEngine = GLibpp::Render::Renderer<RenderDevice, DemoGame>;

    std::unique_ptr<WindowWin32> window;

    // kanonicke uloziste assetu (meshe, instance) - obsah vlastni App, renderer dostava referenci
    // deklarovano PRED rendererem: renderer drzi referenci, musi tedy zaniknout driv
    GLibpp::Assets::ResourceManager resources;

    // demo z pohledu vykreslovani: stavba draw listu ze Scene a nastaveni vzhledu
    // (viz DemoGame.h). Deklarovano PRED rendererem ze stejneho duvodu jako resources.
    DemoGame game;

    // obecny renderer nad RenderDevice zvolenym makrem RENDER_BACKEND_* (alias je v aktivni vetvi
    // konkretni typ, takze IntelliSense napovida stejne jako u explicitniho typu)
    std::unique_ptr<RendererEngine> renderer;

    bool fullscreen = false;
    RunState running;

    GLibpp::Core::Input input;

    float logicHz = 60;

    // runtime konfigurace spusteni (viz AppConfig.h) - drzi se kopie, protoze
    // z ni cte i setupDemoResources a run()
    AppConfig config;

    // parametry sveta odvozene z config.worldScale. Drive to byly static
    // constexpr ve WorldParams; dnes je meritko runtime a compile-time zustaly
    // jen kapacity poli ve SceneRenderables (WorldParams::kScaleMax).
    WorldParams world = WorldParams::ForScale(WorldParams::kScaleDefault);

    void requireWindowInitialized() const {
        if (window.get() == nullptr) {
            throw std::runtime_error("Window is not initialized");
        }
	}

    BufferedLogicState logicStateBuffered;

public:

    App() = default;
	~App() = default;

	void setFullscreenMode(bool fullscreen) {
		requireWindowInitialized();
		window->setFullscreenMode(fullscreen);
    }

    // Rozlisi zapis monitoru z configu na systemove jmeno zarizeni, ktere ceka
    // WindowWin32::build(). Podporovane tvary: "smallest", "primary", "secondary", index
    // ("0", "1", ...) nebo primo jmeno ("\\.\DISPLAY1"). Kdyz se nic nenajde,
    // vraci prazdny string = okno pujde na default pozici (stavajici chovani).
    static std::wstring resolveMonitorName(WindowWin32& window, const std::string& spec)
    {
        const auto monitors = window.getMonitorInfoList();
        if (monitors.empty() || spec.empty()) return L"";

        // "smallest" (default configu) = obrazovka s nejmensi plochou: demo okno
        // tak nezabira hlavni, typicky vetsi monitor. Rozmery jsou takove, jak
        // je system hlasi teto aplikaci (pri skalovani DPI logicke, ne fyzicke).
        // S jedinym monitorem je to on.
        if (spec == "smallest") {
            // Pri shode plochy ma prednost ne-primarni monitor - smyslem je
            // nechat hlavni obrazovku volnou.
            const auto* best = &monitors.front();
            for (const auto& m : monitors) {
                const int64_t area = int64_t(m.width) * m.height;
                const int64_t bestArea = int64_t(best->width) * best->height;
                if (area < bestArea || (area == bestArea && best->isPrimary && !m.isPrimary)) best = &m;
            }
            return best->name;
        }

        if (spec == "primary") {
            for (const auto& m : monitors) if (m.isPrimary) return m.name;
            return monitors.front().name;   // zadny neni oznacen jako primarni
        }

        if (spec == "secondary") {
            for (const auto& m : monitors) if (!m.isPrimary) return m.name;
            std::cout << "config: monitor = secondary, ale sekundarni monitor neni - jedu na primarnim" << std::endl;
            return L"";
        }

        // ciselny index do seznamu
        if (spec.find_first_not_of("0123456789") == std::string::npos) {
            const size_t idx = size_t(std::stoul(spec));
            if (idx < monitors.size()) return monitors[idx].name;
            std::cout << "config: monitor index " << idx << " neexistuje (detekovano "
                      << monitors.size() << ") - jedu na defaultu" << std::endl;
            return L"";
        }

        // jmeno zarizeni - projde se az ve build(), tady jen prevod na wide
        return std::wstring(spec.begin(), spec.end());
    }

    void initialize(const AppConfig& cfg)
    {
        config = cfg;
        world = WorldParams::ForScale(config.worldScale);

        // parametry terenu, ktere nezavisi na meritku, prebiji config
        world.terrainSeed = config.terrainSeed;
        world.terrainAmplitude = config.terrainAmplitude;
        world.terrainUvRepeat = config.terrainUvRepeat;

        logicHz = config.logicHz;
        fullscreen = config.fullscreen;

        const uint32_t width = config.width;
        const uint32_t height = config.height;

        if (0) {

            float num = 0.5f;

            std::cout << GLibpp::Math::reciprocal_debug(num, 8) << std::endl;
            std::cout << 1.0f / num << std::endl;

            exit(0);
        }

        if (false)
        {
			Quaternion q1 = Quaternion::FromEuler(0.0f, GLibpp::Math::deg2rad(45.0f), 0.0f);
            auto q2 = q1;
            q2.rotateX(0.5f);

            std::cout << q1.toMatrix() << std::endl;
            std::cout << q2.toMatrix() << std::endl;

            std::cout << Slerp(q1, q2, 0.5f).toMatrix() << std::endl;

            exit(0);
        }


        {
            // WINDOW
            window = std::make_unique<WindowWin32>(width, height, config.maximized);

            if (!window->build(resolveMonitorName(*window, config.monitor))) {
                throw std::runtime_error("Failed to create window");
            }

            if (fullscreen)
            {
                window->removeOverlapProperty();
                window->resizeWindowToFillScreen();
                window->hideCursor();
            }
            else if (config.hideCursor)
            {
                // ve fullscreenu uz kurzor skryl blok vyse
                window->hideCursor();
            }

            window->setOnCloseCallback([this]() {
                running.stop();
            });

            window->setKeyCallback([this](KeyMap key, bool pressed) {
                onKeyCallback(key, pressed);
            });

            // pri ztrate fokusu vsechny klavesy "pustit": jejich uvolneni uz
            // okno nedostane (vstup chodi jen aplikaci v popredi) a auto by
            // jinak jelo dal se zaseknutym plynem
            window->setOnFocusLostCallback([this]() {
                input.keyboard.releaseAll();
            });

            window->setOnResizeCallback([this](uint32_t width, uint32_t height) {
                if (renderer)
                {
                    renderer->resizeRequestSet(width, height);
                    std::cout << "resized: " << width << " ; " << height << std::endl;
                }
            });

            window->registerRawInputDevices();
        }

        {
            // RENDERER
            GLibpp::Render::RenderSettings renderSettings;
            renderSettings.vsync = config.vsync;
            renderSettings.interpClampLog = config.interpClampLog;

            // vzhled sceny patri hre, ne enginu; nastavuje se pred startem
            // render vlakna a pak uz se nemeni
            game.clearGray = config.clearGray;
            game.panelShader = config.panelShader;
            game.capturePanelShader = config.capturePanelShader;

            renderer = std::make_unique<RendererEngine>(*window, resources, game, logicStateBuffered, logicHz, renderSettings);
        }

	}

    void lagTest(int ms)
    {
        // Simulace náročné logiky, která trvá ms milisekund
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
		std::cout << "Lag test: Simulated work for " << ms << " ms" << std::endl;
	}

    void onKeyCallback(KeyMap key, bool pressed)
    {

        input.keyboard.setKeyState(static_cast<unsigned char>(key), pressed);

        if (key == KeyMap::KEY_ESC && pressed) {
            running.stop();
        }
	}

    void updateLogic(float dt, Scene& scene)
    {

        bool flag = true;
        if (input.keyboard.isDown(KeyMap::KEY_UP)) {
            scene.car.speedUp(3 * dt);
            flag = false;
        }

        if (input.keyboard.isDown(KeyMap::KEY_DOWN)) {
            scene.car.speedUp(-2 * dt);
            flag = false;
        }

        // pasivni dojezd ~0.6 m/s^2, skalovano dt jako sousedni vstupy
        // (drive 0.01/tick = zavisle na logicHz; pri 60 Hz je chovani shodne)
        if (flag) scene.car.speedDown(0.6f * dt);


        scene.car.run(dt);


        bool flagResetSteer = true;
        if (input.keyboard.isDown(KeyMap::KEY_LEFT)) {
            scene.car.steerFrontWheels(dt * 0.5f);
            flagResetSteer = false;
        }

        if (input.keyboard.isDown(KeyMap::KEY_RIGHT)) {
            scene.car.steerFrontWheels(-dt * 0.5f);
            flagResetSteer = false;
        }

        if (flagResetSteer) scene.car.steerFrontWheelsReset(dt);

        updateFollowCamera(scene, dt);
    }

    // follow kamera - drzi se za autem podle jeho headingu a kouka na nej;
    // pozice se dotahuje exponencialnim tlumenim (frame-rate nezavisle),
    // takze se kamera v zatacce prijemne opozdi; cil je rigidni - auto je vzdy v zaberu
    void updateFollowCamera(Scene& scene, float dt)
    {
        constexpr float followDistance = 12.0f; // za autem (podel -forward)
        constexpr float followHeight   = 5.0f;  // vyska kamery nad pozici auta
        constexpr float lookAtHeight   = 1.5f;  // cil mirne nad podvozkem
        constexpr float stiffness      = 2.0f;  // rychlost dotahovani pozice [1/s]

        Vec4 carPos = scene.car.model.getPosition();
        Vec4 forward = scene.car.model.getHeading() * Vec4(0.0f, 0.0f, 1.0f, 0.0f);

        Vec4 desired = carPos - forward * followDistance + Vec4(0.0f, followHeight, 0.0f, 0.0f);

        float alpha = 1.0f - std::exp(-stiffness * dt);
        Vec4 newPos = Lerp(scene.camera.position, desired, alpha);

        scene.camera.lookAtFrom(newPos, carPos + Vec4(0.0f, lookAtHeight, 0.0f, 0.0f));
    }

    // registrace demo geometrie do ResourceManageru - MUSI probehnout pred startem
    // render vlakna (registry neni thread-safe); Scene dostane jen handly instanci
    void setupDemoResources(Scene& scene)
    {
        const auto& p = scene.car.model.params;

        // vsechna 4 kola jsou geometricky shodna -> jeden sdileny mesh + jedna instance
        auto wheelMesh = resources.meshRegister(MeshFactory::CreateCylinder(p.wheelRadius, 0.4f, 12).applyTransformation(Mtx4::RotationZ(3.14159f / 2.0f)));
        auto bodyMesh = resources.meshRegister(MeshFactory::CreateCylinder(1.0f, 6, 16).applyTransformation(Mtx4::RotationX(3.14159f / 2.0f) * Mtx4::Translation(0.0f, p.wheelBase * 0.5f, 0.0f)));
        auto sphereMesh = resources.meshRegister(MeshFactory::CreateIcosphere(1.0f, 3).applyTransformation(Mtx4::Translation(0.0f, 0.5f, 0.0f) * Mtx4::Scaling(2.0f)));

        // zem: STATICKY teren podle meritka sveta ([world] scale v configu, viz
        // WorldParams.h). Generuje se jednou tady, ne kazdy frame - rovny pruh
        // sirky 2*kRoadHalf pod vozovkou, protoze auto s terenem nekoliduje
        auto waveMesh = resources.meshRegister(MeshFactory::CreateGridHeightmap(
            world.terrainGrid, world.terrainSpacing,
            world.terrainAmplitude, world.terrainSeed,
            world.roadHalf, world.roadFade, world.terrainUvRepeat));

        // texturovany panel - maly demonstracni objekt pro samplovaci shadery
        // (Textured / TexturedAniso); zem je mezitim texturovana taky, viz teren vyse
        auto panelMesh = resources.meshRegister(MeshFactory::CreateQuad(4.0f));

        // ram zrcadla: vnitrni hrana liciuje s okrajem panelu (4.3 - 2*0.15 = 4.0)
        auto panelFrameMesh = resources.meshRegister(MeshFactory::CreateQuadFrame(4.3f, 0.15f));
        auto icrMesh = resources.meshRegister(MeshFactory::CreateCube(0.1f).applyTransformation(Mtx4::Scaling(0.01f, 8.0f, 0.01f)));

        // model sloupu z .obj - cesta funguje pri spusteni z korene repa
        // i z GLibpp/ (VS debugger ma working directory = ProjectDir)
        const char* objPath = "data/models/sloup.obj";
        if (!std::ifstream(objPath).good()) objPath = "../data/models/sloup.obj";

        // importer vybere loader podle pripony (dnes jen .obj)
        GLibpp::Assets::ModelImporter importer;
        auto columnMesh = resources.meshRegister(importer.load(objPath).mesh);

        // kostel - proceduralne vygenerovany model (krizovy pudorys, vez se spici,
        // apsida); 245 vrcholu / 214 facu, ktere ObjLoader rozpada fan triangulaci.
        const char* churchPath = "data/models/kostel.obj";
        if (!std::ifstream(churchPath).good()) churchPath = "../data/models/kostel.obj";
        auto churchMesh = resources.meshRegister(importer.load(churchPath).mesh);

        // textura panelu - dekoduje ji Windows (GDI+), stejny fallback cesty jako model
        const char* texPath = "data/textures/tex.jpg";
        if (!std::ifstream(texPath).good()) texPath = "../data/textures/tex.jpg";
        scene.renderables.panelTexture = resources.textureRegister(GLibpp::Platform::ImageLoaderWin32::Load(texPath));

        // textura terenu: uzivatelsky asset ma prednost, jinak se vygeneruje
        // procedurálně (dlazdicovatelny sum) - stejny fallback cesty jako vyse
        {
            const char* terrainPath = "data/textures/teren.jpg";
            if (!std::ifstream(terrainPath).good()) terrainPath = "../data/textures/teren.jpg";

            scene.renderables.terrainTexture = resources.textureRegister(
                std::ifstream(terrainPath).good()
                    ? GLibpp::Platform::ImageLoaderWin32::Load(terrainPath)
                    : GLibpp::Assets::GenerateTerrainTexture(1024, 1024, world.terrainSeed));
        }

        // capture textury (zrcadlo framebufferu + vizualizace hloubky) -
        // velikost = klientska plocha okna, obsah plni commandy CopyColor a
        // CopyDepthGray na konci draw listu kazdeho framu; placeholder barva
        // je videt jen prvni frame. Kanonicka TextureData je jen zakladatel
        // residency - po resize okna si rozmer dorovna zachyceni samo
        {
            const uint32_t w = window->getClientWidth();
            const uint32_t h = window->getClientHeight();

            GLibpp::Assets::TextureData fbTex;
            fbTex.width = w;
            fbTex.height = h;
            fbTex.pixels.assign(size_t(w) * h, 0xFF303030u);
            fbTex.dynamic = true;  // plni ji zachyceni snimku -> zadne filtracni urovne
            scene.renderables.fbTexture = resources.textureRegister(std::move(fbTex));

            GLibpp::Assets::TextureData depthTex;
            depthTex.width = w;
            depthTex.height = h;
            depthTex.pixels.assign(size_t(w) * h, 0xFF000000u);
            depthTex.dynamic = true;
            scene.renderables.depthTexture = resources.textureRegister(std::move(depthTex));
        }

        // zem: mrizka ma v mesh prostoru souradnice 0..size-1, takze translate
        // o -(size-1)/2 ji vycentruje na pocatek. Rozteč 1.0 (drive 0.5) dava
        // dvojnasobny rozsah v obou osach, tj. plochu [-(size-1)/2, +(size-1)/2]^2
        // PRI NEZMENENEM poctu trojuhelniku na bunku - vlna je na Debug rozpocet
        // citliva (DIB), vetsi hustotu unese az CUDA backend (vetsi meritko sveta)
        const float waveCenter = world.terrainExtent * 0.5f;
        //
        // Teren lezi v mesh prostoru v rovine XY licem (a vyskami) k +Z; otoceni
        // o -90 stupnu kolem X ho polozi licem NAHORU (+Z -> +Y). Drive tu bylo
        // +90, tedy rubem nahoru - osvetleni to nevadilo jen proto, ze shader
        // svitil na odvracene plochy (backlog Chyba-8).
        //
        // S licem se otocily i VYSKY: co generator vyrobi jako kopec, je ted
        // opravdu kopec (drive prohluben pod y = 0), a krajina je zrcadlena
        // podel osy vozovky. Rovny pruh pod vozovkou zustava (zavisi jen na x).
        // Objekty stojici na rovine y = 0 mimo pruh (kostel, scenerie) proto
        // sedi na jinem reliefu nez driv - viz backlog Chyba-16.
        Mtx4 gridWaveModel = Mtx4::Identity().rotateX(GLibpp::Math::deg2rad(-90.0f)).translate(-waveCenter, -waveCenter, 0.0f);

        // panel stoji na zemi kousek od originu, celem k vychozi pozici kamery.
        // Quad ma lic k +Z a kamera se diva od -z, proto otoceni o 180 st. kolem
        // Y (stejne jako u panelu nize); bez nej byl panel videt z rubu a
        // fotka na nem byla zrcadlove prevracena.
        Mtx4 panelModel = Mtx4::Identity().translate(4.0f, 2.0f, 4.0f).rotateY(GLibpp::Math::deg2rad(180.0f));

        // panely s produkty renderu (zrcadlo framebufferu + vizualizace hloubky)
        // jedou s autem: localTransform je offset v PROSTORU AUTA (+z = dopredu,
        // kamera jede za autem, takze XY quad na ni miri celem) a world matici
        // dodava buildDrawList per frame (carM, stejne jako kola); vedle sebe
        // nad strechou jako dva displeje. Sdileji quad s UV 0..1, obraz okna
        // je na ctverci mirne natazeny podle aspectu (dvirka: fit/letterbox =
        // UV z aspectu s presahem [0,1] v kratsim smeru + border-black shader).
        // Otoceni 180 st. kolem Y: quad ma u = 0 na -x, ale kamera se na panel
        // diva od -z, takze bez otoceni by byl obraz vodorovne preklopeny -
        // panely jsou displeje, ne zrcatka. Pozor na retezeni: transformace
        // se aplikuji v mesh prostoru zprava (scale -> rotace -> translate)
        Mtx4 fbPanelModel    = Mtx4::Identity().translate(-3.8f, 0.5f, 0.0f).rotateY(GLibpp::Math::deg2rad(180.0f)).scale(0.75f);
        Mtx4 depthPanelModel = Mtx4::Identity().translate(3.8f, 0.5f, 0.0f).rotateY(GLibpp::Math::deg2rad(180.0f)).scale(0.75f);

        // teren je vyplneny a texturovany (drive drateny model vlny) - barva
        // instance slouzi uz jen jako fallback, kdyz se textura nebindne
        scene.renderables.gridWave  = resources.meshInstanceRegister(waveMesh, gridWaveModel, Color::White(), false);
        scene.renderables.texPanel   = resources.meshInstanceRegister(panelMesh, panelModel, Color::Grayscale(0.55f), false);
        scene.renderables.fbPanel    = resources.meshInstanceRegister(panelMesh, fbPanelModel, Color::Grayscale(0.55f), false);
        scene.renderables.depthPanel = resources.meshInstanceRegister(panelMesh, depthPanelModel, Color::Grayscale(0.55f), false);

        // drateny ram zrcadla - sdili localTransform fbPanelu, takze sedi
        // presne kolem nej; wireframe cary ignoruji hloubku (debug overlay)
        scene.renderables.fbPanelFrame = resources.meshInstanceRegister(panelFrameMesh, fbPanelModel, Color::Grayscale(0.85f), true);
        scene.renderables.carBody   = resources.meshInstanceRegister(bodyMesh);
        scene.renderables.wheel     = resources.meshInstanceRegister(wheelMesh);
        scene.renderables.icosphere = resources.meshInstanceRegister(sphereMesh, Mtx4::Identity(), Color::Grayscale(0.7f), false);
        scene.renderables.icrBeam   = resources.meshInstanceRegister(icrMesh);

        // --- alej sloupu z .obj modelu, 10 instanci jedne geometrie ---
        // Sloup stoji zakladnou na y = 0 a rameno trci do -x, takze leva rada
        // se otoci o 180 st. a ramena obou rad miri nad vozovku. Pozice se
        // pecou do localTransform instance - je to staticka scenerie, world
        // matice pri kresleni zustava Identity (na rozdil od kol, kterym world
        // pocita logika kazdy tick).
        // Pozor na retezeni builderu: rotateY se aplikuje v mesh prostoru PRED
        // translate, takze sloup rotuje kolem sve osy, ne kolem originu sceny.
        // Odstup rady je maly z doby, kdy engine neumel clipping trojuhelniku
        // a siroka alej by u kamery mizela (pri fov 45 st. a kamere 12 j. za
        // autem je vodorovne videt jen ~+-6,4 j.). Vyplnena geometrie se dnes
        // orezava (ClipTriangle.h), takze je to uz jen kompozicni volba.
        // Rada zacina za autem a mizi do dalky, aby jich pri startu bylo
        // v zaberu nekolik.
        {
            constexpr float laneX = 6.0f;    // odstup rady od osy vozovky
            constexpr float spacing = 12.0f; // rozestup sloupu podel jizdy (z)

            // scale 1: puvodni zacatek -20 (z: -20 .. +28); vetsi svet: rada
            // zacina kousek od zadniho okraje zeme a s 10*scale sloupy dojde
            // temer k prednimu okraji
            const float startZ = (world.scale == 1)
                ? -20.0f
                : -(world.terrainExtent * 0.5f - 10.0f);

            // Kostel stoji vedle vozovky, fasadou s vezi k vychozi pozici auta
            // (model ma vez na -z, takze bez rotace miri celem proti kamere).
            // Pozice se skaluje se svetem: na fixni pozici by pri scale 8 stal
            // prakticky na kapote a jako 31 j. vysoka hmota blizko kamery by
            // sezral pulku fill rozpoctu (zmereno: 11 -> 6 FPS).
            //
            // Spodni mez u x drzi odstup od volneho pruhu vozovky i pri malem
            // meritku (|x| musi byt > roadHalf, jinak by kostel stal na ceste);
            // spodni mez u z zajisti, ze je od startu videt, ne az za horizontem.
            float churchX = -(world.terrainExtent * 0.10f);
            if (churchX > -(world.roadHalf + 14.0f)) churchX = -(world.roadHalf + 14.0f);

            float churchZ = world.terrainExtent * 0.12f;
            if (churchZ < 14.0f) churchZ = 14.0f;

            // Zapusteni o 0,3 j. skryva spaltu na zvlnenem terenu - auto ani
            // scenerie s terenem nekoliduji, vsechno stoji na rovine y=0
            // (stejne omezeni jako u rozesete scenerie).
            scene.renderables.church = resources.meshInstanceRegister(
                churchMesh,
                Mtx4::Identity().translate(churchX, -0.3f, churchZ),
                Color(196, 188, 172),   // teply kamen - odlisi kostel od sedych sloupu
                false);

            // pole ma kapacitu na kScaleMax, plni se jen prvnich columnCount
            scene.renderables.columnCount = uint32_t(world.columnCount);

            for (size_t i = 0; i < world.columnCount; ++i)
            {
                const bool leftSide = (i % 2) != 0;
                const float x = leftSide ? -laneX : laneX;
                const float z = startZ + float(i / 2) * spacing;

                Mtx4 columnModel = Mtx4::Identity().translate(x, 0.0f, z);
                if (leftSide) columnModel.rotateY(GLibpp::Math::deg2rad(180.0f));

                scene.renderables.columns[i] =
                    resources.meshInstanceRegister(columnMesh, columnModel, Color::Grayscale(0.55f), false);
            }
        }

        // --- nova scenerie rozsahleho sveta (jen pri meritku sveta > 1) ---
        // Pole kouli a kvadru rozesetych po cele zemi: dve sdilene geometrie,
        // kazda instance ma velikost/pozici zapecenou v localTransform (jako
        // sloupy - staticka scenerie, world matice Identity). Deterministicky
        // LCG s pevnym seedem misto <random>: stejny svet pri kazdem startu,
        // zadna zavislost navic. Pruh vozovky |x| < 8 zustava volny.
        if (world.sceneryCount > 0)
        {
            auto sceneryBallMesh = resources.meshRegister(MeshFactory::CreateIcosphere(1.0f, 2));
            auto sceneryBoxMesh = resources.meshRegister(MeshFactory::CreateCube(1.0f));

            const float halfExtent = world.terrainExtent * 0.5f;
            constexpr float margin = 5.0f;        // odstup od okraje zeme
            const float roadHalf = world.roadHalf; // volny pruh kolem vozovky
                                                   // (stejny, jaky teren nechava rovny)

            // pole ma kapacitu na kScaleMax, plni se jen prvnich sceneryCount
            scene.renderables.sceneryCount = uint32_t(world.sceneryCount);

            uint32_t rng = world.terrainSeed; // pevny seed - reprodukovatelny svet
            auto rand01 = [&rng]() {
                rng = rng * 1664525u + 1013904223u; // klasicky LCG (Numerical Recipes)
                return float(rng >> 8) * (1.0f / 16777216.0f);
            };

            for (size_t i = 0; i < world.sceneryCount; ++i)
            {
                // x se losuje z pasu [roadHalf, okraj] a strana zvlast -> vozovka volna
                const float side = (rand01() < 0.5f) ? -1.0f : 1.0f;
                const float x = side * (roadHalf + rand01() * (halfExtent - margin - roadHalf));
                const float z = -(halfExtent - margin) + rand01() * 2.0f * (halfExtent - margin);
                const float s = 0.5f + rand01() * 2.5f; // pudorysna velikost 0.5 .. 3.0
                const Color shade = Color::Grayscale(0.35f + rand01() * 0.4f);

                // Prvni tretina jsou koule, zbytek kvadry - SOUVISLE bloky podle
                // geometrie, aby submit faze mohla instance tehoz meshe slucovat
                // do jedne davky. Drive se stridalo (i % 3), takze nejdelsi run
                // byl 2 a neslouclo se prakticky nic.
                // Retezeni builderu: scale se aplikuje v mesh prostoru PRED translate.
                const bool ball = i < (world.sceneryCount / 3);
                Mtx4 model;
                if (ball) {
                    model = Mtx4::Identity().translate(x, s, z).scale(s);
                } else {
                    const float h = s * (0.6f + rand01() * 1.8f);
                    model = Mtx4::Identity().translate(x, h * 0.5f, z).scale(s, h, s);
                }

                scene.renderables.scenery[i] = resources.meshInstanceRegister(
                    ball ? sceneryBallMesh : sceneryBoxMesh, model, shade, false);
            }
        }
    }

    void scenePublish(const LogicState& logicState, double lastLogicTick) {

        auto& writeBuffer = logicStateBuffered.get_write_buffer();
        writeBuffer = logicState;
        writeBuffer.tickTime = lastLogicTick;
        logicStateBuffered.publish();
	}

    static void setupThreadPriority(int32_t priority)
    {
        // Nastavi prioritu JEN aktualniho vlakna.
        // To typicky zlepší stabilitu frameratu, aniž by to ničilo systém.
        HANDLE thread = GetCurrentThread();

        if (!SetThreadPriority(thread, priority)) {
            // Volitelné: lognout chybu, ale nepanikařit.
            // std::cerr << "Failed to set thread priority\n";
        }
    }

    void run()
    {

		// logic scheduler - bude volat updateLogic() s pevnou frekvenci, nezavisle na renderovani
        TimeManager timer(logicHz, true);
        TimeManager timer10Hz(10.0f);

        LogicState logicState;

        logicState.state.camera = Camera::Demo(config.fovDeg);
        logicState.state.camera.nearZ = config.nearZ;

        // vetsi svet potrebuje dal polozenou far rovinu (default kamery je 100);
        // config.farZ == 0 znamena "dopocitej z meritka sveta"
        logicState.state.camera.farZ = (config.farZ > 0.0f) ? config.farZ : world.cameraFarZ;

        setupDemoResources(logicState.state);

        running.start();

        // prvni publikovany stav musi nest platne handly - holy publish() by odeslal
        // default-konstruovany write buffer s INVALID handly
        scenePublish(logicState, 0.0);

		setupThreadPriority(THREAD_PRIORITY_HIGHEST);

        std::thread renderThread([this]() {
            setupThreadPriority(THREAD_PRIORITY_ABOVE_NORMAL);
            renderer->runLoop();
        });

        while (running.isRunning())
        {
            window->pollEvents();

            timer.tickAndDispatchAction([&](double dt, double lastLogicTick) {
                input.keyboard.update();
                updateLogic(static_cast<float>(dt), logicState.state);
                scenePublish(logicState, lastLogicTick);
             });

            timer10Hz.tickAndDispatchAction([&](double dt) {



                /*
                // test jitteru App logiky
                static std::mt19937 rng(std::random_device{}());
                std::uniform_int_distribution<int> dist(0, 10);
                int random = dist(rng);
                lagTest(random);
                */
			});

            timer.waitUntilNextStep();
        }

        renderer->stop();

        if (renderThread.joinable())
        {
            renderThread.join();
        }
    }
};
