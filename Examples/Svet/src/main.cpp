// Svet - volny prulet pripravenym 3D svetem (backlog Funkce-18).
//
// Cte slozku se scenou:
//   scena.json       popis sveta: materialy, modely, kusy terenu, objekty; format
//                    popisuje a cte engine (Engine/Assets/SceneDescription.h).
//                    Svet z nej svet postavi (SceneWorld.h) a sam k nemu cte
//                    "hand" (pochoden do ruky, klavesa L), "weather" a
//                    "weatherZones", "stars" a "moon" (Weather.h), "collision" (kolizni model,
//                    SolidWorld.h), "particles" a u objektu "emitter"
//                    (Particles.h), "terrain" (rozlehly teren s urovnemi site a
//                    texturami nacitanymi za letu, Terrain.h), "daylight" (skutecne
//                    slunce podle mista a dne, Daylight.h) a "view" (kamera,
//                    rychlost a dosahy na zacatku, SceneView.h)
//   *.glmesh         site s UV (osy enginu: Y nahoru, pravotocive, metry);
//                    s vlastnimi hodnotami vrcholu se hybou ve vetru (VertexWind.h)
// Slozku pripravi tools/priprav_svet.py z OBJ s materialy, starsi slozku se
// scena.txt prevede tools/preved_scenu.py, scenu Tater (driv vlastni priklad, Funkce-13 a
// 94) napise tools/tatry/scena_tatry.py. Prepinac --scene <jmeno> otevre misto
// scena.json jinou scenu teze slozky, treba ulozenou prikazem "save scene <jmeno>".
// Kusy kresli shader TexturedLitColored (barvy vrcholu z .glmesh, kdyz je ma);
// material s alfa testem se tesne pred kamerou ztraci (Material::nearFadeStart,
// Funkce-69).
// Slozka se zada --data <slozka>, jinak kDefaultData; relativni cesta se
// hleda vuci pracovni slozce a slozce nad ni, pak vuci slozce exe a jejim nadrazenym (koren
// repa). V gitu je jen maly ukazkovy svet data/ukazkovy_svet (vypocital ho
// tools/ukazkovy_svet.py), jina data ne.
//
// Jinou scenu nacte za behu prikaz konzole "import <jmeno>" (Funkce-95); nabidka je v
// SceneList.h, dalsi slozky prida soubor data/sceny.txt. Neulozene zmeny pri tom zmizi.
//
// Ovladani:
//   kliknuti do okna   zamkne kurzor - mys pak otaci pohledem
//   ESC                pusti kurzor; dalsi ESC ukonci program
//   W / S              dopredu / dozadu ve smeru pohledu
//   A / D              do stran
//   E nebo mezernik    nahoru, Q dolu
//   Shift / Ctrl       rychle (x4) / pomalu (x0,25)
//   F                  chuze po zemi a zpatky let; pri chuzi se narazi do sten,
//                      vyjde schod 0,4 m a svah 45 stupnu, Shift = beh, Ctrl =
//                      pomalu, E a Q nic. Projde se listim, travou a vodou
//                      (SolidWorld.h). Od zacatku s prepinacem --walk
//   G                  pri letu prochazi kamera vsim, nebo znovu narazi do sten
//                      a terenu (vychozi); od zacatku s prepinacem --no-camera-collision
//   kolizni model      "set display collision" v konzoli ukaze misto sveta to, do
//                      ceho se narazi (i z dalky, bez textur), "set display scene"
//                      vrati svet; na kolizich samotnych to nic nemeni
//   C                  zastavi / pusti cas: vodu, ohen, dest, blesky i denni
//                      dobu; kamera, + / -, T a P funguji dal
//   L                  pochoden v ruce, znovu ji zhasne; od zacatku s prepinacem
//                      --torch (jen scena s "hand"). Bez ni ve svete s rozlehlym
//                      terenem barvy podle kvality textur: cim lepsi, tim cervenejsi
//   K                  mekkost okraju stinu podle vzdalenosti prekazky (PCSS):
//                      ostre, 0,5, 1 (vychozi), 2, 4; zacatek urci --shadow-softness
//   N                  normalove mapy vypne a zapne
//   O                  odlesky vypne a zapne
//   klavesa pod Esc    konzole pres horni pulku obrazu (engine, Funkce-77);
//                      "show help" vypise prikazy, treba "set hour 22", "set
//                      weather Slunecno", "set walk on", "show camera position"
//   I                  okenko vlevo dole: vyska kamery (v Tatrach nad morem) a nad zemi,
//                      vzdalenost ke kurzoru, ktery stoji, jinak ke stredu obrazu, smer,
//                      zorny uhel, rychlost, cas; od zacatku s prepinacem --info-panel,
//                      v konzoli "set infopanel on" (InfoPanel.h)
//   kurzor ve svete    zapne "set marker on" nebo prepinac --world-cursor; lezi na
//                      povrchu uprostred obrazu. Sipky a PageUp / PageDown s
//                      nim pohnou a zustane na miste, s drzenym R ho otaceji,
//                      Shift rychle, Ctrl jemne, stejnou rychlosti jako let (kolecko mysi); Enter ho pusti za pohledem,
//                      nebo zastavi. Na numerickem bloku 8 2 4 6 posun, 9 3
//                      vyska, 7 1 otaceni, 5 jako Enter. "add object <model>" na nej vlozi model ze
//                      sceny, "remove object" ho odebere a "save scene <jmeno>"
//                      ulozi scenu i s nimi. Vlozene objekty nevrhaji stin a
//                      neda se do nich narazit
//   pocet snimku       vlevo nahore ho ukaze prepinac --show-fps nebo "set fpscounter on"
//                      (engine); "measure 10" zmeri rychlost za 10 s
//   F8                 vpravo zive hloubka a mapa stinu, znovu vypne (engine);
//                      od zacatku s prepinacem --split-view
//   F11                cela obrazovka a zpatky (engine); od zacatku s prepinacem
//                      --fullscreen, v konzoli "set fullscreen on"
//   F9                 ulozi obraz, hloubku a mapu stinu do work/screens (engine)
//   kolecko mysi       zakladni rychlost (x1,25 za zarazku); bez denni
//                      doby i + a - (x2 za sekundu drzeni)
// Jen kdyz ma scena pocasi ("weather", Weather.h) nebo skutecne slunce ("daylight"):
//   + / -              cas dopredu / zpet (stisk 10 minut, drzeni 1,5 h za
//                      sekundu); jinak den plyne sam, 24 h za 24 minut,
//                      se skutecnym sluncem podle sceny
//   T                  dalsi cast dne: rano, poledne, vecer, pulnoc
//   P                  jen s pocasim: dalsi pocasi, prejde plynule; zony (bazina, jeskyne)
//                      maji svuj vzduch a mlhu vzdy
// Prepinace --hour <0..24>, --weather <jmeno> a --day-of-year <1..365> (jen "daylight") urci zacatek, --camera
// <x,y,z,natoceni> misto kamery v metrech a stupnich (jinak "start" ze sceny), --msaa <vzorku>
// vyhlazeni hran (vychozi 4, 1 = bez), --shadow-range <metru> dosah stinu slunce a
// mesice (vychozi 100, 0 = bez), --shadow-detail <0.05..1> od jake casti
// vzdalenosti vrha stin hrubsi uroven modelu a trava zadny (vychozi 0.5, 1 =
// jako v obraze), --shadow-refresh-interval <1..64> kolikaty snimek nejpozdeji prekresli
// nejvzdalenejsi stiny (vychozi 8, 1 = kazdy), --shadow-min-size <bodu mapy> polomer nejmensiho predmetu,
// ktery vrha stin, --shadow-softness <nasobek> sirka jejich okraju
// (vychozi 1, 0 = ostre), --point-lights <n> kolik nejblizsich bodovych svetel
// se kresli (vychozi 8, 0 = zadne), --shadow-casting-lights <n> kolik z nich vrha stin
// (vychozi 3); vsechno jen OpenGL a Direct3D 12.
//
// --command-file <soubor> cte ze souboru prikazy konzole, i ty, ktere do nej za behu pribudou;
// odpovedi pise do <soubor>.answers.
// Skoro kazdy prepinac jde za behu zmenit v konzoli: "show settings" vypise vsechna nastaveni,
// "show keys" klavesy.
//
// --particles 0 vypne mistni mlhu, prach, trist vodopadu a kour ("particles").
//
// --parallax <nasobek> meni hloubku spar a nerovnosti povrchu (0 az 10, vychozi 1 = podle sceny,
// 0 = rovny povrch); jen Direct3D 12.
//
// --light-range <nasobek> a --light-strength <nasobek> meni dosah (0.1 az 5) a silu (0 az 10) ohnu,
// svicek a pochodne v ruce (vychozi 1 = podle sceny). Vetsi dosah stoji vic vykonu.
// --light-softness <nasobek> meni mekkost jejich stinu (0 az 8, 0 = ostre), navic k --shadow-softness.
//
// --heat-haze <nasobek> meni silu vlneni horkeho vzduchu nad plameny (HeatHaze.h; vychozi 1, 0 =
// bez); jen OpenGL a Direct3D 12.
//
// --wind <nasobek> meni silu vetru ve stromech, kerich a trave (vychozi 1 = podle pocasi, 0 =
// bez; vic nez boure s nasobkem 1 to neni), na vsech backendech.
//
// Scena s pocasim ma denni dobu, pocasi, oblohu, mlhu, dest a blesky
// (na okamzik sviti a vrhaji stiny misto slunce), jina pevne slunce shora z boku s ambientem 0,45. Dest
// pada i pod strechou.
//
// ---------------------------------------------------------------------------
// CO SLO POUZIT TAK, JAK TO JE
// ---------------------------------------------------------------------------
//   - hostitel (Host::runWithBackend) vcetne rozhlizeni mysi a kolecka
//   - nacitani ze souboru (SetupContext::assets, Registr-5): najde slozku s
//     daty, cte .glmesh i PNG a sdilenou texturu nacte jednou
//   - uloziste assetu, materialy (Registr-2: kusy s toutez texturou sdili
//     jeden), draw list, shader TexturedLit se smerovym svetlem (SetLight)
//   - streamovani textur (Streaming-12): mista textureRegisterStreamed s retezem nahradnich
//     textur, step.textures.load / release; na pripravenost se svet nepta
//   - vlastni vertex shader (zakriveni Zeme, vitr, castice) a jeho parametry, i spolu s
//     Material::displacement (Funkce-26, Funkce-57)
//   - alfa test v materialu (Material::alphaTest, Funkce-32) pro textury
//     listi a travy
//   - chuze: hledani pevnych trojuhelniku a pohyb postavy (Physics::CollisionWorld,
//     moveCharacter, Funkce-62) a kamera, ktera neprojde stenou (moveSphere,
//     sweepSphere, distanceToNearest, Geometry::nearPlaneFor, Funkce-67); svet vybira, co je pevne, a rozmery postavy
//   - konzole (Settings::console, registerCommands, Funkce-77): svet dodava
//     jen prikazy
//   - vymena sceny za behu (sceneNames, openScene, Funkce-95)
//   - rostouci stav (LerpInto, drawListCapacity podle stavu, Engine-18):
//     vlozenych objektu muze byt kolik chce
//   - telo main (Host::runMain) a prepinace hostitele (Host::applyHostOption)
//   - odrezani kusu mimo pohled: dela engine podle obalky meshe (Funkce-16)
//   - argumenty v UTF-8 (Host::Arguments) a cesty v UTF-8
//     (Core::pathFromUtf8 / pathToUtf8, Chyba-11)
//
// ---------------------------------------------------------------------------
// CO SVET MUSEL OBEJIT
// ---------------------------------------------------------------------------
//   - obloha: engine ji nema, sklada se z pruhlednych vrstev kolem kamery
//     (Weather::Sky). Odstin instance nemeni alfu textury, proto maji mraky
//     hotovou sit pro kazdy stupen oblacnosti
//   - urovne detailu vlozenych objektu: engine je vybira jen v zapecene sade,
//     drawMesh kresli vzdy, proto je podle vzdalenosti vybira drawPlaced
//   - velky teren neni pevny: kolizni svet enginu desitky milionu trojuhelniku
//     neunese, kameru nad nim drzi hruba mrizka vysek (Terrain, Funkce-104)

#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <filesystem>
#include <format>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "HostMain.h"

#include "DrawCommand.h"
#include "DrawListSource.h"
#include "GameLogic.h"
#include "ResourceManager.h"
#include "AssetLoader.h"
#include "SceneDescription.h"
#include "SceneReader.h"
#include "SceneWriter.h"
#include "ConsoleStorage.h"
#include "FreeLook.h"
#include "Mathematics.h"
#include "Mtx4.h"
#include "Vec4.h"
#include "Keymap.h"
#include "InputState.h"
#include "Log.h"
#include "Utf8Path.h"

#include "Character.h"
#include "CollisionWorld.h"
#include "SphereMotion.h"

#include "Daylight.h"
#include "HeatHaze.h"
#include "InfoPanel.h"
#include "Particles.h"
#include "SceneList.h"
#include "SceneView.h"
#include "SceneWorld.h"
#include "SolidWorld.h"
#include "Terrain.h"
#include "VertexWind.h"
#include "Weather.h"
#include "WorldCursor.h"

namespace
{

    namespace Assets = GLibpp::Assets;
    namespace Core = GLibpp::Core;
    namespace Geometry = GLibpp::Geometry;
    namespace Host = GLibpp::Host;
    namespace Input = GLibpp::Input;
    namespace Physics = GLibpp::Physics;
    namespace Render = GLibpp::Render;

    using Weather::operator*;
    using Weather::operator+;

    // obecna vychozi slozka (vyrobi ji tools/priprav_svet.py); jina data --data
    const char* const kDefaultData = "data/svet";
    const char* const kDefaultScene = "scena";   // soubor bez pripony

    // Jak je postava velka a jak chodi (klavesa F).
    constexpr Physics::CharacterShape kWalker{
        .radius = 0.35f,
        .height = 1.8f,
        .stepHeight = 0.4f,
        .maxSlope = 45.0f,
    };
    constexpr float kEyeHeight = 1.65f;   // m nad chodidly
    constexpr float kHeadRadius = 0.15f;  // m, tak daleko od oci pri chuzi nic neni (temeno je ve vysce 1,8)
    constexpr float kFlightRadius = 0.35f;   // m, tak daleko od sten zustane kamera pri letu
    constexpr float kWalkSpeed = 3.5f;    // m/s
    constexpr float kRunSpeed = 8.0f;     // Shift
    constexpr float kSneakSpeed = 1.2f;   // Ctrl

    // Stav sveta: kamera a jeji rychlost. Kopiruje se pri publikovani i
    // interpolaci, proto zadna halda.
    // Model vlozeny za behu (prikaz "add object").
    struct PlacedObject
    {
        size_t model = 0;   // index do ViewerGame::models
        Mtx4 place = Mtx4::Identity();
        std::optional<SceneWorld::Lamp> lamp;   // poloha v souradnicich modelu
        std::optional<size_t> source;           // ze sceny: index do ViewerGame::objectSources

