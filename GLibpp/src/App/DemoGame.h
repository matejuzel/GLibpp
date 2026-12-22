#pragma once

#include "Scene.h"
#include "WorldParams.h"
#include "Camera.h"
#include "DrawCommand.h"
#include "DrawListSource.h"
#include "FragmentShaderId.h"
#include "GameLogic.h"
#include "Color.h"
#include "Keymap.h"
#include "Mathematics.h"
#include "Mtx4.h"
#include "Vec4.h"
#include "MeshData.h"
#include "MeshFactory.h"
#include "ModelImporter.h"
#include "ImageLoaderWin32.h"
#include "ResourceManager.h"
#include "TextureData.h"
#include "TextureFactory.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <functional>
#include <stdexcept>

// Pocatecni kamera dema: z (5, 5, 5) na pocatek, near 0,01, far 100
// (prestehovano z enginu, Camera::Demo - backlog Engine-7).
inline GLibpp::Geometry::Camera demoCamera(float fovDegrees = 45.0f)
{
    return GLibpp::Geometry::Camera(Vec4(5.0f, 5.0f, 5.0f, 1.0f), Vec4(0.0f, 0.0f, 0.0f, 1.0f),
                                    Vec4(0.0f, 1.0f, 0.0f, 0.0f), fovDegrees * 3.14159265f / 180.0f, 0.01f, 100.0f);
}

// Rovny pruh terenu pod vozovkou (MeshFactory::CreateGridHeightmap,
// heightScale): auto s terenem nekoliduje, jede po rovine y = 0, takze pod
// nim musi zustat rovina. Pruh je podel osy y mrizky, sirky 2 * half kolem
// x = centerX; za nim se teren zvedne do plne vysky pres smoothstep pas
// siroky fade - ten musi byt vyrazne sirsi nez rozestup vrcholu, jinak z
// nabehu vznikne kolma stena. half <= 0 = bez pruhu.
inline std::function<float(float, float)> roadCorridor(float half, float fade, float centerX)
{
    if (half <= 0.0f) return {};
    const float f = (fade > 0.0f) ? fade : half;
    return [half, f, centerX](float x, float) {
        const float t = (std::fabs(x - centerX) - half) / f;
        return (t <= 0.0f) ? 0.0f : ((t >= 1.0f) ? 1.0f : t * t * (3.0f - 2.0f * t));
    };
}

// Demo jako hra pro hostitele enginu: typ, ktery se preda Host::run
// (pozadavky viz GameLogic.h a DrawListSource.h).
//
// Rika, jaky stav sveta demo publikuje (Scene), jak se pripravi assety a
// pocatecni stav (setup), jak se stav posouva v kroku logiky (update), kolik
// commandu ma nejvys jeden snimek a jak se ze stavu postavi draw list
// (buildDrawList). O oknu, vlaknech a predavani stavu nevi nic - to dela
// hostitel.
//
// Objekt vlastni App. Nastaveni (svet, kamera, vzhled) plni App z configu
// pred Host::run; po startu se uz nemeni - buildDrawList bezi na render
// vlakne soubezne s update.
struct DemoGame {

    using State = Scene;

    using Color = GLibpp::Render::Color;
    using FragmentShaderId = GLibpp::Render::FragmentShaderId;
    using KeyMap = GLibpp::Core::KeyMap;
    using Camera = GLibpp::Geometry::Camera;
    using MeshFactory = GLibpp::Geometry::MeshFactory;

    // Commandu bez sloupu a scenerie: zakladni scena jich emituje ~40,
    // zbytek je rezerva.
    static constexpr size_t kDrawListBaseCommands = 128;

    // ---- svet a kamera (plni App z configu) ----

    // parametry sveta odvozene z meritka ([world] scale). Meritko je runtime;
    // pri prekladu jsou dane jen kapacity poli ve SceneRenderables
    // (WorldParams::kScaleMax).
    WorldParams world = WorldParams::ForScale(WorldParams::kScaleDefault);

    float cameraFovDeg = 45.0f;
    float cameraNearZ = 0.01f;
    float cameraFarZ = 0.0f;   // 0 = dopocitat z meritka sveta (WorldParams::cameraFarZ)

    // ---- vzhled sceny (plni App z configu) ----

    // odstin pozadi (clear)
    float clearGray = 0.4f;

