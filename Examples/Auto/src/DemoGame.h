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
#include "MeshInstance.h"
#include "MeshModifier.h"
#include "AssetLoader.h"
#include "ResourceManager.h"
#include "TextureData.h"
#include "TextureFactory.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <utility>
#include <vector>

// Pocatecni kamera dema: z (5, 5, 5) na pocatek, near 0,01, far 100
// (prestehovano z enginu, Camera::Demo - backlog Engine-7).
inline GLibpp::Geometry::Camera demoCamera(float fovDegrees = 45.0f)
{
    return GLibpp::Geometry::Camera(Vec4(5.0f, 5.0f, 5.0f, 1.0f), Vec4(0.0f, 0.0f, 0.0f, 1.0f),
                                    Vec4(0.0f, 1.0f, 0.0f, 0.0f), GLibpp::Math::deg2rad(fovDegrees), 0.01f, 100.0f);
}

// Rovny pruh terenu pod vozovkou (MeshFactory::CreateGridHeightmap,
// heightScale): auto s terenem nekoliduje, jede po rovine y = 0, takze pod
// nim musi zustat rovina. Pruh je podel osy y mrizky, sirky 2 * half kolem
// x = centerX; za nim se teren zvedne do plne vysky pres smoothstep pas
// siroky fade - ten musi byt vyrazne sirsi nez rozestup vrcholu, jinak z
// nabehu vznikne kolma stena. half <= 0 = bez pruhu.
inline std::function<float(float, float)> roadCorridor(float half, float fade, float centerX)
{
    if (half <= 0.0f)
    {
        return {};
    }
    const float f = (fade > 0.0f) ? fade : half;
    return [half, f, centerX](float x, float)
    {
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
struct DemoGame
{

    using State = Scene;

    using Color = GLibpp::Core::Color;
    using FragmentShaderId = GLibpp::Assets::FragmentShaderId;
    using MeshInstance = GLibpp::Assets::MeshInstance;
    using KeyMap = GLibpp::Input::KeyMap;
    using Camera = GLibpp::Geometry::Camera;
    using MeshFactory = GLibpp::Geometry::MeshFactory;

    // Commandu jednoho snimku: scena jich emituje ~40, zbytek je rezerva. Na
    // velikosti sveta nezavisi, sloupy a scenerie jsou jeden command.
    static constexpr size_t kDrawListCommands = 128;

    // ---- svet a kamera (plni App z configu) ----

    // parametry sveta odvozene z meritka ([world] scale). Meritko je runtime;
    // strop je WorldParams::kScaleMax.
    WorldParams world = WorldParams::ForScale(WorldParams::kScaleDefault);

    float cameraFovDeg = 45.0f;
    float cameraNearZ = 0.01f;
    float cameraFarZ = 0.0f;   // 0 = dopocitat z meritka sveta (WorldParams::cameraFarZ)

    // ---- vzhled sceny (plni App z configu) ----

    // odstin pozadi (clear)
    float clearGray = 0.4f;

    // mlha v barve pozadi: druh pri startu (prepina ho klavesa F) a hustoty
    // na jednotku sveta; mlha pri zemi je o kazdych fogGroundFalloff vys 2,7x ridsi
    FogMode fogAtStart = FogMode::None;
    float fogDensity = 0.02f;
    float fogGroundDensity = 0.06f;
    float fogGroundFalloff = 3.0f;

    // shader assetoveho panelu a shader capture panelu (zrcadlo + hloubka).
    // Capture panely maji default nearest zamerne: u diagnostiky je
    // pixel-exaktni pohled spravnejsi nez vyhlazeny.
    FragmentShaderId panelShader = FragmentShaderId::TexturedAniso;
    FragmentShaderId capturePanelShader = FragmentShaderId::Textured;

    // ---- objekty sceny (plni setup, pak se nemeni) ----

    // Mesh + vzhled + misto v prostoru objektu (Assets::MeshInstance). Tady, ne
    // ve stavu: nemeni se, a stav se kopiruje pri kazdem kroku i snimku.
    struct Objects
    {
        MeshInstance gridWave;       // teren
        std::array<MeshInstance, 5> carBody;      // jeden dil = jedna barva
        std::array<MeshInstance, 2> wheelLeft;    // pneumatika a rafek; spolecne obema levym kolum
        std::array<MeshInstance, 2> wheelRight;   // tytez meshe otocene vnejsi stranou ven
        MeshInstance icosphere;
        MeshInstance icrBeam;
        MeshInstance texPanel;
        MeshInstance fbPanel;        // zrcadlo a vizualizace hloubky, v rozich obrazu
        MeshInstance depthPanel;
        MeshInstance fbPanelFrame;   // drateny ram zrcadla, kresli se s jeho matici

        // Vse, co stoji na miste po cely beh: alej sloupu, kostel a rozesete
        // koule a kvadry. Zapecena sada - jeden command a orez po skupinach.
        GLibpp::Assets::StaticSetHandle staticObjects = GLibpp::Assets::STATIC_SET_HANDLE_INVALID;

        // capture textury: na konci framu se do nich kopiruje hotovy framebuffer
        // a grayscale vizualizace hloubky (commandy CopyColor a CopyDepthGray);
        // panely je samplují s latenci 1 frame - zivy framebuffer samplovat
        // nejde, clear na zacatku framu by predchozi obraz znicil
        GLibpp::Assets::TextureHandle fbTexture    = GLibpp::Assets::TEXTURE_HANDLE_INVALID;
        GLibpp::Assets::TextureHandle depthTexture = GLibpp::Assets::TEXTURE_HANDLE_INVALID;
    };
    Objects objects;

    // Kapacita draw listu (DrawListSource.h).
    size_t drawListCapacity() const
    {
        return kDrawListCommands;
    }

    // Jednou pred startem vykreslovani: pocatecni kamera a registrace assetu
    // dema do uloziste (po navratu se uloziste zmrazi). Objekty a jejich
    // vzhled drzi clen objects, Scene jen to, co se meni.
    void setup(GLibpp::Host::SetupContext& context, Scene& scene)
    {
        scene.fog = fogAtStart;

        GLibpp::Assets::ResourceManager& resources = context.resources;

        objects = {};
        std::vector<MeshInstance> staticObjects;   // na konci setup se zapecou do sady
        scene.camera = demoCamera(cameraFovDeg);
        scene.followPosition = scene.camera.position;
        scene.camera.nearZ = cameraNearZ;

        // vetsi svet potrebuje dal polozenou far rovinu (default kamery je 100);
        // cameraFarZ == 0 znamena "dopocitej z meritka sveta"
        scene.camera.farZ = (cameraFarZ > 0.0f) ? cameraFarZ : world.cameraFarZ;

        // koule ma normaly vrcholu (hladke osvetleni, Funkce-1)
        auto smoothMesh = [&resources](GLibpp::Geometry::MeshData&& mesh)
        {
            GLibpp::Geometry::MeshModifier::SmoothNormals(mesh);
            return resources.meshRegister(std::move(mesh));
        };

        auto sphereMesh = smoothMesh(MeshFactory::CreateIcosphere(1.0f, 3).applyTransformation(Mtx4::Translation(0.0f, 0.5f, 0.0f) * Mtx4::Scaling(2.0f)));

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
        auto panelMesh = resources.meshRegister(MeshFactory::CreateQuad(kPanelMeshSize));

        // ram zrcadla: vnitrni hrana liciuje s okrajem panelu (4.3 - 2*0.15 = 4.0)
        auto panelFrameMesh = resources.meshRegister(MeshFactory::CreateQuadFrame(4.3f, 0.15f));
        auto icrMesh = resources.meshRegister(MeshFactory::CreateCube(0.1f).applyTransformation(Mtx4::Scaling(0.01f, 8.0f, 0.01f)));

        // soubory dema: slozka data v koreni repa, at se program spusti odkudkoli
        context.assets.setRoot("data", "models/sloup.obj");
        auto columnMesh = context.assets.mesh("models/sloup.obj");

        // kostel - proceduralne vygenerovany model (krizovy pudorys, vez se spici,
        // apsida); 245 vrcholu / 214 facu, ktere ObjLoader rozpada fan triangulaci.
        auto churchMesh = context.assets.mesh("models/kostel.obj");

        const GLibpp::Assets::TextureHandle panelTexture = context.assets.texture("textures/tex.jpg");

        // textura terenu: uzivatelsky asset ma prednost, jinak se vygeneruje
        // proceduralne (dlazdicovatelny sum)
        const GLibpp::Assets::TextureHandle terrainTexture = context.assets.exists("textures/teren.jpg")
            ? context.assets.texture("textures/teren.jpg")
            : resources.textureRegister(GLibpp::Assets::GenerateTerrainTexture(1024, 1024, world.terrainSeed));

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
            objects.fbTexture = resources.textureRegister(std::move(fbTex));

            GLibpp::Assets::TextureData depthTex;
            depthTex.width = w;
            depthTex.height = h;
            depthTex.pixels.assign(size_t(w) * h, 0xFF000000u);
            depthTex.dynamic = true;
            objects.depthTexture = resources.textureRegister(std::move(depthTex));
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

        // --- materialy ---
        // Teren: anizotropni filtrace pres RIP-mapy nasobena osvetlenim - zem
        // se diva pod ostrym uhlem az k horizontu, izotropni mip by do dalky
        // dal rozmazanou kasi.
        const auto terrainMaterial = resources.materialRegister({ FragmentShaderId::TexturedLit, terrainTexture });
        // Panel s obrazkem: staticky asset ma filtracni urovne (RIP-map),
        // takze anizotropni filtr - drzi detail i kdyz je panel zkoseny.
        const auto panelMaterial = resources.materialRegister({ panelShader, panelTexture });
        // Capture panely zamerne ZUSTAVAJI na nearest: jsou diagnosticke,
        // takze pixel-exaktni pohled na framebuffer je spravnejsi nez
        // vyhlazeny (a filtrace tri panelu naraz je v Debugu nad rozpoctem
        // framu - zmereno, 4 tapy na pixel stahly 60 -> 31 FPS)
        const auto mirrorMaterial = resources.materialRegister({ capturePanelShader, objects.fbTexture });
        const auto depthMaterial = resources.materialRegister({ capturePanelShader, objects.depthTexture });
        const auto wireMaterial = resources.materialRegister({ .wireframe = true });
        const auto smoothMaterial = resources.materialRegister({ FragmentShaderId::SmoothLambert });
        // vsechno ostatni nechava vychozi material (plochy Lambert)

        // teren je vyplneny a texturovany (drive drateny model vlny) - barva
        // instance slouzi uz jen jako fallback, kdyz se textura nebindne
        objects.gridWave  = MeshInstance{ waveMesh, gridWaveModel, Color::White(), terrainMaterial };
        objects.texPanel   = MeshInstance{ panelMesh, panelModel, Color::Grayscale(0.55f), panelMaterial };
        objects.fbPanel    = MeshInstance{ panelMesh, Mtx4::Identity(), Color::Grayscale(0.55f), mirrorMaterial };
        objects.depthPanel = MeshInstance{ panelMesh, Mtx4::Identity(), Color::Grayscale(0.55f), depthMaterial };

        // drateny ram zrcadla - kresli se s matici fbPanelu, takze sedi
        // presne kolem nej; wireframe cary ignoruji hloubku (debug overlay)
        objects.fbPanelFrame = MeshInstance{ panelFrameMesh, Mtx4::Identity(), Color::Grayscale(0.85f), wireMaterial };

        // auto (priprav-auto.py): karoserie ma pocatek ve stredu zadni napravy,
        // kolo ve svem stredu. Meshe jsou jen pozice, normaly se dopocitaji.
        // (Neupraveny mesh zustane v ulozisti taky; je maly a nekresli se.)
        auto carPart = [&](const char* file, const Color& color, const Mtx4& local = Mtx4::Identity())
        {
            GLibpp::Geometry::MeshData mesh = resources.meshGet(context.assets.mesh(file));
            return MeshInstance{ smoothMesh(std::move(mesh)), local, color, smoothMaterial };
        };
        objects.carBody = {
            carPart("models/auto-lak.obj", Color(200, 25, 25)),
            carPart("models/auto-tmave.obj", Color(55, 55, 60)),
            carPart("models/auto-skla.obj", Color(35, 50, 65)),
            carPart("models/auto-svetla-predni.obj", Color(240, 240, 220)),
            carPart("models/auto-svetla-zadni.obj", Color(255, 60, 40)) };
        objects.wheelLeft = {
            carPart("models/auto-kolo-pneumatika.obj", Color(40, 40, 40)),
            carPart("models/auto-kolo-rafek.obj", Color(150, 150, 155)) };
        objects.wheelRight = objects.wheelLeft;
        for (MeshInstance& part : objects.wheelRight)
        {
            part.localTransform = Mtx4::RotationY(GLibpp::Math::deg2rad(180.0f));
        }

        objects.icosphere = MeshInstance{ sphereMesh, Mtx4::Identity(), Color::Grayscale(0.7f), smoothMaterial };
        objects.icrBeam   = MeshInstance{ icrMesh };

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
            if (churchX > -(world.roadHalf + 14.0f))
            {
                churchX = -(world.roadHalf + 14.0f);
            }

            float churchZ = world.terrainExtent * 0.12f;
            if (churchZ < 14.0f)
            {
                churchZ = 14.0f;
            }

            // Zapusteni o 0,3 j. skryva spaltu na zvlnenem terenu - auto ani
            // scenerie s terenem nekoliduji, vsechno stoji na rovine y=0
            // (stejne omezeni jako u rozesete scenerie).
            staticObjects.push_back(MeshInstance{ churchMesh,
                Mtx4::Identity().translate(churchX, -0.3f, churchZ),
                Color(196, 188, 172) });   // teply kamen - odlisi kostel od sedych sloupu

            for (size_t i = 0; i < world.columnCount; ++i)
            {
                const bool leftSide = (i % 2) != 0;
                const float x = leftSide ? -laneX : laneX;
                const float z = startZ + float(i / 2) * spacing;

                Mtx4 columnModel = Mtx4::Identity().translate(x, 0.0f, z);
                if (leftSide)
                {
                    columnModel.rotateY(GLibpp::Math::deg2rad(180.0f));
                }

                staticObjects.push_back(MeshInstance{ columnMesh, columnModel, Color::Grayscale(0.55f) });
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
            auto sceneryBallMesh = smoothMesh(MeshFactory::CreateIcosphere(1.0f, 2));
            auto sceneryBoxMesh = resources.meshRegister(MeshFactory::CreateCube(1.0f));

            const float halfExtent = world.terrainExtent * 0.5f;
            constexpr float margin = 5.0f;        // odstup od okraje zeme
            const float roadHalf = world.roadHalf; // volny pruh kolem vozovky
                                                   // (stejny, jaky teren nechava rovny)

            uint32_t rng = world.terrainSeed; // pevny seed - reprodukovatelny svet
            auto rand01 = [&rng]()
            {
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
                if (ball)
                {
                    model = Mtx4::Identity().translate(x, s, z).scale(s);
                }
                else
                {
                    const float h = s * (0.6f + rand01() * 1.8f);
                    model = Mtx4::Identity().translate(x, h * 0.5f, z).scale(s, h, s);
                }

                staticObjects.push_back(MeshInstance{ ball ? sceneryBallMesh : sceneryBoxMesh, model, shade,
                                                      ball ? smoothMaterial : GLibpp::Assets::MATERIAL_HANDLE_INVALID });
            }
        }

        objects.staticObjects = resources.staticSetRegister(staticObjects);
    }

    // Jeden krok logiky (pevny krok step.dt sekund): ovladani auta sipkami,
    // jizda a sledovaci kamera, kolem ktere se jde rozhlizet mysi (kliknuti
    // zamkne kurzor, prvni ESC ho pusti). Kolecko mysi meni
    // vzdalenost kamery, F prepina mlhu, P panely v rozich.
    // ESC ukonci program, Q vyhodi testovaci vyjimku.
    // Bezi na vlakne logiky soubezne s buildDrawList na render vlakne - meni
    // jen stav sveta (scene), zadny clen hry (proto const).
    void update(Scene& scene, GLibpp::Host::LogicStep& step) const
    {
        if (step.input.keyboard.wasPressed(KeyMap::KEY_ESC))
        {
            step.requestQuit();
        }
        if (step.input.keyboard.wasPressed(KeyMap::KEY_F))
        {
            scene.fog = static_cast<FogMode>((static_cast<int>(scene.fog) + 1) % static_cast<int>(FogMode::Count));
        }

        if (step.input.keyboard.wasPressed(KeyMap::KEY_P))
        {
            scene.panels = !scene.panels;
        }

        // Zamerna zkouska chyby herniho kodu (Stabilita-1): Q vyhodi vyjimku z
        // kroku logiky, aby se dalo kdykoli videt, jak hostitel beh ukonci a
        // jak ji main nahlasi
        if (step.input.keyboard.wasPressed(KeyMap::KEY_Q))
        {
            throw std::runtime_error("testovaci vyjimka z DemoGame::update (klavesa Q)");
        }

        const float dt = step.dt;

        bool flag = true;
        if (step.input.keyboard.isDown(KeyMap::KEY_UP))
        {
            scene.car.speedUp(3 * dt);
            flag = false;
        }

        if (step.input.keyboard.isDown(KeyMap::KEY_DOWN))
        {
            scene.car.speedUp(-2 * dt);
            flag = false;
        }

        // pasivni dojezd ~0.6 m/s^2, skalovano dt jako sousedni vstupy
        // (drive 0.01/tick = zavisle na logicHz; pri 60 Hz je chovani shodne)
        if (flag)
        {
            scene.car.speedDown(0.6f * dt);
        }


        scene.car.run(dt);


        bool flagResetSteer = true;
        if (step.input.keyboard.isDown(KeyMap::KEY_LEFT))
        {
            scene.car.steerFrontWheels(dt * 0.5f);
            flagResetSteer = false;
        }

        if (step.input.keyboard.isDown(KeyMap::KEY_RIGHT))
        {
            scene.car.steerFrontWheels(-dt * 0.5f);
            flagResetSteer = false;
        }

        if (flagResetSteer)
        {
            scene.car.steerFrontWheelsReset(dt);
        }

        // bez zamceneho kurzoru (kliknuti do okna) se mysi nerozhlizi
        const GLibpp::Input::Mouse& mouse = step.input.mouse;
        scene.look.update(mouse.isLocked() ? mouse.motionX() : 0, mouse.isLocked() ? mouse.motionY() : 0, dt);

        // kolecko k sobe / od sebe: kazdy zoubek o desetinu dal / bliz
        if (mouse.wheel() != 0.0f)
        {
            scene.followDistance = std::clamp(scene.followDistance * std::pow(0.9f, mouse.wheel()), kMinFollowDistance, kMaxFollowDistance);
        }

        updateFollowCamera(scene, dt);
    }

    static constexpr float kMinFollowDistance = 4.0f;   // zad auta je 0,63 m za napravou
    static constexpr float kMaxFollowDistance = 25.0f;

    // follow kamera - drzi se za autem podle jeho headingu a kouka na nej;
    // pozice se dotahuje exponencialnim tlumenim (frame-rate nezavisle),
    // takze se kamera v zatacce prijemne opozdi; cil je rigidni - auto je vzdy v zaberu
    void updateFollowCamera(Scene& scene, float dt) const
    {
        constexpr float heightPart   = 0.3f;  // vyska kamery nad autem, dil vzdalenosti
        constexpr float lookAtHeight = 0.6f;  // cil nad stredem kol
        constexpr float stiffness    = 5.0f;  // dotahovani [1/s]: pri rychlosti v zaostava kamera o v / 5

        Vec4 carPos = scene.car.model.getPosition();
        Vec4 forward = scene.car.model.getHeading() * Vec4(0.0f, 0.0f, 1.0f, 0.0f);

        Vec4 desired = carPos - forward * scene.followDistance + Vec4(0.0f, scene.followDistance * heightPart, 0.0f, 0.0f);

        float alpha = 1.0f - std::exp(-stiffness * dt);
        scene.followPosition = Lerp(scene.followPosition, desired, alpha);

        // rozhlizeni mysi obehne kameru kolem auta; bez nej zustane, kde je
        const Vec4 target = carPos + Vec4(0.0f, lookAtHeight, 0.0f, 0.0f);
        scene.camera.lookAtFrom(scene.look.place(scene.followPosition, target), target);
    }

    // Matice panelu (quad o strane kPanelMeshSize) v hornim rohu obrazu, v
    // prostoru kamery: side +1 vpravo, -1 vlevo. Panel ma pomer stran obrazu a
    // zabira kPanelPart jeho vysky i sirky. Stoji hned za near rovinou
    // (ve dvojnasobku nearZ): zakryje ho jen to, co je kamere jeste bliz.
    static constexpr float kPanelMeshSize = 4.0f;
    static constexpr float kPanelPart = 0.26f;
    static constexpr float kPanelMargin = 0.03f;   // mezera od okraju, dil vysky obrazu
    static Mtx4 cornerPanel(const Camera& camera, float aspect, float side)
    {
        const float distance = 2.0f * camera.nearZ;
        const float imageH = 2.0f * distance * std::tan(camera.fovRad * 0.5f);
        const float imageW = imageH * aspect;
        const float x = 0.5f * imageW * (1.0f - kPanelPart) - kPanelMargin * imageH;
        const float y = 0.5f * imageH * (1.0f - kPanelPart) - kPanelMargin * imageH;
        return Mtx4::Translation(side * x, y, -distance)
            * Mtx4::Scaling(kPanelPart * imageW / kPanelMeshSize, kPanelPart * imageH / kPanelMeshSize, 1.0f);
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
        if (scene.fog == FogMode::Distance)
        {
            out.setFog(Color::Grayscale(clearGray), fogDensity);
        }
        if (scene.fog == FogMode::Ground)
        {
            out.setHeightFog(Color::Grayscale(clearGray), fogGroundDensity, 0.0f, fogGroundFalloff);
        }

        // world matice se pocitaji jednou a sdili je mesh i axis command
        const Mtx4 carM = scene.car.getCarMatrix();
        const Mtx4 wheelFL = scene.car.getFrontLeft();
        const Mtx4 wheelFR = scene.car.getFrontRight();
        const Mtx4 wheelBL = scene.car.getBackLeft();
        const Mtx4 wheelBR = scene.car.getBackRight();

        // Jak se co kresli (shader, textura, drat), rika material instance ze
        // setup; tady se resi jen co a kde.

        // teren: kresli se prvni, ale poradi uz nerozhoduje - je to vyplnena
        // geometrie s hloubkou (drive drateny model, ktery hloubku ignoroval)
        out.drawMesh(Mtx4::Identity(), objects.gridWave);

        // panel s obrazkem
        out.drawMesh(Mtx4::Identity(), objects.texPanel);

        // sloupy, kostel a rozeseta scenerie; poradi vuci autu nehraje roli,
        // vzajemne zakryti resi depth buffer
        out.drawStatic(objects.staticObjects);

        // Car
        for (const MeshInstance& part : objects.carBody)
        {
            out.drawMesh(carM, part);
        }

        // sphere
        out.drawMesh(Mtx4::Identity(), objects.icosphere);

        // ICR - jen v zatacce (pri rovne jizde je stred otaceni v nekonecnu)
        if (const auto icr = scene.car.getIcrTransformation())
        {
            out.drawMesh(*icr, objects.icrBeam);
        }

        // kola - tytez meshe 4x, prava jsou otocena vnejsi stranou ven; po
        // dilech, at jde kazdy dil jednou davkou
        for (size_t part = 0; part < objects.wheelLeft.size(); ++part)
        {
            out.drawMesh(wheelFL, objects.wheelLeft[part]);
            out.drawMesh(wheelBL, objects.wheelLeft[part]);
            out.drawMesh(wheelFR, objects.wheelRight[part]);
            out.drawMesh(wheelBR, objects.wheelRight[part]);
        }

        // osy lokalnich prostoru objektu (Mtx4::scale je mutujici builder -> skaluje se kopie)
        const float wheelR = scene.car.model.params.wheelRadius;
        out.drawAxis(carM);
        out.drawAxis(Mtx4::Identity());
        out.drawAxis(Mtx4(wheelFL).scale(wheelR));
        out.drawAxis(Mtx4(wheelFR).scale(wheelR));
        out.drawAxis(Mtx4(wheelBL).scale(wheelR));
        out.drawAxis(Mtx4(wheelBR).scale(wheelR));

        // --- panely v rozich obrazu ---
        // Skryte panely (klavesa P) nestoji nic: nekresli se a obraz se pro ne
        // ani nezachytava. Prvni snimek po ukazani ma proto v panelech jeste
        // obraz z doby, kdy zmizely.
        if (!scene.panels)
        {
            return;
        }

        // Kresli se v prostoru kamery (view = Identity), takze na pohybu auta
        // ani kamery nezavisi. Vpravo zrcadlo: obraz minuleho snimku vcetne
        // panelu samotneho. Vlevo jeho hloubka (near svetla, far cerna).
        const float aspect = frame.viewport.computeAspectRatio();
        const Mtx4 rightCorner = cornerPanel(scene.camera, aspect, 1.0f);
        if (scene.fog != FogMode::None)
        {
            out.setFog(Color::Grayscale(clearGray), 0.0f);   // displeje mlha nezahali
        }
        out.setView(Mtx4::Identity());
        out.drawMesh(rightCorner, objects.fbPanel);
        out.drawMesh(cornerPanel(scene.camera, aspect, -1.0f), objects.depthPanel);
        out.drawMesh(rightCorner, objects.fbPanelFrame);

        // --- zaver snimku: zachyceni hotoveho obrazu do capture textur ---
        // Barva framebufferu 1:1 (zrcadlo vcetne panelu samotneho - Droste
        // efekt) a hloubka jako odstiny sedi (near svetla, far cerna;
        // dratene cary hloubku nezapisuji, takze na depth panelu je jen
        // plnena geometrie). fbPanel a depthPanel je sampluji PRISTI
        // snimek: zivy framebuffer samplovat nejde, clear na zacatku
        // snimku by predchozi obraz znicil.
        // Rozmer textur po zmene velikosti okna dorovna prehrani commandu
        // (viz kontrakt u Render::submitDrawList).
        out.copyColor(objects.fbTexture);
        out.copyDepthGray(objects.depthTexture);
    }
};