        Vec4 origin() const
        {
            return SceneWorld::originOf(place);
        }
    };

    struct ViewerState
    {
        Geometry::FreeLook view{ .pitch = -0.35f };   // kamera
        Vec4 velocity{ 0.0f, 0.0f, 0.0f, 0.0f };  // m/s, vyhlazena
        float baseSpeed = 12.0f;  // m/s, jen pri letu
        bool walking = false;     // klavesa F: chodi po zemi, jinak leti
        bool ghost = false;       // klavesa G: pri letu prochazi vsim
        bool showsCollision = false;   // misto sveta kresli to, do ceho se narazi
        Physics::CharacterState body;   // plati pri chuzi, kamera je v jejich ocich
        float eyeLag = 0.0f;      // o kolik je kamera pod ocima, nez po schodu plynule dojede
        double seconds = 0.0;     // cas behu: tekouci voda, ohen
        bool timePaused = false;  // klavesa C: seconds a day stoji
        bool torch = false;       // klavesa L: pochoden v ruce
        Render::Displacement displacement;   // posunuti povrchu (Material::displacement)
        float parallax = 1.0f;    // nasobek hloubky povrchu (Material::parallaxDepth), 0 = rovne
        bool normalMaps = true;   // klavesa N: nerovnosti povrchu
        bool specular = true;     // klavesa O: odlesky
        float fov = 70.0f;        // stupne, svisly zorny uhel
        float nearPlane = 0.25f;  // m, nejvetsi; u sten bliz, viz ViewerGame::nearPlane
        float farPlane = 4000.0f; // m
        float originStep = 1024.0f; // m, po kolika se pocatek kresleni posouva za kamerou; 0 = stoji v nule
        bool orthographic = false;    // rovnobezna projekce misto perspektivy
        float orthographicSize = 60.0f;   // m sveta na vysku obrazu, jen rovnobezna projekce
        bool shadows = true;      // stiny slunce, mesice i pochodni
        float softness = 1.0f;    // klavesa K: mekkost okraju stinu, 0 = ostre
        float shadowRange = 100.0f;     // m, stiny slunce a mesice; 0 = bez nich
        float shadowDetail = 0.5f;      // od jake casti vzdalenosti stini hrubsi uroven modelu
        uint32_t shadowInterval = 8;    // kolikaty snimek nejpozdeji prekresli nejvzdalenejsi stiny
        float smallestCaster = 6.0f;    // polomer nejmensiho predmetu se stinem, body mapy
        float windScale = 1.0f;         // nasobek vetru z pocasi
        bool particles = true;          // mistni mlha, prach, trist, kour
        float lampRange = 1.0f;         // nasobek dosahu svetel sceny a pochodne v ruce
        float lampSoftness = 1.0f;      // nasobek mekkosti jejich stinu, navic k softness
        float lampStrength = 1.0f;      // nasobek jejich sily, 0 = nesviti
        float heatStrength = 1.0f;      // vlneni vzduchu nad plameny, 0 = bez
        double day = 0.4;         // cas sveta ve dnech, zlomek = denni doba (0 pulnoc); se skutecnym sluncem od zacatku roku
        double daySkip = 0.0;     // kolik dne jeste rychle pretocit (klavesa T)
        TerrainDetails::View details;   // ktere podrobne dlazdice se kresli
        Terrain::View terrain;    // volba siti a nastaveni rozlehleho terenu
        std::array<Terrain::View, Terrain::kMaxRings> surroundings;   // totez pro prstence okoli; Zemi prebiraji z terrain
        Daylight::Fog fog = Daylight::Fog::Distance;   // jen svet se skutecnym sluncem
        float fogReach = 1.0f;    // kolikrat dal je videt skrz opar v dalce (Fog::Distance)
        size_t weather = 0;       // cilove pocasi, index do ViewerGame::climate
        Weather::Air air;         // vzduch, ktery k nemu plynule prechazi

        WorldCursor cursor;
        InfoPanel::State panel;             // klavesa I: okenko s udaji o kamere
        std::vector<PlacedObject> placed;   // stoji, proto se neinterpoluji
        std::string editedScene;            // jmeno sceny, kterou smi "save scene" prepsat; prazdne = zadna
        std::filesystem::file_time_type editedAt{};   // kdy jsme ji naposled cetli nebo psali

        // out uz je kopii b
        friend void LerpInto(ViewerState& out, const ViewerState& a, const ViewerState& b, float t)
        {
            out.view = Lerp(a.view, b.view, t);
            out.seconds = a.seconds + (b.seconds - a.seconds) * t;
            out.day = a.day + (b.day - a.day) * t;
            out.air = Weather::mix(a.air, b.air, t);
            out.cursor = Lerp(a.cursor, b.cursor, t);
            out.panel.open = a.panel.open + (b.panel.open - a.panel.open) * t;
        }
    };

    constexpr float kCalmWind = 0.2f;      // vitr ve svete bez pocasi
    constexpr float kSunSize = 0.03f;      // ShadowSettings::lightSize; trikrat vic nez skutecne slunce, at je to videt
    constexpr float kSoftnessSteps[] = { 0.0f, 0.5f, 1.0f, 2.0f, 4.0f };
    constexpr float kFlameSize = 0.08f;    // prumer jasne casti plamene v metrech
    constexpr double kHoursPerDay = 24.0;
    constexpr double kMinutesPerDay = 24.0 * 60.0;
    const Vec4 kUp(0.0f, 1.0f, 0.0f, 0.0f);

    // cas dne v <0, 1); tesne pred pulnoci se zaokrouhli na 1, to uz je pulnoc
    float timeOfDay(double day)
    {
        const float dayTime = static_cast<float>(day - std::floor(day));
        return dayTime < 1.0f ? dayTime : 0.0f;
    }

    // meze stejne pro prepinace i prikazy konzole
    constexpr float kDegreesPerRadian = float(180.0 / GLibpp::Math::pi);
    constexpr float kSoftest = 8.0f;
    constexpr float kUnslowedView = 40.0f;   // stupne, pod timto zornym uhlem mys zpomaluje
    constexpr float kLongestShadows = 15000.0f;   // m, dal uz je texel mapy vetsi nez skaly
    constexpr float kLeastShadowDetail = 0.05f;
    constexpr float kLargestSmallCaster = 1000.0f;
    constexpr float kStrongestWind = 5.0f;
    constexpr float kShortestLampRange = 0.1f;   // nasobek
    constexpr float kLongestLampRange = 5.0f;
    constexpr float kStrongestLamps = 10.0f;
    constexpr float kDeepestParallax = 10.0f;
    constexpr float kNearestDisplacement = 1.0f;     // meze Render::Displacement ve Svete, v metrech
    constexpr float kFarthestDisplacement = 3000.0f;
    constexpr float kFinestDisplacement = 0.02f;
    constexpr float kCoarsestDisplacement = 10.0f;

    // Mihotani ohne: sila svetla kolem 1 a drobny pohyb jeho stredu. phase
    // rozlisi pochodne mezi sebou. Z casu sveta, tedy s klavesou C stoji.
    // Nekolik vln o ruznych rychlostech, aby se opakovani nepoznalo.
    Render::PointLight flicker(Render::PointLight light, float amount, double seconds, double phase)
    {
        const auto wave = [&](double speed, double shift)
        {
            const double angle = std::fmod(seconds * speed + phase * 2.4 + shift, 2.0 * GLibpp::Math::pi);
            return static_cast<float>(std::sin(angle));
        };
        const float powerChange = 0.16f * wave(9.1, 0.0) + 0.12f * wave(14.7, 1.3) + 0.09f * wave(23.9, 2.1);
        const float moveX = wave(7.3, 0.5) + 0.6f * wave(17.1, 2.9);
        const float moveY = wave(11.9, 1.7);
        const float moveZ = wave(8.3, 4.1) + 0.6f * wave(19.3, 0.2);
        light.color = light.color * (1.0f + amount * powerChange);
        light.position.x += amount * 0.05f * moveX;
        light.position.y += amount * 0.05f * moveY;
        light.position.z += amount * 0.05f * moveZ;
        return light;
    }

    struct ViewerGame
    {

        using State = ViewerState;

        // nastavi prikazova radka
        std::string dataDir = kDefaultData;
        std::string sceneName = kDefaultScene;   // --scene
        ViewerState start;               // prepinace, ktere jdou za behu menit konzoli
        std::optional<float> startHour;  // --hour; jinak podle sceny
        std::optional<int> dayOfYear;    // --day-of-year; jinak podle sceny
        SceneView chosenView;            // prepinace, ktere maji prednost pred casti sceny "view"
        std::string startWeather;        // --weather; prazdne = prvni
        std::optional<Assets::SceneStart> startOverride;   // --camera: misto startu ze sceny
        bool walkAtStart = false;        // --walk

        std::vector<SceneList::Entry> scenes;   // co nabidne import; naplni setup

        // nastavi setup, pak se nemeni (cte je i render vlakno)
        Assets::StaticSetHandle pieces = Assets::STATIC_SET_HANDLE_INVALID;   // zapecene kusy sveta
        TerrainDetails::Tiles details;            // podrobny teren kolem kamery misto prstencu okoli
        Terrain::Ground terrain;                  // rozlehly teren; prazdny = scena ho nema
        std::array<Terrain::Ground, Terrain::kMaxRings> surroundings;   // prstence jeho okoli od blizsiho; prazdny = scena ho nema
        Assets::StaticSetHandle sunCasters = Assets::STATIC_SET_HANDLE_INVALID;   // co vrha stin slunce a mesice
        std::optional<float> shadowReach;         // m, SceneView::shadowReach
        std::optional<Daylight::Settings> daylight;   // skutecne slunce; s pocasim urcuje jen drahu
        double daySeconds = 24.0 * 60.0;          // jak dlouho trva den
        Physics::CollisionWorld solid;            // do ceho se pri chuzi narazi
        Assets::StaticSetHandle solidPieces = Assets::STATIC_SET_HANDLE_INVALID;   // totez k nakresleni
        float lowestGround = 0.0f;                // spodek sveta, hloubeji uz zem neni
        std::vector<SceneWorld::Lamp> lamps;
        SceneWorld::Lamp handLamp;                 // poloha = nad pocatkem modelu pochodne
        std::vector<Assets::MeshInstance> hand;   // model pochodne; prazdny = svet ji nema
        std::vector<SceneWorld::Model> models;     // co jde vlozit prikazem add object
        std::optional<size_t> lampModel;          // ktery z nich sviti jako pochoden v ruce
        Assets::SceneDescription scene;           // pro ulozeni; bez toho, co uz je nactene
        std::vector<std::string> keptObjects;     // texty objektu bez modelu, jen se ulozi zpatky
        std::vector<std::string> objectSources;   // texty objektu ze sceny, ktere jde odebrat
        WorldCursorLook cursorLook;
        InfoPanel::Look panelLook;

        // Pro prikaz "show scene"; vyplni setup.
        struct SceneFacts
        {
            std::string file;
            size_t pieces = 0;
            size_t solidPieces = 0;
            bool ownCollision = false;   // scena ma vlastni kolizni model
            double loadSeconds = 0.0;    // cteni a stavba sveta
            double solidSeconds = 0.0;   // priprava kolizi
        };
        SceneFacts facts;
        Weather::Climate climate;                 // prazdne = svet bez pocasi
        Weather::Sky sky;
        HeatHaze heat;                            // vlneni vzduchu nad plameny
        Particles::System haze;                   // mistni mlha, prach, trist; prazdna = svet ji nema

        static constexpr size_t kHandParts = 8;
        static constexpr float kMinSpeed = 1.0f;             // m/s
        static constexpr float kMaxSpeed = SceneView::kFastest;
        static constexpr double kSkipRate = 0.12;            // dne za sekundu pri pretaceni
        static constexpr float kWeatherTau = 1.2f;           // s, casova konstanta prechodu pocasi
        static constexpr float kStartHeight = 150.0f;        // m nad pocatkem, odkud je videt cely svet

        // ramec snimku a zapecena sada kusu (s rezervou 16), obloha s destem,
        // bodova svetla, pochoden, vlneni nad kazdym plamenem i nad pochodni,
        // vlozene objekty a kurzor
        size_t drawListCapacity(const ViewerState& state) const
        {
            size_t placedParts = 0;
            for (const PlacedObject& object : state.placed)
            {
                placedParts += models[object.model].parts.size();
            }
            const size_t heatColumns = lampCount(state) + 1;
            return 17 + Weather::Sky::kCommands + Particles::System::kCommands + Render::PointLights::kMax + 1 + kHandParts + heatColumns
                + placedParts + WorldCursorLook::kCommands + InfoPanel::Look::kCommands + terrain.drawListCapacity()
                + details.drawListCapacity() + surroundings[0].drawListCapacity() + surroundings[1].drawListCapacity();
        }

        std::vector<std::string> sceneNames() const
        {
            std::vector<std::string> names;
            for (const SceneList::Entry& entry : scenes)
            {
                names.push_back(entry.name);
            }
            return names;
        }

        // Prepinace prikazove radky, ktere patri k prvni scene (kamera, hodina, pocasi,
        // dosahy), se na dalsi neprenaseji; ostatni ano.
        std::unique_ptr<ViewerGame> openScene(const std::string& name) const
        {
            const auto wanted = std::find_if(scenes.begin(), scenes.end(),
                [&name](const SceneList::Entry& entry) { return entry.name == name; });
            const bool isPath = name.find_first_of("/\\") != std::string::npos;
            if (wanted == scenes.end() && !isPath)
            {
                std::string known;
                for (const SceneList::Entry& entry : scenes)
                {
                    known += (known.empty() ? "" : ", ") + entry.name;
                }
                throw std::runtime_error("takovou neznám; jsou tu: " + (known.empty() ? "žádné" : known) + ", jinak cesta ke složce");
            }
            const SceneList::Place place = wanted != scenes.end() ? wanted->place : SceneList::placeOf(name);
            auto next = std::make_unique<ViewerGame>();
            next->dataDir = place.folder;
            next->sceneName = place.scene;
            next->start = start;
            next->start.torch = false;   // jina scena ji mit nemusi
            return next;
        }

