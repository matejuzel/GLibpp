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
#include "Utf8Path.h"
#include "ResourceManager.h"
#include "SceneDescription.h"
#include "SceneReader.h"
#include "TextureData.h"
#include "TextureFactory.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

// Pocatecni kamera dema: z (5, 5, 5) na pocatek, near 0,01, far 100
// (prestehovano z enginu, Camera::Demo - backlog Engine-7).
inline GLibpp::Geometry::Camera demoCamera(float fovDegrees = 45.0f)
{
    const Vec4 position(5.0f, 5.0f, 5.0f, 1.0f);
    const Vec4 target(0.0f, 0.0f, 0.0f, 1.0f);
    const Vec4 up(0.0f, 1.0f, 0.0f, 0.0f);
    const float nearZ = 0.01f;
    const float farZ = 100.0f;
    return GLibpp::Geometry::Camera(position, target, up, GLibpp::Math::deg2rad(fovDegrees), nearZ, farZ);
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
    const float fadeWidth = (fade > 0.0f) ? fade : half;
    return [half, fadeWidth, centerX](float x, float)
    {
        const float t = (std::fabs(x - centerX) - half) / fadeWidth;   // 0 na kraji pruhu, 1 za nabehem
        if (t <= 0.0f)
        {
            return 0.0f;
        }
        if (t >= 1.0f)
        {
            return 1.0f;
        }
        return t * t * (3.0f - 2.0f * t);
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
    using Keyboard = GLibpp::Input::Keyboard;
    using KeyMap = GLibpp::Input::KeyMap;
    using Camera = GLibpp::Geometry::Camera;
    using MeshData = GLibpp::Geometry::MeshData;
    using MeshFactory = GLibpp::Geometry::MeshFactory;
    using MeshHandle = GLibpp::Assets::MeshHandle;
    using MaterialHandle = GLibpp::Assets::MaterialHandle;
    using TextureHandle = GLibpp::Assets::TextureHandle;

    // Commandu jednoho snimku: scena jich emituje ~40, zbytek je rezerva. Na
    // velikosti sveta nezavisi, sloupy a scenerie jsou jeden command.
    static constexpr size_t kDrawListCommands = 128;

    // stojici objekty dema, ve slozce data
    static constexpr const char* kSceneFile = "auto.json";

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

        // capture textury (registerCaptureTexture): na konci framu se do nich kopiruje hotovy framebuffer
        // a grayscale vizualizace hloubky (commandy CopyColor a CopyDepthGray);
        // panely je sampluji s latenci 1 frame - zivy framebuffer samplovat
        // nejde, clear na zacatku framu by predchozi obraz znicil
        TextureHandle fbTexture = GLibpp::Assets::TEXTURE_HANDLE_INVALID;
        TextureHandle depthTexture = GLibpp::Assets::TEXTURE_HANDLE_INVALID;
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
        placeCamera(scene);

        // soubory dema: slozka data v koreni repa, at se program spusti odkudkoli
        context.assets.setRoot("data", kSceneFile);

        GLibpp::Assets::ResourceManager& resources = context.resources;
        const MaterialHandle smoothMaterial = resources.materialRegister({
            .shader = FragmentShaderId::SmoothLambert,
        });

        objects = {};
        objects.gridWave = createTerrain(context);
        createPanels(context);
        createCar(context, smoothMaterial);

        const Mtx4 spherePlace = Mtx4::Translation(0.0f, 0.5f, 0.0f) * Mtx4::Scaling(2.0f);
        objects.icosphere = MeshInstance{
            .mesh = registerSmooth(resources, MeshFactory::CreateIcosphere(1.0f, 3).applyTransformation(spherePlace)),
            .color = Color::Grayscale(0.7f),
            .material = smoothMaterial,
        };

        // Zapece se do jedne sady: jeden command a orez po skupinach.
        objects.staticObjects = resources.staticSetRegister(standingObjects(context, smoothMaterial));
    }

    void placeCamera(Scene& scene) const
    {
        scene.camera = demoCamera(cameraFovDeg);
        scene.camera.nearZ = cameraNearZ;
        // vetsi svet potrebuje dal polozenou far rovinu (default kamery je 100);
        // cameraFarZ == 0 znamena "dopocitej z meritka sveta"
        scene.camera.farZ = (cameraFarZ > 0.0f) ? cameraFarZ : world.cameraFarZ;
        scene.followPosition = scene.camera.position.rounded();
    }

    // Zaregistruje mesh s normalami vrcholu (hladke osvetleni, Funkce-1).
    static MeshHandle registerSmooth(GLibpp::Assets::ResourceManager& resources, MeshData&& mesh)
    {
        GLibpp::Geometry::MeshModifier::SmoothNormals(mesh);
        return resources.meshRegister(std::move(mesh));
    }

    // Zem: STATICKY teren podle meritka sveta ([world] scale v configu, viz
    // WorldParams.h). Generuje se jednou tady, ne kazdy snimek. Pod vozovkou je
    // rovny pruh sirky 2 * roadHalf, protoze auto s terenem nekoliduje.
    MeshInstance createTerrain(GLibpp::Host::SetupContext& context) const
    {
        GLibpp::Assets::ResourceManager& resources = context.resources;

        // mrizka ma v mesh prostoru souradnice 0 az strana
        const float side = float(world.terrainGrid - 1) * world.terrainSpacing;
        const MeshHandle mesh = resources.meshRegister(MeshFactory::CreateGridHeightmap(
            world.terrainGrid,
            world.terrainSpacing,
            world.terrainAmplitude,
            world.terrainSeed,
            world.terrainUvRepeat,
            roadCorridor(world.roadHalf, world.roadFade, side * 0.5f)));

        // vlastni obrazek ma prednost, jinak se textura vygeneruje (dlazdicovatelny sum)
        const char* const imageFile = "textures/teren.jpg";
        const TextureHandle terrainTexture = context.assets.exists(imageFile)
            ? context.assets.texture(imageFile)
            : resources.textureRegister(GLibpp::Assets::GenerateTerrainTexture(1024, 1024, world.terrainSeed));

        // Anizotropni filtrace pres RIP-mapy nasobena osvetlenim: zem se diva
        // pod ostrym uhlem az k horizontu, izotropni mip by do dalky dal
        // rozmazanou kasi.
        const MaterialHandle material = resources.materialRegister({
            .shader = FragmentShaderId::TexturedLit,
            .texture = terrainTexture,
        });

        // Stred mrizky jde na pocatek. Teren lezi v mesh prostoru v rovine XY
        // licem (a vyskami) k +Z; otoceni o -90 stupnu kolem X ho polozi licem
        // NAHORU (+Z -> +Y). Objekty stojici na rovine y = 0 mimo pruh (kostel,
        // scenerie) s reliefem nesedi - backlog Chyba-16.
        const float center = world.terrainExtent * 0.5f;
        const Mtx4 place = Mtx4::Identity()
            .rotateX(GLibpp::Math::deg2rad(-90.0f))
            .translate(-center, -center, 0.0f);

        return MeshInstance{
            .mesh = mesh,
            .localTransform = place,
            .color = Color::White(),   // jen kdyby textura chybela
            .material = material,
        };
    }

    // Panel s obrazkem v prostoru sveta a dva panely v rozich obrazu
    // (zrcadlo s ramem a hloubka); vsechny tri maji tutez sit.
    void createPanels(GLibpp::Host::SetupContext& context)
    {
        GLibpp::Assets::ResourceManager& resources = context.resources;
        const MeshHandle panelMesh = resources.meshRegister(MeshFactory::CreateQuad(kPanelMeshSize));

        const TextureHandle panelTexture = context.assets.texture("textures/tex.jpg");
        const MaterialHandle panelMaterial = resources.materialRegister({
            .shader = panelShader,
            .texture = panelTexture,
        });
        // Stoji na zemi kousek od pocatku, celem k vychozi pozici kamery: quad
        // ma lic k +Z a kamera se diva od -z, proto otoceni o 180 st. kolem Y.
        // Bez nej by byl videt z rubu a fotka na nem zrcadlove prevracena.
        const Mtx4 panelPlace = Mtx4::Identity()
            .translate(4.0f, 2.0f, 4.0f)
            .rotateY(GLibpp::Math::deg2rad(180.0f));
        objects.texPanel = MeshInstance{
            .mesh = panelMesh,
            .localTransform = panelPlace,
            .color = Color::Grayscale(0.55f),
            .material = panelMaterial,
        };

        objects.fbTexture = registerCaptureTexture(context, 0xFF303030u);
        objects.depthTexture = registerCaptureTexture(context, 0xFF000000u);
        // Capture panely zamerne ZUSTAVAJI na nearest: jsou diagnosticke, takze
        // pixel-exaktni pohled na framebuffer je spravnejsi nez vyhlazeny (a
        // filtrace tri panelu naraz je v Debugu nad rozpoctem snimku -
        // zmereno, 4 tapy na pixel stahly 60 -> 31 FPS).
        const MaterialHandle mirrorMaterial = resources.materialRegister({
            .shader = capturePanelShader,
            .texture = objects.fbTexture,
        });
        const MaterialHandle depthMaterial = resources.materialRegister({
            .shader = capturePanelShader,
            .texture = objects.depthTexture,
        });
        objects.fbPanel = MeshInstance{
            .mesh = panelMesh,
            .color = Color::Grayscale(0.55f),
            .material = mirrorMaterial,
        };
        objects.depthPanel = MeshInstance{
            .mesh = panelMesh,
            .color = Color::Grayscale(0.55f),
            .material = depthMaterial,
        };

        // Drateny ram zrcadla se kresli s matici fbPanelu, takze sedi presne
        // kolem nej: vnitrni hrana liciuje s okrajem panelu. Dratene cary
        // ignoruji hloubku (debug overlay).
        constexpr float kFrameWidth = 0.15f;
        constexpr float kFrameSize = 4.3f;   // kPanelMeshSize + 2 * kFrameWidth
        const MaterialHandle wireMaterial = resources.materialRegister({ .wireframe = true });
        objects.fbPanelFrame = MeshInstance{
            .mesh = resources.meshRegister(MeshFactory::CreateQuadFrame(kFrameSize, kFrameWidth)),
            .color = Color::Grayscale(0.85f),
            .material = wireMaterial,
        };
    }

    // Textura velka jako okno, do ktere se na konci snimku zachyti jeho obraz
    // nebo hloubka; barvu placeholder je videt jen prvni snimek. Data v
    // ulozisti jen zakladaji texturu v backendu - po zmene velikosti okna si
    // rozmer dorovna zachyceni samo.
    static TextureHandle registerCaptureTexture(GLibpp::Host::SetupContext& context, uint32_t placeholder)
    {
        GLibpp::Assets::TextureData capture;
        capture.width = context.width;
        capture.height = context.height;
        capture.pixels.assign(size_t(context.width) * context.height, placeholder);
        capture.dynamic = true;   // plni ji zachyceni snimku -> zadne filtracni urovne
        return context.resources.textureRegister(std::move(capture));
    }

    // Auto (priprav-auto.py): karoserie ma pocatek ve stredu zadni napravy,
    // kolo ve svem stredu.
    void createCar(GLibpp::Host::SetupContext& context, MaterialHandle smoothMaterial)
    {
        // Meshe v souborech jsou jen pozice, normaly se dopocitaji. (Neupraveny
        // mesh zustane v ulozisti taky; je maly a nekresli se.)
        const auto carPart = [&](const char* file, const Color& color)
        {
            MeshData mesh = context.resources.meshGet(context.assets.mesh(file));
            return MeshInstance{
                .mesh = registerSmooth(context.resources, std::move(mesh)),
                .color = color,
                .material = smoothMaterial,
            };
        };
        objects.carBody = {
            carPart("models/auto-lak.obj", Color(200, 25, 25)),
            carPart("models/auto-tmave.obj", Color(55, 55, 60)),
            carPart("models/auto-skla.obj", Color(35, 50, 65)),
            carPart("models/auto-svetla-predni.obj", Color(240, 240, 220)),
            carPart("models/auto-svetla-zadni.obj", Color(255, 60, 40)),
        };
        objects.wheelLeft = {
            carPart("models/auto-kolo-pneumatika.obj", Color(40, 40, 40)),
            carPart("models/auto-kolo-rafek.obj", Color(150, 150, 155)),
        };
        objects.wheelRight = objects.wheelLeft;
        for (MeshInstance& part : objects.wheelRight)
        {
            part.localTransform = Mtx4::RotationY(GLibpp::Math::deg2rad(180.0f));
        }

        // svisly paprsek ve stredu otaceni auta (ICR)
        const Mtx4 beamShape = Mtx4::Scaling(0.01f, 8.0f, 0.01f);
        objects.icrBeam = MeshInstance{
            .mesh = context.resources.meshRegister(MeshFactory::CreateCube(0.1f).applyTransformation(beamShape)),
        };
    }

    // ---- stojici objekty (kostel, alej sloupu, rozesete koule a kvadry) ----

    // Rozmisteni popisuje scena data/auto.json (format viz SceneDescription.h). Tvary
    // "koule" (polomer 1) a "kvadr" (hrana 1) sklada demo samo, materialy, kusy terenu
    // ani svetla ve scene neumi. Scena je pro nejvetsi svet: co stoji mimo teren pri
    // nastavenem meritku, se vynecha.
    // Kostel je kousek zapusteny, zakryva to sparu na zvlnenem terenu - objekty s
    // terenem nekoliduji, vsechno stoji na rovine y = 0 (backlog Chyba-16).
    std::vector<MeshInstance> standingObjects(GLibpp::Host::SetupContext& context, MaterialHandle smoothMaterial) const
    {
        using namespace GLibpp::Assets;

        const SceneDescription description = readScene(GLibpp::Core::pathFromUtf8(context.assets.path(kSceneFile)));
        warnUnknownSections(description, {}, {});
        if (!description.pieces.empty() || !description.materials.empty())
        {
            throw std::runtime_error(std::string(kSceneFile) + ": demo neumi ve scene \"materials\" ani \"pieces\"");
        }

        std::unordered_map<std::string, std::vector<MeshInstance>> models;
        for (const SceneModel& model : description.models)
        {
            for (const ScenePart& part : model.parts)
            {
                models[model.name].push_back(scenePart(context, part, smoothMaterial));
            }
        }

        std::vector<MeshInstance> placed;
        const auto place = [&](const std::string& model, const Mtx4& transform, const Color& color)
        {
            if (!isOnTerrain(transform))
            {
                return;
            }
            for (MeshInstance part : models[model])
            {
                part.localTransform = transform;
                part.color = color;
                placed.push_back(part);
            }
        };
        for (const SceneObject& object : description.objects)
        {
            place(object.model, object.transform, object.color.value_or(Color::White()));
        }
        for (const SceneScatter& scatter : description.scatter)
        {
            for (const ScenePlacement& item : scatter.places)
            {
                place(scatter.model, item.transform, item.color);
            }
        }
        return placed;
    }

    static MeshInstance scenePart(GLibpp::Host::SetupContext& context, const GLibpp::Assets::ScenePart& part,
        MaterialHandle smoothMaterial)
    {
        MeshInstance instance{};
        instance.visibleFrom = part.visibleFrom;
        instance.visibleTo = part.visibleTo;
        if (part.shape == "koule")
        {
            instance.mesh = registerSmooth(context.resources, MeshFactory::CreateIcosphere(1.0f, 2));
            instance.material = smoothMaterial;
        }
        else if (part.shape == "kvadr")
        {
            instance.mesh = context.resources.meshRegister(MeshFactory::CreateCube(1.0f));
        }
        else if (part.shape.empty())
        {
            instance.mesh = context.assets.mesh(part.mesh);
        }
        else
        {
            throw std::runtime_error(std::string(kSceneFile) + ": demo nezna tvar \"" + part.shape + "\"");
        }
        return instance;
    }

    bool isOnTerrain(const Mtx4& place) const
    {
        const Vec4 position = place * Vec4(0.0f, 0.0f, 0.0f, 1.0f);
        const float edge = world.terrainExtent * 0.5f;
        return std::fabs(position.x) <= edge && std::fabs(position.z) <= edge;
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
        updateSwitches(scene, step.input.keyboard);
        drive(scene.car, step.input.keyboard, step.dt);
        lookAround(scene, step.input.mouse, step.dt);
        updateFollowCamera(scene, step.dt);
    }

    static void updateSwitches(Scene& scene, const Keyboard& keyboard)
    {
        if (keyboard.wasPressed(KeyMap::KEY_F))
        {
            const int next = (static_cast<int>(scene.fog) + 1) % static_cast<int>(FogMode::Count);
            scene.fog = static_cast<FogMode>(next);
        }
        if (keyboard.wasPressed(KeyMap::KEY_P))
        {
            scene.panels = !scene.panels;
        }

        // Zamerna zkouska chyby herniho kodu (Stabilita-1): Q vyhodi vyjimku z
        // kroku logiky, aby se dalo kdykoli videt, jak hostitel beh ukonci a
        // jak ji main nahlasi
        if (keyboard.wasPressed(KeyMap::KEY_Q))
        {
            throw std::runtime_error("testovaci vyjimka z DemoGame::update (klavesa Q)");
        }
    }

    // Sipky: plyn a brzda, pak jizda, pak rejd (projevi se dalsim krokem).
    static void drive(Car& car, const Keyboard& keyboard, float dt)
    {
        const bool forward = keyboard.isDown(KeyMap::KEY_UP);
        const bool backward = keyboard.isDown(KeyMap::KEY_DOWN);
        if (forward)
        {
            car.speedUp(3 * dt);
        }
        if (backward)
        {
            car.speedUp(-2 * dt);
        }
        if (!forward && !backward)
        {
            car.speedDown(0.6f * dt);   // pasivni dojezd, m/s^2
        }

        car.run(dt);

        const bool left = keyboard.isDown(KeyMap::KEY_LEFT);
        const bool right = keyboard.isDown(KeyMap::KEY_RIGHT);
        if (left)
        {
            car.steerFrontWheels(dt * 0.5f);
        }
        if (right)
        {
            car.steerFrontWheels(-dt * 0.5f);
        }
        if (!left && !right)
        {
            car.steerFrontWheelsReset(dt);
        }
    }

    static void lookAround(Scene& scene, const GLibpp::Input::Mouse& mouse, float dt)
    {
        // bez zamceneho kurzoru (kliknuti do okna) se mysi nerozhlizi
        const int motionX = mouse.isLocked() ? mouse.motionX() : 0;
        const int motionY = mouse.isLocked() ? mouse.motionY() : 0;
        scene.look.update(motionX, motionY, dt);

        // kolecko k sobe / od sebe: kazdy zoubek o desetinu dal / bliz
        if (mouse.wheel() != 0.0f)
        {
            const float distance = scene.followDistance * std::pow(0.9f, mouse.wheel());
            scene.followDistance = std::clamp(distance, kMinFollowDistance, kMaxFollowDistance);
        }
    }

    static constexpr float kMinFollowDistance = 4.0f;   // zad auta je 0,63 m za napravou
    static constexpr float kMaxFollowDistance = 25.0f;

    // follow kamera - drzi se za autem podle jeho headingu a kouka na nej;
    // pozice se dotahuje exponencialnim tlumenim (frame-rate nezavisle),
    // takze se kamera v zatacce prijemne opozdi; cil je rigidni - auto je vzdy v zaberu
    void updateFollowCamera(Scene& scene, float dt) const
    {
        constexpr float kHeightPart = 0.3f;     // vyska kamery nad autem, dil vzdalenosti
        constexpr float kLookAtHeight = 0.6f;   // cil nad stredem kol
        constexpr float kStiffness = 5.0f;      // dotahovani [1/s]: pri rychlosti v zaostava kamera o v / 5

        const Vec4 carPosition = scene.car.model.getPosition();
        const Vec4 forward = scene.car.model.getHeading() * Vec4(0.0f, 0.0f, 1.0f, 0.0f);
        const Vec4 above(0.0f, scene.followDistance * kHeightPart, 0.0f, 0.0f);
        const Vec4 desired = carPosition - forward * scene.followDistance + above;

        const float alpha = 1.0f - std::exp(-kStiffness * dt);
        scene.followPosition = Lerp(scene.followPosition, desired, alpha);

        // rozhlizeni mysi obehne kameru kolem auta; bez nej zustane, kde je
        const Vec4 target = carPosition + Vec4(0.0f, kLookAtHeight, 0.0f, 0.0f);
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
        const float imageHeight = 2.0f * distance * std::tan(camera.fovRad * 0.5f);
        const float imageWidth = imageHeight * aspect;
        const float x = 0.5f * imageWidth * (1.0f - kPanelPart) - kPanelMargin * imageHeight;
        const float y = 0.5f * imageHeight * (1.0f - kPanelPart) - kPanelMargin * imageHeight;
        const float scaleX = kPanelPart * imageWidth / kPanelMeshSize;
        const float scaleY = kPanelPart * imageHeight / kPanelMeshSize;
        return Mtx4::Translation(side * x, y, -distance) * Mtx4::Scaling(scaleX, scaleY, 1.0f);
    }

    // Stavba snimku: interpolovana Scene -> linearni command list.
    // Vzajemne zakryti plnych trojuhelniku resi depth buffer, takze poradi
    // drawu uz neni nosne; drateny model a osy ale hloubku ignoruji (debug
    // overlay), tam poradi emitu porad rozhoduje. Budouci hierarchicky graf
    // nahradi prave tuhle metodu (flat uzly -> propagace worldu -> emit).
    void buildDrawList(GLibpp::Render::DrawList& out, const Scene& scene,
                       const GLibpp::Render::FrameInfo& frame) const
    {
        startFrame(out, scene, frame);

        // Jak se co kresli (shader, textura, drat), rika material instance ze
        // setup; tady se resi jen co a kde.
        out.drawMesh(Mtx4::Identity(), objects.gridWave);
        out.drawMesh(Mtx4::Identity(), objects.texPanel);
        out.drawStatic(objects.staticObjects);
        drawCar(out, scene.car);

        // Skryte panely (klavesa P) nestoji nic: nekresli se a obraz se pro ne
        // ani nezachytava. Prvni snimek po ukazani ma proto v panelech jeste
        // obraz z doby, kdy zmizely.
        if (scene.panels)
        {
            drawCornerPanels(out, scene, frame.viewport.computeAspectRatio());
        }
    }

    // stav snimku - vsechno kresleni nasleduje az za nim (razeni viz DrawCommand.h)
    void startFrame(GLibpp::Render::DrawList& out, const Scene& scene, const GLibpp::Render::FrameInfo& frame) const
    {
        out.setCamera(scene.camera, frame.viewport);
        out.clear(Color::Grayscale(clearGray));
        if (scene.fog == FogMode::Distance)
        {
            out.setFog(Color::Grayscale(clearGray), fogDensity);
        }
        if (scene.fog == FogMode::Ground)
        {
            out.setHeightFog(Color::Grayscale(clearGray), fogGroundDensity, 0.0f, fogGroundFalloff);
        }
    }

    // Auto s koly, paprskem ICR a osami; mezi karoserii a koly i koule v pocatku.
    void drawCar(GLibpp::Render::DrawList& out, const Car& car) const
    {
        // world matice se pocitaji jednou a sdili je mesh i osy
        const Mtx4 carM = car.getCarMatrix();
        const Mtx4 wheelFL = car.getFrontLeft();
        const Mtx4 wheelFR = car.getFrontRight();
        const Mtx4 wheelBL = car.getBackLeft();
        const Mtx4 wheelBR = car.getBackRight();

        for (const MeshInstance& part : objects.carBody)
        {
            out.drawMesh(carM, part);
        }

        out.drawMesh(Mtx4::Identity(), objects.icosphere);

        // ICR - jen v zatacce (pri rovne jizde je stred otaceni v nekonecnu)
        if (const auto icr = car.getIcrTransformation())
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

        // osy lokalnich prostoru; hloubku ignoruji, proto az za plnymi objekty
        const Mtx4 wheelScale = Mtx4::Scaling(car.model.params.wheelRadius);
        out.drawAxis(carM);
        out.drawAxis(Mtx4::Identity());
        out.drawAxis(wheelFL * wheelScale);
        out.drawAxis(wheelFR * wheelScale);
        out.drawAxis(wheelBL * wheelScale);
        out.drawAxis(wheelBR * wheelScale);
    }

    // Panely v rozich obrazu a zachyceni snimku pro ne. Kresli se v prostoru
    // kamery (view = Identity), takze na pohybu auta ani kamery nezavisi.
    // Vpravo zrcadlo: obraz minuleho snimku vcetne panelu samotneho. Vlevo
    // jeho hloubka (near svetla, far cerna).
    void drawCornerPanels(GLibpp::Render::DrawList& out, const Scene& scene, float aspectRatio) const
    {
        const Mtx4 leftCorner = cornerPanel(scene.camera, aspectRatio, -1.0f);
        const Mtx4 rightCorner = cornerPanel(scene.camera, aspectRatio, 1.0f);
        if (scene.fog != FogMode::None)
        {
            out.setFog(Color::Grayscale(clearGray), 0.0f);   // displeje mlha nezahali
        }
        out.setView(Mtx4::Identity());
        out.drawMesh(rightCorner, objects.fbPanel);
        out.drawMesh(leftCorner, objects.depthPanel);
        out.drawMesh(rightCorner, objects.fbPanelFrame);

        // Zaver snimku: barva 1:1 (zrcadlo vcetne sebe sama - Droste efekt) a
        // hloubka jako odstiny sedi (dratene cary hloubku nezapisuji, takze na
        // panelu je jen plna geometrie). Panely je ukazou PRISTI snimek: zivy
        // framebuffer samplovat nejde, clear na zacatku snimku by predchozi
        // obraz znicil. Rozmer textur po zmene velikosti okna dorovna
        // prehrani commandu (viz kontrakt u Render::submitDrawList).
        out.copyColor(objects.fbTexture);
        out.copyDepthGray(objects.depthTexture);
    }
};