    // shader assetoveho panelu a shader capture panelu (zrcadlo + hloubka).
    // Capture panely maji default nearest zamerne: u diagnostiky je
    // pixel-exaktni pohled spravnejsi nez vyhlazeny.
    FragmentShaderId panelShader = FragmentShaderId::TexturedAniso;
    FragmentShaderId capturePanelShader = FragmentShaderId::Textured;

    // Kapacita draw listu (DrawListSource.h): zaklad + sloupy + scenerie
    // podle SKUTECNEHO meritka sveta - kazda instance je jeden command.
    // Vola se jednou pri startu vykreslovani, kdy uz je world nastaveny
    // z configu a dal se nemeni.
    size_t drawListCapacity() const
    {
        return kDrawListBaseCommands + world.columnCount + world.sceneryCount;
    }

    // Jednou pred startem vykreslovani: pocatecni kamera a registrace assetu
    // dema do uloziste (po navratu se uloziste zmrazi). Scene dostane jen
    // handly instanci.
    void setup(GLibpp::Host::SetupContext& context, Scene& scene)
    {
        GLibpp::Assets::ResourceManager& resources = context.resources;

        scene.camera = demoCamera(cameraFovDeg);
        scene.camera.nearZ = cameraNearZ;

        // vetsi svet potrebuje dal polozenou far rovinu (default kamery je 100);
        // cameraFarZ == 0 znamena "dopocitej z meritka sveta"
        scene.camera.farZ = (cameraFarZ > 0.0f) ? cameraFarZ : world.cameraFarZ;

        const auto& p = scene.car.model.params;

        // vsechna 4 kola jsou geometricky shodna -> jeden sdileny mesh + jedna instance
        auto wheelMesh = resources.meshRegister(MeshFactory::CreateCylinder(p.wheelRadius, 0.4f, 12).applyTransformation(Mtx4::RotationZ(3.14159f / 2.0f)));
        auto bodyMesh = resources.meshRegister(MeshFactory::CreateCylinder(1.0f, 6, 16).applyTransformation(Mtx4::RotationX(3.14159f / 2.0f) * Mtx4::Translation(0.0f, p.wheelBase * 0.5f, 0.0f)));
        auto sphereMesh = resources.meshRegister(MeshFactory::CreateIcosphere(1.0f, 3).applyTransformation(Mtx4::Translation(0.0f, 0.5f, 0.0f) * Mtx4::Scaling(2.0f)));

        // zem: STATICKY teren podle meritka sveta ([world] scale v configu, viz
        // WorldParams.h). Generuje se jednou tady, ne kazdy frame - rovny pruh
        // sirky 2*kRoadHalf pod vozovkou, protoze auto s terenem nekoliduje
        const float terrainExtent = float(world.terrainGrid - 1) * world.terrainSpacing;
        auto waveMesh = resources.meshRegister(MeshFactory::CreateGridHeightmap(
            world.terrainGrid, world.terrainSpacing,
            world.terrainAmplitude, world.terrainSeed, world.terrainUvRepeat,
            roadCorridor(world.roadHalf, world.roadFade, terrainExtent * 0.5f)));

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
            const uint32_t w = context.width;
            const uint32_t h = context.height;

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

    // Jeden krok logiky (pevny krok step.dt sekund): ovladani auta sipkami,
    // jizda a sledovaci kamera. ESC ukonci program, Q vyhodi testovaci vyjimku.
    // Bezi na vlakne logiky soubezne s buildDrawList na render vlakne - meni
    // jen stav sveta (scene), zadny clen hry (proto const).
    void update(Scene& scene, GLibpp::Host::LogicStep& step) const
    {
        if (step.input.keyboard.wasPressed(KeyMap::KEY_ESC)) step.requestQuit();

        // Zamerna zkouska chyby herniho kodu (Stabilita-1): Q vyhodi vyjimku z
        // kroku logiky, aby se dalo kdykoli videt, jak hostitel beh ukonci a
        // jak ji main nahlasi
        if (step.input.keyboard.wasPressed(KeyMap::KEY_Q)) {
            throw std::runtime_error("testovaci vyjimka z DemoGame::update (klavesa Q)");
        }

        const float dt = step.dt;

        bool flag = true;
        if (step.input.keyboard.isDown(KeyMap::KEY_UP)) {
            scene.car.speedUp(3 * dt);
            flag = false;
        }

        if (step.input.keyboard.isDown(KeyMap::KEY_DOWN)) {
            scene.car.speedUp(-2 * dt);
            flag = false;
        }

        // pasivni dojezd ~0.6 m/s^2, skalovano dt jako sousedni vstupy
        // (drive 0.01/tick = zavisle na logicHz; pri 60 Hz je chovani shodne)
        if (flag) scene.car.speedDown(0.6f * dt);


        scene.car.run(dt);


        bool flagResetSteer = true;
        if (step.input.keyboard.isDown(KeyMap::KEY_LEFT)) {
            scene.car.steerFrontWheels(dt * 0.5f);
            flagResetSteer = false;
        }

        if (step.input.keyboard.isDown(KeyMap::KEY_RIGHT)) {
            scene.car.steerFrontWheels(-dt * 0.5f);
            flagResetSteer = false;
        }

        if (flagResetSteer) scene.car.steerFrontWheelsReset(dt);

        updateFollowCamera(scene, dt);
    }

    // follow kamera - drzi se za autem podle jeho headingu a kouka na nej;
    // pozice se dotahuje exponencialnim tlumenim (frame-rate nezavisle),
    // takze se kamera v zatacce prijemne opozdi; cil je rigidni - auto je vzdy v zaberu
    void updateFollowCamera(Scene& scene, float dt) const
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

    // Stavba snimku: interpolovana Scene -> linearni command list.
    // Vzajemne zakryti plnych trojuhelniku resi depth buffer, takze poradi
    // drawu uz neni nosne; drateny model a osy ale hloubku ignoruji (debug
    // overlay), tam poradi emitu porad rozhoduje. Budouci hierarchicky graf
    // nahradi prave tuhle metodu (flat uzly -> propagace worldu -> emit).
    void buildDrawList(GLibpp::Render::DrawList& out, const Scene& scene,
                       const GLibpp::Render::FrameInfo& frame) const
    {
        // stav framu - drawy nasleduji az za nim (viz poznamka o razeni v DrawCommand.h)
        out.setFramebuffer(frame.framebuffer);
        out.setDepthbuffer(frame.depthbuffer);
        out.setView(scene.camera.calculateViewMatrix());
        out.setProjection(Mtx4::Perspective(scene.camera.fovRad, frame.viewport.computeAspectRatio(), scene.camera.nearZ, scene.camera.farZ));
        out.setViewport(frame.viewport);
        out.clear(Color::Grayscale(clearGray));

        // world matice se pocitaji jednou a sdili je mesh i axis command
        const Mtx4 carM = scene.car.getCarMatrix();
        const Mtx4 wheelFL = scene.car.getFrontLeft();
        const Mtx4 wheelFR = scene.car.getFrontRight();
        const Mtx4 wheelBL = scene.car.getBackLeft();
        const Mtx4 wheelBR = scene.car.getBackRight();

        // --- pass 1: teren - texturovany a osvetleny (TexturedLit) ---
        // Anizotropni filtrace pres RIP-mapy: zem se dívá pod ostrym uhlem
        // az k horizontu, izotropni mip by do dalky dal rozmazanou kasi.
        // Kresli se prvni, ale poradi uz nerozhoduje - je to vyplnena
        // geometrie s hloubkou (drive drateny model, ktery hloubku ignoroval)
        out.setShader(FragmentShaderId::TexturedLit);
        out.setTexture(scene.renderables.terrainTexture);
        out.drawMesh(Mtx4::Identity(), scene.renderables.gridWave);

        // --- pass 2: texturovane panely (demonstrace SetShader + SetTexture) ---
        // staticky asset ma filtracni urovne (RIP-map), takze anizotropni
        // filtr - drzi detail i kdyz je panel v perspektive zkoseny
        out.setShader(panelShader);
        out.setTexture(scene.renderables.panelTexture);
        out.drawMesh(Mtx4::Identity(), scene.renderables.texPanel);

        // zrcadlo: framebuffer minuleho framu (kopie na konci framu, viz
        // zaver teto metody) - obsahuje i panel samotny, takze zrcadlo v zrcadle;
        // panely jedou s autem (world = carM, offset nad strechou je
        // v localTransform instance).
        //
        // Capture panely zamerne ZUSTAVAJI na nearest: jsou diagnosticke,
        // takze pixel-exaktni pohled na framebuffer je spravnejsi nez
        // vyhlazeny (a filtrace tri panelu naraz je v Debugu nad rozpoctem
        // framu - zmereno, 4 tapy na pixel stahly 60 -> 31 FPS)
        out.setShader(capturePanelShader);
        out.setTexture(scene.renderables.fbTexture);
        out.drawMesh(carM, scene.renderables.fbPanel);

        // vizualizace hloubky minuleho framu (near svetla, far cerna)
        out.setTexture(scene.renderables.depthTexture);
        out.drawMesh(carM, scene.renderables.depthPanel);

        // --- pass 3: zbytek sceny plochym Lambertem ---
        out.setShader(FragmentShaderId::Lambert);

        // drateny ram kolem zrcadla (jede s autem jako panel sam)
        out.drawMesh(carM, scene.renderables.fbPanelFrame);

        // alej sloupu z .obj (data/models) - jedna geometrie v residency
        // kreslena vickrat, pozice nesou localTransform instanci; poradi
        // vuci autu nehraje roli, vzajemne zakryti resi depth buffer.
        //
        // Iteruje se podle COUNTU, ne pres cele pole: meritko sveta je
        // runtime, takze za countem jsou INVALID handly. Ty by sice
        // drawInstance tise preskocil, ale kazdy by pritom prerusil
        // slucovaci run v submitMeshRun a rozbil davkovani.
        for (uint32_t i = 0; i < scene.renderables.columnCount; ++i)
            out.drawMesh(Mtx4::Identity(), scene.renderables.columns[i]);

        // kostel - dominanta u vozovky (pozice je v localTransform instance)
        out.drawMesh(Mtx4::Identity(), scene.renderables.church);

        // rozeseta scenerie rozsahleho sveta (koule + kvadry) - pri
        // scale == 1 je sceneryCount nula a smycka se nevykona
        for (uint32_t i = 0; i < scene.renderables.sceneryCount; ++i)
            out.drawMesh(Mtx4::Identity(), scene.renderables.scenery[i]);

        // Car
        out.drawMesh(carM, scene.renderables.carBody);

        // sphere
        out.drawMesh(Mtx4::Identity(), scene.renderables.icosphere);

        // ICR - jen v zatacce (pri rovne jizde je stred otaceni v nekonecnu)
        if (const auto icr = scene.car.getIcrTransformation())
            out.drawMesh(*icr, scene.renderables.icrBeam);

        // wheels - jedna sdilena instance kreslena 4x s ruznymi world maticemi
        out.drawMesh(wheelFL, scene.renderables.wheel);
        out.drawMesh(wheelFR, scene.renderables.wheel);
        out.drawMesh(wheelBL, scene.renderables.wheel);
        out.drawMesh(wheelBR, scene.renderables.wheel);

        // osy lokalnich prostoru objektu (Mtx4::scale je mutujici builder -> skaluje se kopie)
        const float wheelR = scene.car.model.params.wheelRadius;
        out.drawAxis(carM);
        out.drawAxis(Mtx4::Identity());
        out.drawAxis(Mtx4(wheelFL).scale(wheelR));
        out.drawAxis(Mtx4(wheelFR).scale(wheelR));
        out.drawAxis(Mtx4(wheelBL).scale(wheelR));
        out.drawAxis(Mtx4(wheelBR).scale(wheelR));

        // --- zaver snimku: zachyceni hotoveho obrazu do capture textur ---
        // Barva framebufferu 1:1 (zrcadlo vcetne panelu samotneho - Droste
        // efekt) a hloubka jako odstiny sedi (near svetla, far cerna;
        // dratene cary hloubku nezapisuji, takze na depth panelu je jen
        // plnena geometrie). fbPanel a depthPanel je sampluji PRISTI
        // snimek: zivy framebuffer samplovat nejde, clear na zacatku
        // snimku by predchozi obraz znicil.
        // Rozmer textur po zmene velikosti okna dorovna prehrani commandu
        // (viz kontrakt u Render::submitDrawList).
        out.copyColor(scene.renderables.fbTexture);
        out.copyDepthGray(scene.renderables.depthTexture);
    }
};