        void setup(Host::SetupContext& context, ViewerState& initial)
        {
            scenes = SceneList::find(context.assets);
            const auto loadingBegan = std::chrono::steady_clock::now();
            const std::string sceneFile = sceneName + ".json";
            try
            {
                context.assets.setRoot(dataDir, sceneFile);
            }
            catch (const std::runtime_error& error)
            {
                throw std::runtime_error(std::string("Svet: ") + error.what()
                    + "\n(data pripravi Examples/Svet/tools/priprav_svet.py, slozku se starsim scena.txt prevede"
                      " tools/preved_scenu.py; slozka se zada --data)");
            }
            scene = Assets::readScene(Core::pathFromUtf8(context.assets.path(sceneFile)));
            Assets::warnUnknownSections(scene,
                { SceneWorld::kHandSection, Weather::kWeatherSection, Weather::kZonesSection, Weather::kStarsSection, Weather::kMoonSection, Particles::kParticlesSection,
                  SolidWorld::kCollisionSection, Terrain::kTerrainSection, Terrain::kSurroundingsSection, TerrainDetails::kSection, Daylight::kDaylightSection, SceneView::kSection },
                { Particles::kEmitterComponent });
            SceneWorld::World world = SceneWorld::Builder(context.assets, context.resources, context.tasks, kHandParts).build(scene);
            if (start.torch && world.hand.empty())
            {
                throw std::runtime_error("Svet: --torch potrebuje ve scene cast hand");
            }
            if (const Assets::SceneSection* const ground = scene.section(Terrain::kTerrainSection))
            {
                terrain.load(ground->value, context);
            }
            if (const Assets::SceneSection* const around = scene.section(Terrain::kSurroundingsSection))
            {
                if (terrain.empty())
                {
                    throw around->value.error("surroundings je okoli terenu, scena potrebuje i cast terrain");
                }
                if (const Assets::SceneSection* const precise = scene.section(TerrainDetails::kSection))
                {
                    details.load(precise->value, context);
                }
                loadSurroundings(around->value, context);
            }
            if (world.pieces.empty() && terrain.empty())
            {
                throw std::runtime_error("Svet: " + scene.document->name() + " nic nekresli");
            }
            facts.file = context.assets.path(sceneFile);
            facts.pieces = world.pieces.size();
            facts.loadSeconds = secondsSince(loadingBegan);
            const auto solidBegan = std::chrono::steady_clock::now();
            const Assets::SceneSection* const collision = scene.section(SolidWorld::kCollisionSection);
            const std::vector<Assets::MeshInstance> obstacles = collision
                ? SolidWorld::collisionPiecesOf(collision->value, context.assets, context.tasks)
                : SolidWorld::solidPiecesOf(context.resources, world.pieces);
            facts.ownCollision = collision != nullptr;
            solid = Physics::CollisionWorld(SolidWorld::trianglesOf(context.resources, obstacles), context.tasks);
            facts.solidSeconds = secondsSince(solidBegan);
            facts.solidPieces = obstacles.size();
            solidPieces = context.resources.staticSetRegister(obstacles);
            lowestGround = world.boundsMin.y;
            Core::Log::info("Svet: %zu pevnych trojuhelniku pro chuzi (F)", solid.triangleCount());
            if (collision && solid.triangleCount() == 0)
            {
                Core::Log::warning("Svet: kolizni model sceny (\"%s\") je prazdny, projde se vsim", SolidWorld::kCollisionSection);
            }
            pieces = context.resources.staticSetRegister(world.pieces);
            sunCasters = terrain.empty() ? pieces : castersWithTerrain(context.resources, world.pieces);
            lamps = std::move(world.lamps);
            handLamp = world.handLamp;
            hand = std::move(world.hand);
            models = std::move(world.models);
            lampModel = world.handModel;
            cursorLook.setup(context.resources);
            panelLook.setup(context);
            heat.setup(context.resources);

            initial = start;
            useSceneView(initial);
            initial.terrain = terrain.startView();
            for (size_t ring = 0; ring < surroundings.size(); ++ring)
            {
                initial.surroundings[ring] = surroundings[ring].startView();
            }
            for (SceneWorld::MovableObject& object : world.movable)
            {
                initial.placed.push_back(PlacedObject{
                    .model = object.model,
                    .place = object.place,
                    .lamp = object.lamp,
                    .source = objectSources.size(),
                });
                objectSources.push_back(std::move(object.source));
            }
            keptObjects = std::move(world.keptObjects);
            if (scene.editable)
            {
                initial.editedScene = sceneName;
                initial.editedAt = changedAt(scene.file);
            }
            placeCamera(initial, world, startOverride ? startOverride : scene.start);
            if (!initial.ghost)
            {
                terrain.clampAbove(initial.view.position);
                for (const Terrain::Ground& ring : surroundings)
                {
                    ring.clampAbove(initial.view.position);
                }
            }
            // uz pro prvni snimky, jinak by byl cely teren nejpresnejsi
            terrain.selectLevels(initial.terrain, sightOf(initial));
            for (size_t ring = 0; ring < surroundings.size(); ++ring)
            {
                surroundings[ring].selectLevels(initial.surroundings[ring], sightOf(initial));
            }
            if (walkAtStart)
            {
                startWalking(initial);
            }
            setupDaylight(initial);
            setupWeather(context, initial);
            forgetLoadedScene();
        }

        // Jeden prstenec, nebo jejich seznam.
        void loadSurroundings(const Core::JsonValue& section, Host::SetupContext& context)
        {
            if (!section.isArray())
            {
                surroundings[0].load(section, context, &details);
                return;
            }
            size_t count = 0;
            for (const Core::JsonValue& ring : section.items())
            {
                if (count == surroundings.size())
                {
                    throw ring.error("prstencu okoli smi byt nejvys " + std::to_string(surroundings.size()));
                }
                surroundings[count++].load(ring, context, &details);
            }
        }

        // Stin slunce vrha teren i kusy sveta na nem.
        Assets::StaticSetHandle castersWithTerrain(Assets::ResourceManager& resources,
            const std::vector<Assets::MeshInstance>& worldPieces) const
        {
            std::vector<Assets::MeshInstance> casters = terrain.shadowCasters(resources);
            casters.insert(casters.end(), worldPieces.begin(), worldPieces.end());
            return resources.staticSetRegister(casters);
        }

        // Cast sceny "view" a pred ni prepinace; co neni ani tam, zustane.
        void useSceneView(ViewerState& initial)
        {
            SceneView wanted;
            if (const Assets::SceneSection* const section = scene.section(SceneView::kSection))
            {
                wanted = SceneView::read(section->value);
            }
            initial.fov = wanted.fov.value_or(initial.fov);
            initial.nearPlane = wanted.nearPlane.value_or(initial.nearPlane);
            initial.farPlane = wanted.farPlane.value_or(initial.farPlane);
            initial.originStep = wanted.originStep.value_or(initial.originStep);
            initial.baseSpeed = wanted.speed.value_or(initial.baseSpeed);
            shadowReach = wanted.shadowReach;
            const auto use = [](float& value, const std::optional<float>& chosen, const std::optional<float>& inScene)
            {
                value = chosen ? *chosen : inScene.value_or(value);
            };
            use(initial.shadowRange, chosenView.shadowRange, wanted.shadowRange);
            use(initial.softness, chosenView.shadowSoftness, wanted.shadowSoftness);
            use(initial.displacement.reach, chosenView.displacementRange, wanted.displacementRange);
            use(initial.displacement.finest, chosenView.displacementDetail, wanted.displacementDetail);
        }

        // Skutecne slunce.
        void setupDaylight(ViewerState& initial)
        {
            const Assets::SceneSection* const section = scene.section(Daylight::kDaylightSection);
            if (section == nullptr)
            {
                if (dayOfYear)
                {
                    throw std::runtime_error("Svet: --day-of-year potrebuje ve scene cast daylight");
                }
                return;
            }
            daylight = Daylight::read(section->value);
            daylight->dayOfYear = dayOfYear.value_or(daylight->dayOfYear);
            daySeconds = daylight->daySeconds;
            initial.day = daylight->dayOfYear - 1 + startHour.value_or(daylight->startHour) / kHoursPerDay;
        }

        // Plyne v tomhle svete denni doba?
        bool hasDayTime() const
        {
            return daylight || !climate.kinds.empty();
        }

        static double secondsSince(std::chrono::steady_clock::time_point begin)
        {
            return std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        }

        // Umisteni, casti i text velke sceny zaberou desitky MB a po nacteni uz jsou
        // potreba jen k ulozeni sceny, ktera se smi prepsat.
        void forgetLoadedScene()
        {
            scene.objects = {};
            scene.scatter = {};
            scene.pieces = {};
            scene.sections = {};
            if (!scene.editable)
            {
                scene.document.reset();
            }
        }

        static void placeCamera(ViewerState& initial, const SceneWorld::World& world,
            const std::optional<Assets::SceneStart>& begin)
        {
            if (begin)
            {
                initial.view.position = begin->position;
                initial.view.yaw = begin->yaw;
                initial.view.setPitch(begin->pitch.value_or(-0.1f));
                return;
            }
            // start nad stredem sveta (vyska pevne - obalku muze zkreslit
            // objekt daleko pod svetem), pohled sikmo dolu
            const float middleX = (world.boundsMin.x + world.boundsMax.x) * 0.5f;
            const float middleZ = (world.boundsMin.z + world.boundsMax.z) * 0.5f;
            initial.view.position = Vec4(middleX, kStartHeight, middleZ, 1.0f);
        }

        // Scena bez pocasi ma pevne svetlo a nic v ni nelita.
        void setupWeather(Host::SetupContext& context, ViewerState& initial)
        {
            climate = Weather::load(scene);
            if (climate.kinds.empty())
            {
                if (!startWeather.empty())
                {
                    throw std::runtime_error("Svet: --weather potrebuje ve scene cast weather");
                }
                return;
            }
            if (climate.needsSun() && !daylight)
            {
                throw std::runtime_error("Svet: pocasi s krivkami podle slunce potrebuje ve scene cast daylight");
            }
            sky.setup(scene, context.assets, context.resources);
            if (start.particles)
            {
                haze.setup(scene, context.assets, context.resources);
            }

            std::string names;
            bool known = startWeather.empty();
            for (size_t i = 0; i < climate.selectable(); ++i)
            {
                const std::string& name = climate.kinds[i].name;
                names += " " + name;
                if (name == startWeather)
                {
                    initial.weather = i;
                    known = true;
                }
            }
            if (!known)
            {
                throw std::runtime_error("Svet: nezname pocasi " + startWeather + ", znam:" + names);
            }
            if (!daylight)
            {
                constexpr float kUsualHour = 9.5f;
                initial.day = startHour.value_or(kUsualHour) / kHoursPerDay;
            }
            initial.air = climate.at(initial.weather, momentOf(initial.day), initial.view.position.rounded());
            Core::Log::info("Svet: pocasi:%s (P dalsi, T cast dne, + a - cas)", names.c_str());
        }

        // Jeden krok logiky: prepinace, cas, rozhlizeni mysi, pocasi a pohyb.
        void update(ViewerState& state, Host::LogicStep& step) const
        {
            const Input::Keyboard& keys = step.input.keyboard;
            const Input::Mouse& mouse = step.input.mouse;

            if (keys.wasPressed(Input::KeyMap::KEY_ESC))
            {
                step.requestQuit();
            }
            updateSwitches(state, keys);
            if (!state.timePaused)
            {
                state.seconds += step.dt;
                state.day += step.dt / daySeconds;
            }
            lookAround(state, mouse);
            state.baseSpeed = std::clamp(state.baseSpeed * std::pow(1.25f, mouse.wheel()), kMinSpeed, kMaxSpeed);
            if (!hasDayTime())
            {
                // bez denni doby klavesy + a - nemeni cas, ale rychlost
                const float faster = keys.isDown(Input::KeyMap::KEY_PLUS) ? 1.0f : 0.0f;
                const float slower = keys.isDown(Input::KeyMap::KEY_MINUS) ? 1.0f : 0.0f;
                const float factor = std::exp2((faster - slower) * step.dt);
                state.baseSpeed = std::clamp(state.baseSpeed * factor, kMinSpeed, kMaxSpeed);
            }
            else
            {
                updateDayTime(state, keys, step.dt);
            }
            if (!climate.kinds.empty())
            {
                updateWeather(state, keys, step.dt);
            }
            if (state.walking)
            {
                walk(state, keys, step.dt);
            }
            else
            {
                fly(state, keys, step.dt);
            }
            if (!state.ghost)
            {
                terrain.clampAbove(state.view.position);
                for (const Terrain::Ground& ring : surroundings)
                {
                    ring.clampAbove(state.view.position);
                }
            }
            const Terrain::Sight sight = sightOf(state);
            terrain.selectLevels(state.terrain, sight);
            terrain.streamTextures(sight, step.textures);
            terrain.streamSurvey(state.terrain, sight.position, step.textures);
            for (size_t ring = 0; ring < surroundings.size(); ++ring)
            {
                state.surroundings[ring].setEarthAs(state.terrain);
                surroundings[ring].selectLevels(state.surroundings[ring], sight);
                surroundings[ring].streamTextures(sight, step.textures);
            }
            details.update(state.details, step.meshes, step.textures,
                [&sight](const Vec4& low, const Vec4& high)
                {
                    return sight.distanceTo(low, high);
                },
                [this, &state](uint32_t tile)
                {
                    return surroundings[0].canReplace(state.surroundings[0], tile) || surroundings[1].canReplace(state.surroundings[1], tile);
                });
            state.panel.update(step.dt);
            if (state.cursor.shown || state.panel.visible())
            {
                const std::optional<float> sightLength = distanceAlong(state, state.view.forward());
                state.cursor.update(keys, placeAhead(state, sightLength), state.view.right(), state.baseSpeed, step.dt);
                measureForPanel(state, sightLength);
            }
        }

        // Jak daleko (m) je od kamery danym smerem (jednotkovy) neco pevneho nebo teren.
        std::optional<float> distanceAlong(const ViewerState& state, const Vec4& direction) const
        {
            constexpr float kPart = 200.0f;   // m; dlouhy paprsek by naraz prosel moc trojuhelniku
            constexpr int kParts = 10;
            std::optional<float> nearest;
            for (int part = 0; part < kParts && !nearest && solid.triangleCount() > 0; ++part)
            {
                const float before = kPart * float(part);
                const Vec4 from = (state.view.position + direction * before).rounded();
                const std::optional<Physics::SweepHit> hit = Physics::sweepSphere(solid, 0.0f, from, direction * kPart);
                if (hit)
                {
                    nearest = before + hit->fraction * kPart;
                }
            }
            const float bend = terrain.bendOf(state.terrain);
            for (const Terrain::Ground* const ground : { &terrain, &surroundings[0], &surroundings[1] })
            {
                const std::optional<float> hit = ground->distanceAlong(state.view.position, direction, bend, nearest.value_or(state.farPlane));
                if (hit)
                {
                    nearest = hit;
                }
            }
            return nearest;
        }

        // O kolik niz se misto sveta kresli kvuli zakriveni Zeme.
        float dropOf(const ViewerState& state, const Vec4& place) const
        {
            const Vec4 offset = WorldPosition(place) - state.view.position;
            return terrain.bendOf(state.terrain) * (offset.x * offset.x + offset.z * offset.z);
        }

        // Misto sveta, kam se kamera diva; do prazdna kousek pred ni.
        Vec4 placeAhead(const ViewerState& state, const std::optional<float>& distance) const
        {
            constexpr float kInAir = 10.0f;   // m
            Vec4 place = (state.view.position + state.view.forward() * distance.value_or(kInAir)).rounded();
            place.y += dropOf(state, place);
            return place;
        }

        // Kurzor, ktery stoji, je cilem mereni sam; jinak to je stred obrazu.
        static bool measuresToCursor(const ViewerState& state)
        {
            return state.cursor.shown && !state.cursor.follows;
        }

        void measureForPanel(ViewerState& state, const std::optional<float>& sightLength) const
        {
            if (!state.panel.visible())
            {
                return;
            }
            state.panel.aboveGround = distanceAlong(state, kUp * -1.0f);
            if (measuresToCursor(state))
            {
                Vec4 seen = state.cursor.position;
                seen.y -= dropOf(state, seen);
                state.panel.distance = (WorldPosition(seen) - state.view.position).length();
                state.panel.targetHeight = state.cursor.position.y;
            }
            else
            {
                state.panel.distance = sightLength;
                state.panel.targetHeight = placeAhead(state, sightLength).y;
            }
        }

        // Nastaveni pro konzoli; menene hodnoty jsou v ViewerState jako u klaves.
        void registerCommands(Host::CommandTable<ViewerState>& commands) const
        {
            using Arguments = Host::CommandArguments;
            commands.addSetting({
                .name = "camera position",
                .parameters = "<x> <y> <z>",
                .description = "poloha kamery v metrech",
            },
                [](ViewerState& state) { return written(state.view.position.rounded()); },
                [this](ViewerState& state, const Arguments& arguments) { return moveCamera(state, arguments); });
            commands.addSetting({
                .name = "camera rotation",
                .parameters = "<natočení> [sklon]",
                .description = "kam se kamera dívá, ve stupních: natočení kolem svislé osy a sklon, záporný = dolů",
            },
                [](ViewerState& state)
                {
                    return std::format("{:.2f} {:.2f}", state.view.yaw * kDegreesPerRadian, state.view.pitch * kDegreesPerRadian);
                },
                [](ViewerState& state, const Arguments& arguments) { return turnCamera(state, arguments); });
            describeKeys(commands);
            commands.addSetting({
                .name = "infopanel",
                .parameters = "on | off | toggle",
                .description = "okénko s výškou kamery, vzdáleností ke kurzoru nebo ke středu obrazu a dalšími údaji",
                .choices = { "on", "off", "toggle" },
                .partOfView = false,
            },
                [](ViewerState& state) { return std::string(state.panel.shown ? "on" : "off"); },
                [](ViewerState& state, const Arguments& arguments)
                {
                    return arguments.count() == 1 && arguments.flag(0, state.panel.shown);
                });
            registerLensCommands(commands);
            commands.addSetting({
                .name = "walk",
                .parameters = "on | off | toggle",
                .description = "chůze po zemi, jinak let",
                .choices = { "on", "off", "toggle" },
            },
                [](ViewerState& state) { return std::string(state.walking ? "on" : "off"); },
                [this](ViewerState& state, const Arguments& arguments) { return setWalking(state, arguments); });
            commands.addVariable("speed", "rychlost letu v m/s",
                [](ViewerState& state) -> float& { return state.baseSpeed; }, kMinSpeed, kMaxSpeed);
            commands.addVariable("ghost", "kamera při letu prochází vším",
                [](ViewerState& state) -> bool& { return state.ghost; });
            commands.addSetting({
                .name = "display",
                .parameters = "scene | collision",
                .description = "co se zobrazuje: běžná scéna, nebo kolizní model (to, do čeho se naráží); kolize platí stejně",
                .choices = { "scene", "collision" },
            },
                [](ViewerState& state) { return std::string(state.showsCollision ? "collision" : "scene"); },
                [](ViewerState& state, const Arguments& arguments) { return setDisplay(state, arguments); });
            commands.addVariable("pause", "čas stojí: voda, oheň, déšť i denní doba",
                [](ViewerState& state) -> bool& { return state.timePaused; });
            commands.addSetting({
                .name = "shadows",
                .parameters = "on | off | toggle",
                .description = "stíny slunce, měsíce a bodových světel",
                .choices = { "on", "off", "toggle" },
            },
                [](ViewerState& state) { return std::string(state.shadows ? "on" : "off"); },
                [](ViewerState& state, const Arguments& arguments)
                {
                    // cislo tu driv byla mekkost: 0 a 1 by flag() tise vzal jako off a on
                    float number = 0.0f;
                    return arguments.count() == 1 && !arguments.number(0, number) && arguments.flag(0, state.shadows);
                },
                [](ViewerState& state)
                {
                    const bool withoutSun = state.shadows && state.shadowRange <= 0.0f;
                    return std::string(withoutSun ? "slunce a měsíc teď stín nevrhají, shadows range je 0" : "");
                });
            commands.addVariable("shadows softness", "měkkost okrajů stínů: 0 = ostré, 1 = běžné",
                [](ViewerState& state) -> float& { return state.softness; }, 0.0, kSoftest);
            commands.addVariable("shadows range",
                "dosah stínů slunce a měsíce v metrech, 0 = bez nich; po startu se --shadow-range 0 zapni i set shadows map 4096",
                [](ViewerState& state) -> float& { return state.shadowRange; }, 0.0, kLongestShadows);
            commands.addVariable("shadows detail",
                "od jaké části vzdálenosti vrhá stín hrubší úroveň modelu a tráva žádný, 1 = jako v obraze",
                [](ViewerState& state) -> float& { return state.shadowDetail; }, kLeastShadowDetail, 1.0);
            commands.addVariable("shadows interval",
                "kolikátý snímek nejpozději překreslí nejvzdálenější stíny, 1 = každý",
                [](ViewerState& state) -> uint32_t& { return state.shadowInterval; }, 1.0, Render::ShadowSettings::kMaxFarInterval);
            commands.addVariable("shadows smallest",
                "poloměr nejmenšího předmětu se stínem v bodech mapy, 0 = stíní vše",
                [](ViewerState& state) -> float& { return state.smallestCaster; }, 0.0, kLargestSmallCaster);
            commands.addVariable("wind", "násobek větru ve stromech a trávě, 1 = podle počasí",
                [](ViewerState& state) -> float& { return state.windScale; }, 0.0, kStrongestWind);
            commands.addVariable("lights range", "násobek dosahu ohňů, svíček a pochodně, 1 = podle scény",
                [](ViewerState& state) -> float& { return state.lampRange; }, kShortestLampRange, kLongestLampRange);
            commands.addVariable("lights strength", "násobek síly ohňů, svíček a pochodně, 1 = podle scény, 0 = nesvítí",
                [](ViewerState& state) -> float& { return state.lampStrength; }, 0.0, kStrongestLamps);
            commands.addVariable("lights softness", "měkkost stínů od ohňů a pochodně navíc k shadows softness: 0 = ostré, 1 = běžné",
                [](ViewerState& state) -> float& { return state.lampSoftness; }, 0.0, kSoftest);
            commands.addVariable("heathaze", "vlnění horkého vzduchu nad plameny, 1 = běžné, 0 = bez",
                [](ViewerState& state) -> float& { return state.heatStrength; }, 0.0, HeatHaze::kStrongest);
            commands.addVariable("normalmaps", "nerovnosti povrchu z normálových map",
                [](ViewerState& state) -> bool& { return state.normalMaps; });
            commands.addVariable("parallax", "násobek hloubky spár a nerovností, 1 = podle scény, 0 = rovný povrch; jen D3D12",
                [](ViewerState& state) -> float& { return state.parallax; }, 0.0, kDeepestParallax);
            commands.addVariable("displacement strength", "násobek skutečného posunutí povrchu, 1 = podle scény, 0 = bez; jen D3D12",
                [](ViewerState& state) -> float& { return state.displacement.scale; }, 0.0, Render::Displacement::kLargestScale);
            commands.addVariable("displacement range", "do kolika metrů od kamery se povrch posouvá; jen D3D12",
                [](ViewerState& state) -> float& { return state.displacement.reach; }, kNearestDisplacement, kFarthestDisplacement);
            commands.addVariable("displacement detail", "nejkratší hrana dělených trojúhelníků v metrech; menší = jemnější a dražší; jen D3D12",
                [](ViewerState& state) -> float& { return state.displacement.finest; }, kFinestDisplacement, kCoarsestDisplacement);
            commands.addVariable("specular", "odlesky na lesklých površích",
                [](ViewerState& state) -> bool& { return state.specular; });
            if (!hand.empty())
            {
                commands.addVariable("torch", "pochodeň v ruce",
                    [](ViewerState& state) -> bool& { return state.torch; });
            }
            registerTerrainCommands(commands);
            if (!climate.kinds.empty())
            {
                if (start.particles)
                {
                    commands.addVariable("particles", "místní mlha, prach, tříšť vodopádů a kouř",
                        [](ViewerState& state) -> bool& { return state.particles; });
                }
                registerWeatherCommand(commands);
            }
            if (hasDayTime())
            {
                commands.addSetting({
                    .name = "hour",
                    .parameters = "<0 až 24> | next",
                    .description = "denní doba; next přetočí na další část dne jako klávesa T",
                    .choices = { "next" },
                },
                    [](ViewerState& state) { return std::format("{:.2f}", timeOfDay(state.day) * kHoursPerDay); },
                    [](ViewerState& state, const Arguments& arguments) { return setHour(state, arguments); });
            }
            registerObjectCommands(commands);
        }

        void registerWeatherCommand(Host::CommandTable<ViewerState>& commands) const
        {
            using Arguments = Host::CommandArguments;
            Host::CommandInfo weather{ .name = "weather", .parameters = "<jméno>", .description = "počasí, přejde plynule" };
            for (size_t i = 0; i < climate.selectable(); ++i)
            {
                weather.choices.push_back(climate.kinds[i].name);
            }
            commands.addSetting(std::move(weather),
                [this](ViewerState& state) { return climate.kinds[state.weather].name; },
                [this](ViewerState& state, const Arguments& arguments) { return setWeather(state, arguments); });
        }

        // Rozlehly teren a skutecne slunce.
        void registerTerrainCommands(Host::CommandTable<ViewerState>& commands) const
        {
            using Arguments = Host::CommandArguments;
            if (daylight)
            {
                commands.addSetting({
                    .name = "date",
                    .parameters = "<den>.<měsíc>.[rok]",
                    .description = "datum: podle něj jde slunce, hvězdy a měsíc i s fází",
                },
                    [this](ViewerState& state) { return dateText(state.day); },
                    [this](ViewerState& state, const Arguments& arguments) { return setDate(state, arguments); });
                commands.addSetting({
                    .name = "fog",
                    .parameters = "distance | valley | none",
                    .description = "opar v dálce (s počasím podle něj), mlha v údolích, nebo nic",
                    .choices = { "distance", "valley", "none" },
                },
                    [](ViewerState& state) { return std::string(kFogNames[size_t(state.fog)]); },
                    [](ViewerState& state, const Arguments& arguments) { return setFog(state, arguments); });
                commands.addVariable("fog range", "kolikrát dál je vidět skrz opar v dálce, 1 = podle scény a počasí",
                    [](ViewerState& state) -> float& { return state.fogReach; }, 0.1, 100.0);
            }
            if (terrain.empty())
            {
                return;
            }
            commands.addVariable("terrain quality", "barvy podle kvality textur terénu: čím lepší textura, tím červenější",
                [](ViewerState& state) -> bool& { return state.terrain.showsTextureQuality; });
            static constexpr const char* kLevelNames[] = { "terrain detail", "terrain near", "terrain middle" };
            static_assert(std::size(kLevelNames) == Terrain::kMaxLevels - 1, "posledni uroven dosah nema");
            for (size_t level = 0; level + 1 < terrain.levelCount(); ++level)
            {
                commands.addVariable(kLevelNames[level],
                    std::format("do kolika metrů od kamery se kreslí {}. nejpřesnější síť terénu", level + 1),
                    [level](ViewerState& state) -> float& { return state.terrain.reach[level]; }, 0.0, Terrain::kLongestLevel);
            }
            static constexpr const char* kRingNames[] = { "surroundings", "horizon" };
            static constexpr const char* kRingLevelNames[] = { "near", "middle", "far" };
            static_assert(std::size(kRingNames) == Terrain::kMaxRings);
            static_assert(std::size(kRingLevelNames) == Terrain::kMaxLevels - 1, "posledni uroven dosah nema");
            for (size_t ring = 0; ring < surroundings.size(); ++ring)
            {
                for (size_t level = 0; level + 1 < surroundings[ring].levelCount(); ++level)
                {
                    commands.addVariable(std::format("{} {}", kRingNames[ring], kRingLevelNames[level]),
                        std::format("do kolika metrů od kamery se kreslí {}. nejpřesnější síť {}. prstence okolí", level + 1, ring + 1),
                        [ring, level](ViewerState& state) -> float& { return state.surroundings[ring].reach[level]; }, 0.0, Terrain::kLongestLevel);
                }
            }
            commands.addSetting({
                .name = "terrain relief",
                .parameters = "combined | measured | rock | none",
                .description = "povrch zblízka: naměřený tvar s vypočítanou hrubostí, jen naměřený, jen vypočítaná skála, nebo síť; jen D3D12",
                .choices = { "combined", "measured", "rock", "none" },
            },
                [](ViewerState& state) { return std::string(kReliefNames[size_t(state.terrain.relief)]); },
                [](ViewerState& state, const Arguments& arguments) { return setRelief(state, arguments); });
            if (terrain.hasSurveyed())
            {
                commands.addVariable("terrain measuredrange", "do kolika metrů od kamery se kreslí naměřený povrch",
                    [](ViewerState& state) -> float& { return state.terrain.surveyedRange; }, 1.0, Terrain::kLongestRelief);
                commands.addVariable("terrain measureddetail", "nejkratší hrana naměřeného povrchu v metrech; data mají bod po 1 m",
                    [](ViewerState& state) -> float& { return state.terrain.surveyedDetail; }, Terrain::kFinestRelief, Terrain::kCoarsestRelief);
            }
            commands.addVariable("earth curved", "zakřivení Země",
                [](ViewerState& state) -> bool& { return state.terrain.curved; });
            commands.addVariable("earth radius", "poloměr Země v kilometrech, skutečný je 6371; menší = svět dřív mizí za obzorem",
                [](ViewerState& state) -> float& { return state.terrain.earthRadius; }, Terrain::kSmallestEarth, Terrain::kLargestEarth);
            commands.addVariable("earth refraction", "lom světla ve vzduchu: 0.13 běžný, 1 zakřivení Země přesně vyrovná",
                [](ViewerState& state) -> float& { return state.terrain.refraction; }, 0.0, 1.0);
        }

        static constexpr const char* kFogNames[] = { "distance", "valley", "none" };   // poradi Daylight::Fog

        static constexpr const char* kReliefNames[] = { "combined", "measured", "rock", "none" };   // poradi Terrain::Relief

        static bool setRelief(ViewerState& state, const Host::CommandArguments& arguments)
        {
            for (size_t i = 0; i < std::size(kReliefNames); ++i)
            {
                if (arguments.count() == 1 && arguments.text(0) == kReliefNames[i])
                {
                    state.terrain.relief = static_cast<Terrain::Relief>(i);
                    return true;
                }
            }
            return false;
        }

        static bool setFog(ViewerState& state, const Host::CommandArguments& arguments)
        {
            for (size_t i = 0; i < std::size(kFogNames); ++i)
            {
                if (arguments.count() == 1 && arguments.text(0) == kFogNames[i])
                {
                    state.fog = static_cast<Daylight::Fog>(i);
                    return true;
                }
            }
            return false;
        }

        void describeKeys(Host::CommandTable<ViewerState>& commands) const
        {
            commands.describeKey("W S A D", "let nebo chůze");
            commands.describeKey("E Q", "nahoru a dolů, jen při letu; nahoru i mezerník");
            commands.describeKey("Shift Ctrl", "rychle a pomalu");
            commands.describeKey("F", "chůze, nebo let");
            commands.describeKey("G", "kamera při letu prochází vším");
            commands.describeKey("C", "zastaví a pustí čas");
            commands.describeKey("K", "měkkost okrajů stínu");
            commands.describeKey("N", "normálové mapy");
            commands.describeKey("O", "odlesky");
            if (!hand.empty())
            {
                commands.describeKey("L", "pochodeň v ruce");
            }
            else if (!terrain.empty())
            {
                commands.describeKey("L", "barvy podle kvality textur terénu");
            }
            if (!climate.kinds.empty())
            {
                commands.describeKey("P", "další počasí");
            }
            if (hasDayTime())
            {
                commands.describeKey("+ -", "čas dopředu a zpět");
                commands.describeKey("T", "další část dne");
            }
            else
            {
                commands.describeKey("+ -", "rychlost letu");
            }
            commands.describeKey("I", "okénko s výškou kamery, vzdáleností a dalšími údaji");
            commands.describeKey("R", "drž: šipky a PageUp / PageDown kurzor ve světě otáčejí, jinak ho posouvají");
            commands.describeKey("NUM1 NUM2 NUM3 NUM4 NUM6 NUM7 NUM8 NUM9", "posun a otáčení kurzoru ve světě");
            commands.describeKey("Enter NUM5", "kurzor ve světě jede za pohledem, nebo stojí");
            commands.describeKey("kolečko", "rychlost letu");
            commands.describeKey("Esc", "se zavřenou konzolí a volným kurzorem ukončí program");
        }

        // Cim se kamera diva: "set camera fov 34.2".
        static void registerLensCommands(Host::CommandTable<ViewerState>& commands)
        {
            using Arguments = Host::CommandArguments;
            commands.addVariable("camera fov", "svislý zorný úhel ve stupních, méně = přiblížení",
                [](ViewerState& state) -> float& { return state.fov; }, SceneView::kNarrowestView, SceneView::kWidestView);
            commands.addVariable("camera near", "blízká ořezová rovina v metrech; u stěn se sama přiblíží",
                [](ViewerState& state) -> float& { return state.nearPlane; }, 0.02, 9.0);
            commands.addVariable("camera far", "vzdálená ořezová rovina v metrech; menší ořízne i oblohu",
                [](ViewerState& state) -> float& { return state.farPlane; }, 10.0, SceneView::kFarthestPlane);
            commands.addVariable("camera origin-step", "po kolika metrech se počátek kreslení posouvá za kamerou; 0 = stojí v nule (daleko od ní se obraz zblízka chvěje)",
                [](ViewerState& state) -> float& { return state.originStep; }, 0.0, SceneView::kLongestOriginStep);
            commands.addVariable("camera size", "kolik metrů světa je na výšku obrazu s projekcí ortho",
                [](ViewerState& state) -> float& { return state.orthographicSize; }, 1.0, 5000.0);
            commands.addSetting({
                .name = "camera projection",
                .parameters = "perspective | ortho",
                .description = "ortho = rovnoběžná: vzdálené věci jsou stejně velké, velikost výřezu určí camera size;"
                               " mlha a stíny slunce se s ní nekreslí",
                .choices = { "perspective", "ortho" },
            },
                [](ViewerState& state) { return std::string(state.orthographic ? "ortho" : "perspective"); },
                [](ViewerState& state, const Arguments& arguments)
                {
                    const std::string_view wanted = arguments.text(0);
                    if (arguments.count() != 1 || (wanted != "ortho" && wanted != "perspective"))
                    {
                        return false;
                    }
                    state.orthographic = wanted == "ortho";
                    return true;
                });
        }

        // Prostorovy kurzor a vkladani modelu na jeho misto.
        void registerObjectCommands(Host::CommandTable<ViewerState>& commands) const
        {
            using Arguments = Host::CommandArguments;
            using Output = Host::CommandOutput;
            commands.describeCategory("add", "vloží do světa");
            commands.describeCategory("remove", "odebere ze světa");
            commands.addSetting({
                .name = "marker",
                .parameters = "on | off | toggle",
                .description = "kurzor ve světě: šipky a PageUp/PageDown posouvají, s klávesou R otáčejí,"
                               " Shift rychle, Ctrl jemně; Enter ho pustí za pohledem, nebo zastaví."
                               " Numerický blok: 8 2 4 6 posun, 9 3 výška, 7 1 otáčení, 5 jako Enter",
                .choices = { "on", "off", "toggle" },
                .partOfView = false,
            },
                [](ViewerState& state) { return std::string(state.cursor.shown ? "on" : "off"); },
                [](ViewerState& state, const Arguments& arguments)
                {
                    if (arguments.count() != 1 || !arguments.flag(0, state.cursor.shown))
                    {
                        return false;
                    }
                    state.cursor.follows = true;
                    return true;
                });
            commands.addSetting({
                .name = "marker position",
                .parameters = "<x> <y> <z>",
                .description = "místo kurzoru v metrech; kurzor tam zůstane",
                .partOfView = false,
            },
                [](ViewerState& state) { return written(state.cursor.position); },
                [](ViewerState& state, const Arguments& arguments)
                {
                    Vec4 wanted(0.0f, 0.0f, 0.0f, 1.0f);
                    if (!readThree(arguments, wanted))
                    {
                        return false;
                    }
                    state.cursor.position = wanted;
                    state.cursor.follows = false;
                    return true;
                });
            commands.addSetting({
                .name = "marker rotation",
                .parameters = "<svislá osa> <předklon> <náklon>",
                .description = "natočení kurzoru ve stupních, 0 0 0 = rovně",
                .partOfView = false,
            },
                [](ViewerState& state)
                {
                    return written(Vec4(state.cursor.yaw, state.cursor.pitch, state.cursor.roll, 0.0f));
                },
                [](ViewerState& state, const Arguments& arguments)
                {
                    Vec4 degrees(0.0f, 0.0f, 0.0f, 0.0f);
                    if (!readThree(arguments, degrees))
                    {
                        return false;
                    }
                    state.cursor.yaw = degrees.x;
                    state.cursor.pitch = degrees.y;
                    state.cursor.roll = degrees.z;
                    return true;
                });

            commands.add({
                .name = "save scene",
                .parameters = "<jméno>",
                .description = "uloží vložené objekty a místo kamery jako scénu vedle té načtené;"
                               " příště ji otevře přepínač --scene jméno",
            },
                [this](ViewerState& state, const Arguments& arguments, Output& out) { saveScene(state, arguments, out); });
            commands.add({ .name = "show scene", .description = "co je načtené: soubor, počty, kolize a jak dlouho načítání trvalo" },
                [this](ViewerState& state, const Arguments&, Output& out) { describeScene(state, out); });
            commands.add({ .name = "show objects", .description = "vložené objekty a kde stojí" },
                [this](ViewerState& state, const Arguments&, Output& out) { listObjects(state, out); });
            if (models.empty())
            {
                return;
            }
            Host::CommandInfo addObject{
                .name = "add object",
                .parameters = "<model>",
                .description = "vloží model na místo a s natočením kurzoru",
            };
            for (const SceneWorld::Model& model : models)
            {
                addObject.choices.push_back(model.name);
            }
            commands.add(std::move(addObject),
                [this](ViewerState& state, const Arguments& arguments, Output& out) { addPlaced(state, arguments, out); });
            commands.add({
                .name = "remove object",
                .parameters = "[číslo]",
                .description = "odebere vložený objekt, bez čísla poslední",
            },
                [this](ViewerState& state, const Arguments& arguments, Output& out) { removePlaced(state, arguments, out); });
        }

        static std::string written(const Vec4& three)
        {
            return std::format("{:.2f} {:.2f} {:.2f}", three.x, three.y, three.z);
        }

        // presne tri cisla
        static bool readThree(const Host::CommandArguments& arguments, Vec4& out)
        {
            return arguments.count() == 3 && arguments.number(0, out.x) && arguments.number(1, out.y) && arguments.number(2, out.z);
        }

        void addPlaced(ViewerState& state, const Host::CommandArguments& arguments, Host::CommandOutput& out) const
        {
            if (!state.cursor.shown)
            {
                out.fail("nejdřív zapni kurzor: set marker on");
                return;
            }
            const auto wanted = [&](const SceneWorld::Model& model) { return model.name == arguments.text(0); };
            const auto model = std::find_if(models.begin(), models.end(), wanted);
            if (arguments.count() != 1 || model == models.end())
            {
                out.fail("čekám jméno modelu, nabídka se ukáže při psaní");
                return;
            }
            state.cursor.aim(placeAhead(state, distanceAlong(state, state.view.forward())));   // kurzor zapnuty v temze kroku
            PlacedObject object{
                .model = size_t(model - models.begin()),
                .place = state.cursor.place(),
            };
            if (object.model == lampModel)
            {
                object.lamp = handLamp;   // pochoden sviti i polozena
            }
            state.placed.push_back(object);
            out.print(std::format("{}: {} na {}", state.placed.size(), model->name, written(state.cursor.position)));
        }

        void removePlaced(ViewerState& state, const Host::CommandArguments& arguments, Host::CommandOutput& out) const
        {
            size_t number = state.placed.size();
            const bool valid = arguments.count() == 0 || (arguments.count() == 1 && arguments.number(0, number));
            if (!valid || number < 1 || number > state.placed.size())
            {
                out.fail("takový objekt není, seznam vypíše show objects");
                return;
            }
            const auto removed = state.placed.begin() + std::ptrdiff_t(number - 1);
            out.print("odebráno: " + models[removed->model].name);
            state.placed.erase(removed);
        }

        // Prepise jen scenu, ktera k tomu je ("editable") a ve ktere se prave pracuje;
        // vygenerovany svet a jine ulozene sceny zustanou.
        void saveScene(ViewerState& state, const Host::CommandArguments& arguments, Host::CommandOutput& out) const
        {
            const std::string name(arguments.text(0));
            if (arguments.count() != 1 || !Host::ConsoleStorage::isFileName(name))
            {
                out.fail("jméno smí mít jen písmena bez diakritiky, číslice, pomlčku a podtržítko");
                return;
            }
            std::filesystem::path file = scene.file;
            file.replace_filename(name + ".json");
            std::error_code ignored;
            if (name != state.editedScene && std::filesystem::exists(file, ignored))
            {
                out.fail("scéna " + name + " už je; zvol jiné jméno, nebo ji otevři přepínačem --scene " + name);
                return;
            }
            if (name == state.editedScene && std::filesystem::exists(file, ignored) && changedAt(file) != state.editedAt)
            {
                out.fail("soubor " + name + ".json mezitím někdo změnil; ulož scénu pod jiným jménem");
                return;
            }
            const Assets::SceneStart camera{
                .position = state.view.position.rounded(),
                .yaw = state.view.yaw,
                .pitch = state.view.pitch,
            };
            std::vector<std::string> objects = keptObjects;
            for (const PlacedObject& object : state.placed)
            {
                objects.push_back(sceneTextOf(object));
            }
            std::string text;
            try
            {
                text = Assets::sceneTextWith(scene, name, camera, objects);
            }
            catch (const std::exception& error)   // velke scene muze dojit pamet
            {
                out.fail(std::string("scéna nejde uložit: ") + error.what());
                return;
            }
            if (!Assets::writeSceneFile(file, text))
            {
                out.fail("scéna nejde uložit do " + Core::pathToUtf8(file));
                return;
            }
            state.editedScene = name;
            state.editedAt = changedAt(file);
            out.print(std::format("uloženo {} objektů, příště --scene {}", state.placed.size(), name));
        }

        static std::filesystem::file_time_type changedAt(const std::filesystem::path& file)
        {
            std::error_code ignored;
            return std::filesystem::last_write_time(file, ignored);
        }

        // Objekt ze sceny se od nacteni nezmenil: zustane mu presne jeho text, i to,
        // co Svet nezna.
        std::string sceneTextOf(const PlacedObject& object) const
        {
            if (object.source)
            {
                return objectSources[*object.source];
            }
            std::optional<Assets::SceneLight> light;
            if (object.lamp)
            {
                const Render::PointLight& lamp = object.lamp->light;
                light = Assets::SceneLight{
                    .offset = lamp.position,
                    .color = { lamp.color.r, lamp.color.g, lamp.color.b },
                    .range = lamp.range,
                    .flicker = object.lamp->flicker,
                };
            }
            return Assets::sceneObjectText(models[object.model].name, object.place, light);
        }

        void describeScene(const ViewerState& state, Host::CommandOutput& out) const
        {
            out.print("soubor " + facts.file);
            out.print(state.editedScene.empty() ? "načtená scéna se nepřepisuje, save scene chce jiné jméno"
                                                : "save scene " + state.editedScene + " ji přepíše");
            out.print(std::format("{} kusů světa, {} modelů k vložení, {} vložených objektů, {} světel",
                facts.pieces, models.size(), state.placed.size(), lampCount(state)));
            out.print(std::format("kolize {}: {} kusů, {} trojúhelníků",
                facts.ownCollision ? "z vlastního modelu scény" : "z kresleného světa", facts.solidPieces, solid.triangleCount()));
            out.print(std::format("načtení {:.1f} s: scéna s modely a texturami {:.1f} s, kolize {:.1f} s (spuštění grafiky navíc)",
                facts.loadSeconds + facts.solidSeconds, facts.loadSeconds, facts.solidSeconds));
        }

        void listObjects(const ViewerState& state, Host::CommandOutput& out) const
        {
            if (state.placed.empty())
            {
                out.print("žádný vložený objekt");
            }
            for (size_t i = 0; i < state.placed.size(); ++i)
            {
                const PlacedObject& object = state.placed[i];
                out.print(std::format("{}: {} na {}", i + 1, models[object.model].name, written(object.origin())));
            }
        }

        bool moveCamera(ViewerState& state, const Host::CommandArguments& arguments) const
        {
            Vec4 position = state.view.position.rounded();
            if (!readThree(arguments, position))
            {
                return false;
            }
            state.view.position = position;
            state.velocity = Vec4(0.0f, 0.0f, 0.0f, 0.0f);
            if (state.walking)
            {
                startWalking(state);
            }
            return true;
        }

        static bool turnCamera(ViewerState& state, const Host::CommandArguments& arguments)
        {
            float yaw = 0.0f;
            float pitch = state.view.pitch * kDegreesPerRadian;
            const bool turned = arguments.number(0, yaw);
            const bool tilted = arguments.count() < 2 || arguments.number(1, pitch);
            if (!turned || !tilted || arguments.count() > 2)
            {
                return false;
            }
            state.view.yaw = yaw / kDegreesPerRadian;
            state.view.setPitch(pitch / kDegreesPerRadian);
            return true;
        }

        bool setWalking(ViewerState& state, const Host::CommandArguments& arguments) const
        {
            bool walking = state.walking;
            if (arguments.count() != 1 || !arguments.flag(0, walking))
            {
                return false;
            }
            if (walking && !state.walking)
            {
                startWalking(state);
            }
            const bool started = state.walking;
            state.walking = state.walking && walking;
            return started || !walking;
        }

        static bool setDisplay(ViewerState& state, const Host::CommandArguments& arguments)
        {
            if (arguments.count() != 1 || (arguments.text(0) != "scene" && arguments.text(0) != "collision"))
            {
                return false;
            }
            state.showsCollision = arguments.text(0) == "collision";
            return true;
        }

        static bool setHour(ViewerState& state, const Host::CommandArguments& arguments)
        {
            if (arguments.count() == 1 && arguments.text(0) == "next")
            {
                skipToNextPartOfDay(state);
                return true;
            }
            double hour = 0.0;
            if (arguments.count() != 1 || !arguments.number(0, hour) || hour < 0.0 || hour > kHoursPerDay)
            {
                return false;
            }
            state.day = std::floor(state.day) + hour / kHoursPerDay;
            state.daySkip = 0.0;
            return true;
        }

        std::chrono::sys_days firstDay() const
        {
            return std::chrono::year(daylight->year) / std::chrono::January / 1;
        }

        std::string dateText(double day) const
        {
            const std::chrono::year_month_day date(firstDay() + std::chrono::days(int(std::floor(day))));
            return std::format("{}.{}.{}", unsigned(date.day()), unsigned(date.month()), int(date.year()));
        }

        // "11.6." nebo "11.6.2027"; denni doba zustane
        bool setDate(ViewerState& state, const Host::CommandArguments& arguments) const
        {
            if (arguments.count() != 1)
            {
                return false;
            }
            std::istringstream text{ std::string(arguments.text(0)) };
            int day = 0;
            int month = 0;
            int year = daylight->year;
            char firstDot = 0;
            char secondDot = 0;
            if (!(text >> day >> firstDot >> month) || firstDot != '.')
            {
                return false;
            }
            if (text >> secondDot && (secondDot != '.' || (!(text >> std::ws).eof() && !(text >> year))))
            {
                return false;
            }
            const std::chrono::year_month_day date{ std::chrono::year(year), std::chrono::month(unsigned(month)), std::chrono::day(unsigned(day)) };
            if (day < 1 || month < 1 || year < 2000 || year > 2099 || !date.ok())
            {
                return false;
            }
            const double days = double((std::chrono::sys_days(date) - firstDay()).count());
            state.day = days + (state.day - std::floor(state.day));
            return true;
        }

        bool setWeather(ViewerState& state, const Host::CommandArguments& arguments) const
        {
            for (size_t i = 0; i < climate.selectable() && arguments.count() == 1; ++i)
            {
                if (climate.kinds[i].name == arguments.text(0))
                {
                    state.weather = i;
                    return true;
                }
            }
            return false;
        }

        // klavesy, ktere neco zapnou nebo vypnou
        void updateSwitches(ViewerState& state, const Input::Keyboard& keys) const
        {
            if (keys.wasPressed(Input::KeyMap::KEY_F))
            {
                if (state.walking)
                {
                    state.walking = false;
                }
                else
                {
                    startWalking(state);
                }
                Core::Log::info("Svet: %s", state.walking ? "chuze" : "let");
            }
            if (keys.wasPressed(Input::KeyMap::KEY_G))
            {
                state.ghost = !state.ghost;
                Core::Log::info("Svet: pri letu %s", state.ghost ? "prochazi kamera vsim" : "se do sten narazi");
            }
            if (keys.wasPressed(Input::KeyMap::KEY_C))
            {
                state.timePaused = !state.timePaused;
            }
            if (keys.wasPressed(Input::KeyMap::KEY_L))
            {
                bool& shown = hand.empty() ? state.terrain.showsTextureQuality : state.torch;
                shown = !shown;
            }
            if (keys.wasPressed(Input::KeyMap::KEY_N))
            {
                state.normalMaps = !state.normalMaps;
                Core::Log::info("Svet: normalove mapy %s", state.normalMaps ? "zapnute" : "vypnute");
            }
            if (keys.wasPressed(Input::KeyMap::KEY_O))
            {
                state.specular = !state.specular;
                Core::Log::info("Svet: odlesky %s", state.specular ? "zapnute" : "vypnute");
            }
            if (keys.wasPressed(Input::KeyMap::KEY_I))
            {
                state.panel.shown = !state.panel.shown;
            }
            if (keys.wasPressed(Input::KeyMap::KEY_K))
            {
                // ostre, pak cim dal mekci, a znovu
                const float* const end = std::end(kSoftnessSteps);
                const float* const next = std::upper_bound(std::begin(kSoftnessSteps), end, state.softness);
                state.softness = next == end ? kSoftnessSteps[0] : *next;
                Core::Log::info("Svet: mekkost stinu %.3g", state.softness);
            }
        }

        static Terrain::Sight sightOf(const ViewerState& state)
        {
            return Terrain::Sight::through(state.view.position.rounded(), state.view.forward(), state.fov);
        }

        static void lookAround(ViewerState& state, const Input::Mouse& mouse)
        {
            constexpr float kRadiansPerCount = 0.0022f;
            if (!mouse.isLocked())
            {
                return;
            }
            const float right = static_cast<float>(mouse.motionX()) * kRadiansPerCount;
            const float down = static_cast<float>(mouse.motionY()) * kRadiansPerCount;
            // v priblizeni se otaci umerne pomaleji, jinak by obraz pod mysi odletel
            const float zoom = std::min(1.0f, state.fov / kUnslowedView);
            state.view.turn(right * zoom, -down * zoom);
        }

        // -1, 0 nebo 1 podle dvojice protichudnych klaves
        static float axis(const Input::Keyboard& keys, Input::KeyMap plus, Input::KeyMap minus)
        {
            return float(keys.isDown(plus)) - float(keys.isDown(minus));
        }

        // kam klavesy posilaji letici kameru; delka nic neznamena, 0 = stat
        static Vec4 flightDirection(const ViewerState& state, const Input::Keyboard& keys)
        {
            const float ahead = axis(keys, Input::KeyMap::KEY_W, Input::KeyMap::KEY_S);
            const float sideways = axis(keys, Input::KeyMap::KEY_D, Input::KeyMap::KEY_A);
            const bool rising = keys.isDown(Input::KeyMap::KEY_E) || keys.isDown(Input::KeyMap::KEY_SPACE);
            const float upward = float(rising) - float(keys.isDown(Input::KeyMap::KEY_Q));
            return state.view.direction(ahead, sideways, upward);
        }

        // Oci jsou tam, kde byla kamera; kdyz je bliz u zeme, postavi se na ni. Z vysky spadne.
        // Ve svete, kde neni do ceho narazit, se chodit neda.
        void startWalking(ViewerState& state) const
        {
            if (solid.triangleCount() == 0)
            {
                Core::Log::warning("Svet: neni po cem chodit, svet nema pevne povrchy");
                return;
            }
            const Vec4 down = kUp * -(kEyeHeight - kHeadRadius);
            const std::optional<Physics::SweepHit> hit = Physics::sweepSphere(solid, kHeadRadius, state.view.position.rounded(), down);
            const Vec4 lowest = state.view.position.rounded() + down * (hit ? hit->fraction : 1.0f);
            state.velocity = Vec4(0.0f, 0.0f, 0.0f, 0.0f);
            state.walking = true;
            state.body = Physics::CharacterState{};
            state.body.feet = lowest - kUp * kHeadRadius;
            state.body.feet.w = 1.0f;
            state.eyeLag = 0.0f;
        }

        // Chuze po zemi: do sten se nenarazi skrz, resi to engine.
        void walk(ViewerState& state, const Input::Keyboard& keys, float dt) const
        {
            const float ahead = axis(keys, Input::KeyMap::KEY_W, Input::KeyMap::KEY_S);
            const float sideways = axis(keys, Input::KeyMap::KEY_D, Input::KeyMap::KEY_A);
            const Vec4 direction = state.view.levelDirection(ahead, sideways);
            float speed = kWalkSpeed;
            if (keys.isDown(Input::KeyMap::KEY_SHIFT))
            {
                speed = kRunSpeed;
            }
            else if (keys.isDown(Input::KeyMap::KEY_CTRL))
            {
                speed = kSneakSpeed;
            }
            accelerate(state, direction, speed, dt);

            const Physics::CharacterState before = state.body;
            state.body = Physics::moveCharacter(solid, kWalker, before, state.velocity, dt);
            if (before.grounded && state.body.grounded)
            {
                // jen skok na schodu; po svahu jdou oci s telem
                const float change = state.body.feet.y - before.feet.y;
                const float steepest = std::tan(GLibpp::Math::deg2rad(kWalker.maxSlope));
                const float byWalking = state.velocity.length() * dt * steepest;
                state.eyeLag += change - std::clamp(change, -byWalking, byWalking);
            }
            constexpr float kEyeTau = 0.06f;   // s, za jak dlouho oci dojedou na schod
            state.eyeLag *= std::exp(-dt / kEyeTau);
            state.view.position = eyesOf(state);

            constexpr float kLostDepth = 20.0f;   // m pod svetem
            if (state.body.feet.y < lowestGround - kLostDepth)
            {
                state.walking = false;
                state.velocity = Vec4(0.0f, 0.0f, 0.0f, 0.0f);
                Core::Log::warning("Svet: postava spadla pod svet, dal se leti");
            }
        }

        // Oci postavy. Ze schodu dojizdeji shora, nad hlavu ale jen kam pusti strop.
        Vec4 eyesOf(const ViewerState& state) const
        {
            const Vec4 rest = state.body.feet + kUp * kEyeHeight;
            const Vec4 lag = kUp * -state.eyeLag;
            const std::optional<Physics::SweepHit> hit = Physics::sweepSphere(solid, kHeadRadius, rest, lag);
            Vec4 eyes = rest + lag * (hit ? hit->fraction : 1.0f);
            eyes.w = 1.0f;
            return eyes;
        }

        void fly(ViewerState& state, const Input::Keyboard& keys, float dt) const
        {
            float speed = state.baseSpeed;
            if (keys.isDown(Input::KeyMap::KEY_SHIFT))
            {
                speed *= 4.0f;
            }
            if (keys.isDown(Input::KeyMap::KEY_CTRL))
            {
                speed *= 0.25f;
            }

            accelerate(state, flightDirection(state, keys), speed, dt);
            const Vec4 displacement = state.velocity * dt;
            if (state.ghost)
            {
                state.view.position = state.view.position + displacement;
                return;
            }
            // kolize pocitaji ve floatu, presne polohe se pricte, o kolik posunuly
            const Vec4 before = state.view.position.rounded();
            const Vec4 moved = Physics::moveSphere(solid, kFlightRadius, before, displacement);
            state.view.position = state.view.position + (moved - before);
        }

        // Plynuly rozjezd a dojezd na rychlost speed ve smeru direction (delka nic neznamena, 0 = stat).
        static void accelerate(ViewerState& state, const Vec4& direction, float speed, float dt)
        {
            const float length = direction.length();
            const bool moving = length > 1e-4f;
            const Vec4 wantedVelocity = moving ? direction * (speed / length) : Vec4(0.0f, 0.0f, 0.0f, 0.0f);

            // rozjezd i dojezd s casovou konstantou ~0,15 s, nezavisle na kroku
            constexpr float kTau = 0.15f;
            const float approach = 1.0f - std::exp(-dt / kTau);
            state.velocity = state.velocity + (wantedVelocity - state.velocity) * approach;
            state.velocity.w = 0.0f;
        }

        // ---- cas a pocasi ----

        // Klavesy + a - (stisk 10 minut, drzeni 1,5 h za sekundu) a T (dalsi cast dne).
        static void updateDayTime(ViewerState& state, const Input::Keyboard& keys, float dt)
        {
            shiftDayTime(state, keys, Input::KeyMap::KEY_PLUS, 1.0, dt);
            shiftDayTime(state, keys, Input::KeyMap::KEY_MINUS, -1.0, dt);
            if (keys.wasPressed(Input::KeyMap::KEY_T))
            {
                skipToNextPartOfDay(state);
            }
            const double skip = std::min(state.daySkip, dt * kSkipRate);
            state.day += skip;
            state.daySkip -= skip;
        }

        static void shiftDayTime(ViewerState& state, const Input::Keyboard& keys, Input::KeyMap key, double sign,
            float dt)
        {
            constexpr double kPressStep = 10.0 / kMinutesPerDay;      // dne
            constexpr double kHoldRate = 1.5 / kHoursPerDay;          // dne za sekundu
            if (keys.wasPressed(key))
            {
                state.day += sign * kPressStep;
                state.daySkip = 0.0;
            }
            else if (keys.isDown(key))
            {
                state.day += sign * dt * kHoldRate;
                state.daySkip = 0.0;
            }
        }

        // behem pretaceni az za jeho cil
        static void skipToNextPartOfDay(ViewerState& state)
        {
            // rano, poledne, vecer, pulnoc, dalsi rano
            constexpr double kPartsOfDay[] = { 0.29, 0.5, 0.86, 1.0, 1.29 };
            constexpr double kTooClose = 0.005;
            const double from = state.day + state.daySkip;
            const double midnight = std::floor(from);
            for (const double part : kPartsOfDay)
            {
                if (midnight + part > from + kTooClose)
                {
                    state.daySkip = midnight + part - state.day;
                    return;
                }
            }
        }

        Weather::Moment momentOf(double day) const
        {
            const float dayTime = timeOfDay(day);
            return {
                .dayTime = dayTime,
                .sunElevation = daylight ? Daylight::sunAt(*daylight, day).elevation : 0.0f,
            };
        }

        void updateWeather(ViewerState& state, const Input::Keyboard& keys, float dt) const
        {
            if (keys.wasPressed(Input::KeyMap::KEY_P))
            {
                state.weather = (state.weather + 1) % climate.selectable();
                Core::Log::info("Svet: pocasi %s", climate.kinds[state.weather].name.c_str());
            }
            const Weather::Air target = climate.at(state.weather, momentOf(state.day), state.view.position.rounded());
            const float approach = 1.0f - std::exp(-dt / kWeatherTau);
            state.air = Weather::mix(state.air, target, approach);
        }

        // ---- kresleni ----

        // Pochoden v ruce: porad na stejnem miste pred kamerou, vpravo dole. Se
        // sklonem pohledu se naklani jen zpola, plamen ma mirit nahoru.
        // Kde je predmet v ruce, mereno od kamery.
        static Mtx4 handPlace(const ViewerState& state)
        {
            constexpr float kScale = 0.42f;
            const Vec4 ahead = state.view.forward();
            const Vec4 right = state.view.right();
            const Vec4 up = state.view.up();
            const Vec4 position = ahead * 0.95f + right * 0.5f - up * 0.95f;
            return Mtx4::Translation(position.x, position.y, position.z)
                * Mtx4::RotationY(-state.view.yaw)
                * Mtx4::RotationX(0.5f * state.view.pitch)
                * Mtx4::RotationZ(-0.08f)
                * Mtx4::Scaling(kScale, kScale, kScale);
        }

        // bod mereny od kamery jako smer
        static Vec4 asOffset(const Vec4& point)
        {
            return Vec4(point.x, point.y, point.z, 0.0f);
        }

        void drawHand(Render::DrawList& out, const ViewerState& state) const
        {
            if (!state.torch)
            {
                return;
            }
            const Mtx4 place = handPlace(state);
            for (const Assets::MeshInstance& part : hand)
            {
                out.drawMesh(state.view.position, place, part);
            }
        }

        // Vlozene objekty. Neprusvitne patri pred svet (jeho voda je pak
        // prekryje), prusvitne az za nej.
        void drawPlaced(Render::DrawList& out, const ViewerState& state, bool blended) const
        {
            for (const PlacedObject& object : state.placed)
            {
                const Vec4 origin = object.origin();
                const Vec4 offset = origin - state.view.position.rounded();
                const float distance = std::sqrt(offset.x * offset.x + offset.y * offset.y + offset.z * offset.z);
                for (const SceneWorld::ModelPart& part : models[object.model].parts)
                {
                    const bool tooFar = part.piece.visibleTo > 0.0f && distance >= part.piece.visibleTo;
                    if (part.blends != blended || distance < part.piece.visibleFrom || tooFar)
                    {
                        continue;
                    }
                    Assets::MeshInstance piece = part.piece;
                    piece.motionPhase = part.burns ? SceneWorld::motionPhaseAt(origin) : 0.0f;
                    out.drawMesh(object.place, piece);
                }
            }
        }

        // Svetla sveta a za nimi vlozene objekty, z nichz sviti jen nektere.
        size_t lampCount(const ViewerState& state) const
        {
            return lamps.size() + state.placed.size();
        }

        std::optional<SceneWorld::Lamp> lampAt(const ViewerState& state, size_t index) const
        {
            if (index < lamps.size())
            {
                return lamps[index];
            }
            const PlacedObject& object = state.placed[index - lamps.size()];
            std::optional<SceneWorld::Lamp> lamp = object.lamp;
            if (lamp)
            {
                lamp->light.position = object.place * lamp->light.position;
            }
            return lamp;
        }

        // Vitr ve stromech; i v "bezvetri" se listi trochu hybe. wind = 0..1 z pocasi.
        VertexWind::Params windOf(const ViewerState& state, float wind) const
        {
            const float strength = state.windScale * (0.18f + 0.82f * wind);
            return VertexWind::at(state.seconds, strength);
        }

        // stiny slunce a mesice; blesk (flash) ma okraje vzdy ostre
        Render::ShadowSettings shadowsOf(const ViewerState& state, bool flash) const
        {
            const float sunSize = daylight ? Daylight::kSunSize : kSunSize;
            constexpr float kWidestMountainEdge = 20.0f;   // m, stin hory je mekky na metry
            const Render::ShadowSettings usual;
            return {
                .distance = state.shadowRange,
                .lightSize = flash ? 0.0f : sunSize * state.softness,
                .softLimit = terrain.empty() ? usual.softLimit : kWidestMountainEdge,
                .casterReach = shadowReach.value_or(usual.casterReach),
                .minCasterTexels = state.smallestCaster,
                .casterDetail = state.shadowDetail,
                .farInterval = state.shadowInterval,
            };
        }

        void castSunShadows(Render::DrawList& out, const ViewerState& state, bool flash) const
        {
            terrain.setCasterCurvature(out, state.terrain, state.view.position.rounded());
            out.castShadows(sunCasters, shadowsOf(state, flash));
        }

        void addLamp(Render::DrawList& out, const ViewerState& state, const SceneWorld::Lamp& lamp, double phase,
            float strength) const
        {
            Render::PointLight light = flicker(lamp.light, lamp.flicker, state.seconds, phase);
            light.size = kFlameSize * state.softness * state.lampSoftness;
            light.color = light.color * (strength * state.lampStrength);
            light.range *= state.lampRange;
            // ztlumene ve dne uz na stiny nestoji za to
            const bool castsShadow = state.shadows && strength * state.lampStrength > 0.3f;
            out.addPointLight(light, castsShadow ? pieces : Assets::STATIC_SET_HANDLE_INVALID);
        }

        // Pochoden v ruce a nejblizsi bodova svetla od nejblizsiho: prvni z nich vrhaji stin.
        // strength = ztlumeni ve dne, most = kolik jich pobere vykreslovani (FrameInfo::pointLights).
        void addLamps(Render::DrawList& out, const ViewerState& state, float strength, uint32_t most) const
        {
            if (state.lampStrength <= 0.0f)
            {
                return;
            }
            uint32_t remaining = most;
            if (state.torch && remaining > 0)
            {
                SceneWorld::Lamp torch = handLamp;
                torch.light.position = (state.view.position + asOffset(handPlace(state) * torch.light.position)).rounded();
                addLamp(out, state, torch, 0.7, strength);
                --remaining;
            }

            const Vec4 ahead = state.view.forward();
            std::optional<size_t> previous;
            float previousDistance = 0.0f;
            for (; remaining > 0; --remaining)
            {
                // nejblizsi z tech, ktere jeste nebyly; stejne vzdalene podle poradi
                std::optional<size_t> nearest;
                float nearestDistance = 0.0f;   // na druhou
                for (size_t i = 0; i < lampCount(state); ++i)
                {
                    const std::optional<SceneWorld::Lamp> lamp = lampAt(state, i);
                    if (!lamp)
                    {
                        continue;
                    }
                    const Vec4 offset = lamp->light.position - state.view.position.rounded();
                    const float alongView = offset.x * ahead.x + offset.y * ahead.y + offset.z * ahead.z;
                    if (alongView < -lamp->light.range * state.lampRange)
                    {
                        continue;   // cele za zady
                    }
                    const float distance = offset.x * offset.x + offset.y * offset.y + offset.z * offset.z;
                    const bool alreadyAdded = previous
                        && (distance < previousDistance || (distance == previousDistance && i <= *previous));
                    if (!alreadyAdded && (!nearest || distance < nearestDistance))
                    {
                        nearest = i;
                        nearestDistance = distance;
                    }
                }
                if (!nearest)
                {
                    return;
                }
                addLamp(out, state, *lampAt(state, *nearest), double(*nearest), strength);
                previous = nearest;
                previousDistance = nearestDistance;
            }
        }

        // Blizka rovina posunuta az k prvnimu terenu v zaberu. Hloubka ma v dalce z
        // presnost asi z * z / blizka rovina / 2^24: s 5 m je to v 50 km 30 m a priblizene
        // svahy se prolinaji, s 900 m jen 17 cm. Jen kdyz pred terenem nic jineho neni.
        float nearPlaneAtTerrain(const ViewerState& state, float aspect, float usual) const
        {
            const bool onlyTerrain = !terrain.empty() && facts.pieces == 0 && state.placed.empty() && !state.cursor.shown
                && !state.torch && state.air.rain <= 0.0f;
            if (!onlyTerrain || state.orthographic)
            {
                return usual;
            }
            const float fov = GLibpp::Math::deg2rad(state.fov);
            const float beforeSky = Geometry::nearPlaneFor(Weather::Sky::kRadius * 0.95f, fov, aspect);
            const std::optional<float> depth = terrain.emptyDepth(state.view, fov, aspect, beforeSky);
            if (!depth)
            {
                return usual;
            }
            float nearest = *depth;
            for (const Terrain::Ground& ring : surroundings)
            {
                if (!ring.empty())
                {
                    nearest = std::min(nearest, ring.emptyDepth(state.view, fov, aspect, beforeSky).value_or(0.0f));
                }
            }
            return std::max(usual, nearest);
        }

        // Blizka rovina: u steny bliz, aby nebylo videt skrz ni, jinak ViewerState::nearPlane kvuli presnosti hloubky v dalce.
        float nearPlane(const ViewerState& state, float aspect) const
        {
            if (state.orthographic || (state.ghost && !state.walking))
            {
                return state.nearPlane;
            }
            const float nearPerMeter = Geometry::nearPlaneFor(1.0f, GLibpp::Math::deg2rad(state.fov), aspect);
            const float clearance = Physics::distanceToNearest(solid, state.view.position.rounded(), state.nearPlane / nearPerMeter);
            constexpr float kClosest = 0.02f;   // m, kdyby kamera presto byla uplne u steny
            return std::max(kClosest, clearance * nearPerMeter);
        }

        void buildDrawList(Render::DrawList& out, const ViewerState& state, const Render::FrameInfo& frame) const
        {
            out.setOrigin(state.view.position.snapped(state.originStep));
            const float aspect = frame.viewport.computeAspectRatio();
            const float nearZ = nearPlaneAtTerrain(state, aspect, nearPlane(state, aspect));
            Geometry::Camera camera = state.view.camera(GLibpp::Math::deg2rad(state.fov), nearZ, state.farPlane);
            camera.orthographicHeight = state.orthographic ? state.orthographicSize : 0.0f;

            out.setCamera(camera, frame.viewport);
            out.setAnimationTime(state.seconds);
            out.setNormalMaps(state.normalMaps);
            out.setSpecular(state.specular);
            out.setParallax(state.parallax);
            out.setDisplacement(state.displacement);
            if (state.showsCollision)
            {
                drawCollision(out);
            }
            else if (!climate.kinds.empty())
            {
                drawInWeather(out, state, frame.pointLights);
            }
            else if (daylight)
            {
                drawInDaylight(out, state, frame.pointLights);
            }
            else
            {
                drawInFixedLight(out, state, frame.pointLights);
            }
            WorldCursor seenCursor = state.cursor;
            seenCursor.position.y -= dropOf(state, state.cursor.position);
            cursorLook.draw(out, seenCursor, state.view.position.rounded());
            if (state.panel.visible())
            {
                panelLook.draw(out, panelRows(state), state.panel.open, frame.viewport);
            }
        }

        InfoPanel::Rows panelRows(const ViewerState& state) const
        {
            // skutecne misto na Zemi ma vysky nad morem, vymysleny svet jen nad svou nulou
            const char* const heightUnit = daylight ? " m n. m." : " m";
            const float cameraHeight = float(state.view.position.y);
            InfoPanel::Rows rows;
            rows.add("Výška kamery").add("{:.0f}{}", cameraHeight, heightUnit);
            InfoPanel::Text& above = rows.add("Nad zemí");
            if (state.panel.aboveGround)
            {
                above.addLength(*state.panel.aboveGround);
            }
            else
            {
                above.add("–");
            }
            InfoPanel::Text& distance = rows.add(measuresToCursor(state) ? "Ke kurzoru" : "Ke středu obrazu");
            if (state.panel.distance)
            {
                distance.addLength(*state.panel.distance);
                rows.add("Výška cíle").add("{:.0f}{} ({:+.0f})", state.panel.targetHeight, heightUnit, state.panel.targetHeight - cameraHeight);
            }
            else
            {
                distance.add("–");
            }
            addDirection(rows.add("Směr a sklon"), state);
            InfoPanel::Text& lens = rows.add("Zorný úhel");
            lens.addDecimal(state.fov, 1);
            lens.add("° (");
            lens.addDecimal(std::tan(GLibpp::Math::deg2rad(Terrain::Sight::kUsualFov) * 0.5f) / std::tan(GLibpp::Math::deg2rad(state.fov) * 0.5f), 1);
            lens.add("×)");
            rows.add("Rychlost (nastavená)").add("{:.0f} ({:.0f}) km/h", state.velocity.length() * 3.6f, state.baseSpeed * 3.6f);
            rows.add("Poloha x, z").add("{:.0f}, {:.0f} m", state.view.position.x, state.view.position.z);
            if (hasDayTime())
            {
                const int minutes = int(timeOfDay(state.day) * kMinutesPerDay + 0.5) % int(kMinutesPerDay);
                InfoPanel::Text& time = rows.add(daylight ? "Čas, výška slunce" : "Čas");
                time.add("{}:{:02}", minutes / 60, minutes % 60);
                if (daylight)
                {
                    time.add(", {:.0f}°", GLibpp::Math::rad2deg(Daylight::sunPosition(*daylight, state.day).elevation));
                }
            }
            if (!climate.kinds.empty())
            {
                rows.add("Počasí").add("{}", climate.kinds[state.weather].name);
            }
            return rows;
        }

        // Azimut od severu po smeru hodin; bez skutecneho severu je jim osa -Z.
        void addDirection(InfoPanel::Text& out, const ViewerState& state) const
        {
            constexpr const char* kSides[] = { "S", "SV", "V", "JV", "J", "JZ", "Z", "SZ" };
            const double turned = state.view.yaw * kDegreesPerRadian - (daylight ? daylight->northTurn : 0.0);
            const double azimuth = turned - std::floor(turned / 360.0) * 360.0;
            const size_t side = size_t(std::floor(azimuth / 45.0 + 0.5)) % std::size(kSides);
            out.add("{} {:.0f}°, ", kSides[side], azimuth);
            out.addDecimal(state.view.pitch * kDegreesPerRadian, 1);
            out.add("°");
        }

        // Mlha je svetlejsi nez dalka: rozptyluje svetlo oblohy i slunce kolem sebe.
        static Render::LightColor hazeLight(const Weather::Lighting& light)
        {
            const Render::LightColor scattered = light.ambient * 0.5f + light.diffuse * 0.35f;
            return light.fog * 0.8f + scattered;
        }

        // Kolizni model misto sveta (set display collision). Stejne svetlo v kazdou
        // denni dobu, bez stinu a mlhy, at je videt tvar.
        void drawCollision(Render::DrawList& out) const
        {
            const Vec4 towardSun(-0.35f, 0.85f, 0.4f, 0.0f);
            out.clear(Core::Color(52, 58, 68));
            out.setLight(towardSun, 0.45f);
            out.drawStatic(solidPieces);
        }

        // svet bez pocasi
        void drawInFixedLight(Render::DrawList& out, const ViewerState& state, uint32_t mostLights) const
        {
            const Vec4 towardSun(-0.35f, 0.85f, 0.4f, 0.0f);   // vysoko, z jihozapadu
            out.clear(Core::Color(150, 180, 215));
            out.setLight(towardSun, 0.45f);
            if (state.shadows && state.shadowRange > 0.0f)
            {
                castSunShadows(out, state, false);
            }
            addLamps(out, state, 1.0f, mostLights);
            drawWorld(out, state, kCalmWind);
            drawHeat(out, state);
        }

        // Svet pod skutecnym sluncem.
        void drawInDaylight(Render::DrawList& out, const ViewerState& state, uint32_t mostLights) const
        {
            const Daylight::SunPosition sun = Daylight::sunPosition(*daylight, state.day);
            const double elevationDeg = GLibpp::Math::rad2deg(sun.elevation);
            const Core::Color skyColor = Daylight::skyColor(elevationDeg);
            out.clear(skyColor);
            Daylight::setFog(out, *daylight, state.fog, state.fogReach, skyColor, terrain.bendOf(state.terrain));
            // slunce pod obzorem sviti zespodu - zem pak dostane jen ambient (noc)
            out.setLight(Daylight::sunDirection(*daylight, sun), Daylight::ambientLight(elevationDeg));
            if (state.shadows && state.shadowRange > 0.0f && sun.elevation > 0.0)
            {
                castSunShadows(out, state, false);
            }
            // ve dne ohen proti slunci skoro nesviti
            const float sunPower = std::clamp(float(std::sin(sun.elevation)) * 4.0f, 0.0f, 1.0f);
            addLamps(out, state, 1.0f / (1.0f + 8.0f * sunPower), mostLights);
            drawWorld(out, state, kCalmWind);
            drawHeat(out, state);
        }

        // Vse, co ve svete stoji, a pochoden v ruce; wind = 0..1.
        void drawWorld(Render::DrawList& out, const ViewerState& state, float wind) const
        {
            out.setDebugTint(state.terrain.showsTextureQuality);
            terrain.draw(out, state.terrain, state.view.position.rounded(), state.displacement);
            for (size_t ring = 0; ring < surroundings.size(); ++ring)
            {
                surroundings[ring].draw(out, state.surroundings[ring], state.view.position.rounded(), state.displacement, &state.details);
            }
            details.draw(out, state.details, terrain.bendOf(state.terrain));
            out.setVertexParams<VertexWind>(windOf(state, wind));
            drawPlaced(out, state, false);
            out.drawStatic(pieces);
            drawPlaced(out, state, true);
            drawHand(out, state);
        }

        // Horky vzduch nad vsim, co se miha jako ohen; az po nem jen dest.
        void drawHeat(Render::DrawList& out, const ViewerState& state) const
        {
            if (state.heatStrength <= 0.0f)
            {
                return;
            }
            const Vec4 ahead = state.view.forward();
            for (size_t i = 0; i < lampCount(state); ++i)
            {
                const std::optional<SceneWorld::Lamp> lamp = lampAt(state, i);
                if (lamp && lamp->flicker > 0.0f)
                {
                    const float phase = SceneWorld::motionPhaseAt(lamp->light.position);
                    heat.draw(out, lamp->light.position, state.view.position.rounded(), ahead, phase, state.heatStrength);
                }
            }
            if (state.torch && handLamp.flicker > 0.0f)
            {
                heat.drawInHand(out, (state.view.position + asOffset(handPlace(state) * handLamp.light.position)).rounded(), state.view.position.rounded(), state.heatStrength);
            }
        }

        Weather::Heavens heavensAt(double day) const
        {
            if (!daylight)
            {
                return Weather::gameHeavens(timeOfDay(day));
            }
            const Daylight::Sun sun = Daylight::sunAt(*daylight, day);
            const Mtx4 stars = Daylight::starsTurn(*daylight, day);
            const Daylight::Moon moon = Daylight::moonAt(*daylight, day, stars);
            return Weather::realHeavens(sun.toward, sun.elevation, moon.toward, moon.north, stars);
        }

        void setWeatherFog(Render::DrawList& out, const ViewerState& state, const Weather::Lighting& light) const
        {
            const Core::Color color = Weather::color(light.fog);
            const float bend = terrain.bendOf(state.terrain);
            if (daylight && state.fog != Daylight::Fog::Distance)
            {
                Daylight::setFog(out, *daylight, state.fog, state.fogReach, color, bend);
            }
            else if (state.air.fogFalloff > 0.0f)
            {
                out.setHeightFog(color, light.fogDensity / state.fogReach, state.air.fogBase, state.air.fogFalloff, bend);
            }
            else
            {
                out.setFog(color, light.fogDensity / state.fogReach);
            }
        }

        void drawInWeather(Render::DrawList& out, const ViewerState& state, uint32_t mostLights) const
        {
            const Weather::Flash flash = Weather::lightning(state.seconds, state.air.thunder);
            const Weather::Heavens heavens = heavensAt(state.day);
            const Weather::Lighting light = Weather::lightingAt(state.air, heavens, flash);
            out.clear(Weather::color(light.sky));
            sky.draw(out, state.view.position.rounded(), state.fov, heavens, state.air, light, flash);
            setWeatherFog(out, state, light);

            // se stiny patri osmina slunce k okoli, at stin neni moc tmavy;
            // plne osvetlene plochy zustanou stejne
            const bool sunCastsShadows = state.shadows && state.shadowRange > 0.0f && light.toward.y > 0.0f;
            const float spread = sunCastsShadows ? 0.125f : 0.0f;
            const Render::LightColor diffuse = light.diffuse * (1.0f - spread);
            const Render::LightColor ambient = light.ambient + light.diffuse * spread;
            out.setLight(light.toward, diffuse, ambient);
            if (sunCastsShadows)
            {
                castSunShadows(out, state, flash.power > 0.0f);
            }

            // ve dne pochoden proti slunci skoro nesviti: obraz nema rozsah, v
            // kterem by se to poznalo samo (HDR, Funkce-43)
            const Render::LightColor all = light.diffuse + light.ambient;
            const float brightness = std::max({ all.r, all.g, all.b });
            // v noci sviti naplno, i kdyz ma svet jasny mesic
            const float excess = std::max(brightness - 0.25f, 0.0f) * (1.0f - light.night);
            const float lampStrength = 1.0f / (1.0f + 8.0f * excess);
            addLamps(out, state, lampStrength, mostLights);

            drawWorld(out, state, state.air.wind);
            if (state.particles)
            {
                const float wind = state.windScale * state.air.wind;
                haze.draw(out, state.view.position.rounded(), state.view.forward(), state.seconds, wind, hazeLight(light), 1.0f);
            }
            drawHeat(out, state);
            sky.drawRain(out, state.view.position.rounded(), state.seconds, state.air, light);
        }
    };

    // ---- prikazova radka ----

    struct Options
    {
        ViewerGame game;
        Host::Settings settings;
    };

    // Cely text musi byt jedno cislo.
    template <typename Number>
    bool parseNumber(const std::string& text, Number& value)
    {
        std::istringstream in(text);
        return in >> value && in.eof();
    }

    // cislo v mezich, jinak chyba s danym textem
    template <typename Number>
    Number numberBetween(const std::string& text, Number lowest, Number highest, const std::string& errorText)
    {
        Number value{};
        if (!parseNumber(text, value) || !(value >= lowest && value <= highest))
        {
            throw std::runtime_error(errorText);
        }
        return value;
    }

    // Prepinace jsou popsane na zacatku souboru.
    void parseArguments(Host::Arguments& arguments, Options& options)
    {
        ViewerGame& game = options.game;
        Host::Settings& settings = options.settings;

        while (arguments.next())
        {
            if (Host::applyHostOption(arguments, settings))
            {
                continue;
            }
            const std::string& arg = arguments.name();
            if (arg == "--data")
            {
                game.dataDir = arguments.value();
            }
            else if (arg == "--scene")
            {
                game.sceneName = arguments.value();
            }
            else if (arg == "--hour")
            {
                game.startHour = numberBetween(arguments.value(), 0.0f, 24.0f, "--hour chce cislo od 0 do 24 (treba 21.5)");
            }
            else if (arg == "--day-of-year")
            {
                game.dayOfYear = numberBetween(arguments.value(), 1, 365, "--day-of-year chce den v roce 1 az 365 (172 = 21. cervna)");
            }
            else if (arg == "--weather")
            {
                game.startWeather = arguments.value();
            }
            else if (arg == "--camera")
            {
                std::istringstream in(arguments.value());
                Vec4 position(0.0f, 0.0f, 0.0f, 1.0f);
                float yaw = 0.0f;
                char comma[3] = {};
                in >> position.x >> comma[0] >> position.y >> comma[1] >> position.z >> comma[2] >> yaw;
                const bool separated = comma[0] == ',' && comma[1] == ',' && comma[2] == ',';
                if (in.fail() || !in.eof() || !separated)
                {
                    throw std::runtime_error("--camera chce x,y,z,natoceni bez mezer (metry a stupne, treba 240,80,-60,-132)");
                }
                game.startOverride = Assets::SceneStart{ .position = position, .yaw = yaw / kDegreesPerRadian };
            }
            else if (arg == "--torch")
            {
                game.start.torch = true;
            }
            else if (arg == "--walk")
            {
                game.walkAtStart = true;
            }
            else if (arg == "--info-panel")
            {
                game.start.panel.shown = true;
            }
            else if (arg == "--world-cursor")
            {
                game.start.cursor.shown = true;
            }
            else if (arg == "--no-camera-collision")
            {
                game.start.ghost = true;
            }
            else if (arg == "--shadow-range")
            {
                game.chosenView.shadowRange = numberBetween(arguments.value(), 0.0f, kLongestShadows,
                    "--shadow-range chce dosah stinu v metrech 0 az 15000 (0 = bez stinu)");
            }
            else if (arg == "--shadow-detail")
            {
                game.start.shadowDetail = numberBetween(arguments.value(), kLeastShadowDetail, 1.0f,
                    "--shadow-detail chce 0.05 az 1 (0.5 = stin vrha silueta uz od poloviny vzdalenosti, 1 = stejne jako obraz)");
            }
            else if (arg == "--shadow-refresh-interval")
            {
                const float frames = numberBetween(arguments.value(), 1.0f, float(Render::ShadowSettings::kMaxFarInterval),
                    "--shadow-refresh-interval chce 1 az 64 (kolikaty snimek nejpozdeji prekresli nejvzdalenejsi stiny, zaokrouhli se dolu na 1, 2, 4, 8...; 1 = kazdy)");
                game.start.shadowInterval = static_cast<uint32_t>(frames);
            }
            else if (arg == "--wind")
            {
                game.start.windScale = numberBetween(arguments.value(), 0.0f, kStrongestWind,
                    "--wind chce nasobek sily vetru 0 az 5 (1 = podle pocasi, 0 = bezvetri; nejvic je boure)");
            }
            else if (arg == "--command-file")
            {
                settings.console.commandFile = arguments.value();
            }
            else if (arg == "--particles")
            {
                game.start.particles = numberBetween(arguments.value(), 0.0f, 1.0f, "--particles chce 0 nebo 1") > 0.0f;
            }
            else if (arg == "--parallax")
            {
                game.start.parallax = numberBetween(arguments.value(), 0.0f, kDeepestParallax,
                    "--parallax chce nasobek hloubky spar a nerovnosti 0 az 10 (1 = podle sceny, 0 = rovny povrch)");
            }
            else if (arg == "--displacement-strength")
            {
                game.start.displacement.scale = numberBetween(arguments.value(), 0.0f, Render::Displacement::kLargestScale,
                    "--displacement-strength chce nasobek posunuti povrchu 0 az 4 (1 = podle sceny, 0 = bez)");
            }
            else if (arg == "--displacement-range")
            {
                game.chosenView.displacementRange = numberBetween(arguments.value(), kNearestDisplacement, kFarthestDisplacement,
                    "--displacement-range chce 1 az 3000 metru od kamery");
            }
            else if (arg == "--displacement-detail")
            {
                game.chosenView.displacementDetail = numberBetween(arguments.value(), kFinestDisplacement, kCoarsestDisplacement,
                    "--displacement-detail chce nejkratsi hranu 0.02 az 10 metru");
            }
            else if (arg == "--light-range")
            {
                game.start.lampRange = numberBetween(arguments.value(), kShortestLampRange, kLongestLampRange,
                    "--light-range chce nasobek dosahu ohnu, svicek a pochodne 0.1 az 5 (1 = podle sceny)");
            }
            else if (arg == "--light-strength")
            {
                game.start.lampStrength = numberBetween(arguments.value(), 0.0f, kStrongestLamps,
                    "--light-strength chce nasobek sily ohnu, svicek a pochodne 0 az 10 (1 = podle sceny, 0 = nesviti)");
            }
            else if (arg == "--light-softness")
            {
                game.start.lampSoftness = numberBetween(arguments.value(), 0.0f, kSoftest,
                    "--light-softness chce nasobek mekkosti stinu od ohnu a pochodne 0 az 8 (1 = bezna, 0 = ostre)");
            }
            else if (arg == "--heat-haze")
            {
                game.start.heatStrength = numberBetween(arguments.value(), 0.0f, HeatHaze::kStrongest,
                    "--heat-haze chce nasobek vlneni vzduchu nad plameny 0 az 5 (0 = bez)");
            }
            else if (arg == "--shadow-min-size")
            {
                game.start.smallestCaster = numberBetween(arguments.value(), 0.0f, kLargestSmallCaster,
                    "--shadow-min-size chce polomer nejmensiho predmetu se stinem v bodech mapy 0 az 1000 (0 = stini vse)");
            }
            else if (arg == "--shadow-softness")
            {
                game.chosenView.shadowSoftness = numberBetween(arguments.value(), 0.0f, kSoftest,
                    "--shadow-softness chce nasobek 0 az 8 (1 = vychozi, 0 = ostre stiny)");
            }
            else if (arg == "--point-lights" || arg == "--shadow-casting-lights")
            {
                constexpr int kMaxLights = int(Render::PointLights::kMax);
                const std::string errorText = arg + " chce cislo 0 az " + std::to_string(kMaxLights);
                uint32_t& target = arg == "--point-lights" ? settings.render.pointLights : settings.render.pointShadowLights;
                target = uint32_t(numberBetween(arguments.value(), 0, kMaxLights, errorText));
            }
            else if (arg == "--msaa")
            {
                settings.render.samples = numberBetween<decltype(settings.render.samples)>(arguments.value(), 1, 16,
                    "--msaa chce pocet vzorku na pixel 1 az 16 (1 = bez vyhlazovani)");
            }
            else
            {
                arguments.unknown("--data, --scene, --walk, --no-camera-collision, --hour, --day-of-year, --weather, --camera, --msaa, --shadow-range, --shadow-detail, "
                                  "--shadow-refresh-interval, --wind, --parallax, --displacement-strength, --displacement-range, --displacement-detail, --light-range, --light-strength, --light-softness, --heat-haze, --shadow-min-size, --shadow-softness, --point-lights, --shadow-casting-lights, "
                                  "--particles, --torch, --world-cursor, --info-panel, --command-file");
            }
        }
    }

}

int main()
{
    return Host::runMain("Svet", [](Host::Arguments& arguments)
    {
        Options options;
        options.settings.render.pointShadowLights = 3;
        parseArguments(arguments, options);

        Host::Settings& settings = options.settings;
        const float shadowRange = options.game.chosenView.shadowRange.value_or(options.game.start.shadowRange);
        settings.render.shadowMapSize = shadowRange > 0.0f ? 4096 : 0;
        settings.width = 1280;
        settings.height = 720;
        settings.title = "Svet";
        settings.mouseLook = true;
        settings.console.enabled = true;
        settings.console.folder = "work/konzole/svet";   // historie, pohledy a zkratky
        settings.console.height = 0.42f;   // stred obrazu s kurzorem zustane videt

        Host::runWithBackend(options.game, settings);
    });
}
