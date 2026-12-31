// Svet - volny prulet pripravenym 3D svetem (backlog Funkce-18).
//
// Ctvrty klient enginu vedle dema, krychle a Tater. Cte slozku, kterou
// pripravi Examples/Svet/tools/priprav_svet.py z OBJ s materialy (scena.txt
// nacita SceneFile.h):
//   scena.txt        "bounds minx miny minz maxx maxy maxz" (metry) a radky
//                    "mesh <kus>.glmesh <textura.png | ->" (textura = zbytek
//                    radku, smi obsahovat mezery) - kusy jsou
//                    trojuhelniky jedne textury v jedne bunce mrizky, takze
//                    engine odrezava kusy mimo pohled a kresli po texturach
//   <kus>.glmesh     sit kusu s UV (osy enginu: Y nahoru, pravotocive, metry);
//                    s vlastnimi hodnotami vrcholu se hybe ve vetru (VertexWind.h)
//   volitelne radek "start x y z [yaw]" - kde kamera zacne (metry, yaw v
//                    radianech, 0 = pohled do -Z); bez nej nad stredem sveta
//   volitelne radky "alpha <textura.png>" (pred radky mesh) - material s touto
//                    texturou ma alfa test (listi, trava; Funkce-32) a tesne
//                    pred kamerou se ztraci (Material::nearFadeStart, Funkce-69)
//   radky "solid <textura>" (pred radky mesh) - kusy s touto texturou jsou
//     uzavrena telesa: jejich rub se nekresli (Funkce-51)
//   radky "bump <hloubka> <obrazek> <textura>" (pred radky mesh) - kusy s touto
//                    texturou maji nerovnosti podle obrazku vysek (bila
//                    nahore), hloubka v nasobcich jeho sirky; obrazek smi byt i
//                    sama textura. "normal <sila> <obrazek> <textura>" = hotova
//                    normalova mapa (zelena nahoru). Jmeno obrazku bez mezer.
//                    Jen OpenGL a Direct3D 12 (Material::normalMap, Funkce-54)
//   radky "gloss <0..1> <ostrost> <textura>" (pred radky mesh) - povrch se
//                    leskne (Material::specular a shininess, Funkce-55): voda
//                    0.02 300, mokry kamen 0.05 40. Jen OpenGL a Direct3D 12
//   radky "shadow <0..1> <textura>" (pred radky mesh) - kolik svetla kus s touto
//                    texturou zastavi, kdyz vrha stin (listi; Funkce-50)
//   radky "range <metry> <textura>" (pred radky mesh) - dosah zobrazeni
//                    kusu s touto texturou (Material::maxDistance; trava)
//   radky "meshblend <kus>.glmesh <textura>" - kus s pruhlednym michanim
//                    (vrstvy terenu; Funkce-34); vsechny kusy kresli shader
//                    TexturedLitColored (barvy vrcholu z .glmesh, kdyz je ma)
//   radky "model <jmeno>" a za nim "part <od> <do> <kus>.glmesh <textura>" -
//                    model z vice dilu; dil se kresli jen ve vzdalenosti
//                    od..do metru (do 0 = bez omezeni). Navazujici rozsahy
//                    jsou urovne detailu (LOD, Funkce-36): strom zblizka cely,
//                    z dalky dva obdelniky. Radek "shadowdetail <0..1>" pred dily
//                    = kolikrat driv nez v obraze se stridaji ve stinu. "partblend" = dil s michanim (pavuciny)
//   radky "place <jmeno> <12 cisel>" - umisteni modelu, matice 3x4 po radcich
//   radky "ripple <meritko> <u> <v> <textura>" (pred radky mesh) - mapa z radku
//                    bump nebo normal se precte jeste jednou, meritko-krat hustsi
//                    a s vlastnim posunem za sekundu: vlny se prelevaji (Funkce-71)
//   radky "refract <m> <textura>" (pred radky mesh) - kusy meshblend s touto
//                    texturou lamou podle normalove mapy obraz za sebou (voda;
//                    Material::distortion, Funkce-70); jen OpenGL a Direct3D 12
//   radky "scroll <u> <v> <textura>" (pred radky mesh) - textura tece: posun v
//                    opakovanich za sekundu (voda, lava; Material::motion)
//   radky "frames <sloupcu> <radku> <za sekundu> <textura>" (pred radky mesh) -
//                    textura je mrizka stridajicich se obrazku (ohen)
//   radky "light x y z r g b <dosah> [mihotani 0..1]" - bodove svetlo se stiny
//                    (pochoden; jen OpenGL a Direct3D 12): poloha a dosah v
//                    metrech, barva smi byt i pres 1. Kresli se nejblizsich
//                    --svetel, prvnich --stinicich z nich vrha stin
//   radek "hand <model> <vyska> r g b <dosah> [mihotani]" - pochoden do ruky
//                    (klavesa L): model (radky model) a svetlo ve vysce nad
//                    jeho pocatkem, barva a dosah jako u light
//   radky "unlit <textura>" (pred radky mesh) - textura sviti sama, bez svetla
//                    a stinu (ohen, lava)
// Slozka se zada --data <slozka>, jinak kDefaultData; relativni cesta se
// hleda vuci pracovni slozce a slozce nad ni, pak vuci slozce exe a jejim nadrazenym (koren
// repa). V gitu je jen maly ukazkovy svet data/ukazkovy_svet (vypocital ho
// tools/ukazkovy_svet.py), jina data ne.
//
// Ovladani (jako Tatry):
//   kliknuti do okna   zamkne kurzor - mys pak otaci pohledem
//   ESC                pusti kurzor; dalsi ESC ukonci program
//   W / S              dopredu / dozadu ve smeru pohledu
//   A / D              do stran
//   E nebo mezernik    nahoru, Q dolu
//   Shift / Ctrl       rychle (x4) / pomalu (x0,25)
//   F                  chuze po zemi a zpatky let; pri chuzi se narazi do sten,
//                      vyjde schod 0,4 m a svah 45 stupnu, Shift = beh, Ctrl =
//                      pomalu, E a Q nic. Projde se listim, travou a vodou
//                      (SolidWorld.h). Od zacatku s prepinacem --chuze
//   G                  pri letu prochazi kamera vsim, nebo znovu narazi do sten
//                      a terenu (vychozi); od zacatku s prepinacem --bez-narazu
//   C                  zastavi / pusti cas: vodu, ohen, dest, blesky i denni
//                      dobu; kamera, + / -, T a P funguji dal
//   L                  pochoden v ruce, znovu ji zhasne; od zacatku s prepinacem
//                      --pochoden (jen svet s radkem hand)
//   K                  mekkost okraju stinu podle vzdalenosti prekazky (PCSS):
//                      ostre, 0,5, 1 (vychozi), 2, 4; zacatek urci --mekkost
//   N                  normalove mapy vypne a zapne (radky bump, normal)
//   O                  odlesky vypne a zapne (radky gloss)
//   klavesa pod Esc    konzole pres horni pulku obrazu (engine, Funkce-77);
//                      "show help" vypise prikazy, treba "set hour 22", "set
//                      weather Slunecno", "set walk on", "show camera"
//   kurzor ve svete    zapne "set cursor on" nebo prepinac --kurzor; lezi na
//                      povrchu uprostred obrazu. Sipky a PageUp / PageDown s
//                      nim pohnou a zustane na miste, s drzenym R ho otaceji,
//                      Shift rychle, Ctrl jemne; Enter ho pusti za pohledem,
//                      nebo zastavi. Na numerickem bloku 8 2 4 6 posun, 9 3
//                      vyska, 7 1 otaceni, 5 jako Enter. "add object <model>" na nej vlozi model ze
//                      scena.txt, "remove object" ho odebere. Vlozene objekty
//                      nevrhaji stin, neda se do nich narazit a neukladaji se
//   F8                 vpravo zive hloubka a mapa stinu, znovu vypne (engine);
//                      od zacatku s prepinacem --pohledy
//   F9                 ulozi obraz, hloubku a mapu stinu do work/screens (engine)
//   kolecko mysi       zakladni rychlost (x1,25 za zarazku); bez pocasi.txt
//                      i + a - (x2 za sekundu drzeni)
// Jen se souborem pocasi.txt (Weather.h):
//   + / -              cas dopredu / zpet (stisk 10 minut, drzeni 1,5 h za
//                      sekundu); jinak den plyne sam, 24 h za 24 minut
//   T                  dalsi cast dne: rano, poledne, vecer, pulnoc
//   P                  dalsi pocasi, prejde plynule; zony (bazina, jeskyne)
//                      maji svuj vzduch a mlhu vzdy
// Prepinace --hodina <0..24> a --pocasi <jmeno> urci zacatek, --start
// <x,y,z,natoceni> misto kamery (jinak radek start), --msaa <vzorku>
// vyhlazeni hran (vychozi 4, 1 = bez), --stiny <metru> dosah stinu slunce a
// mesice (vychozi 100, 0 = bez), --detail-stinu <0.05..1> od jake casti
// vzdalenosti vrha stin hrubsi uroven modelu a trava zadny (vychozi 0.5, 1 =
// jako v obraze), --obnova-stinu <1..64> kolikaty snimek nejpozdeji prekresli
// nejvzdalenejsi stiny (vychozi 8, 1 = kazdy), --drobne-stiny <bodu mapy> polomer nejmensiho predmetu,
// ktery vrha stin, --mekkost <nasobek> sirka jejich okraju
// (vychozi 1, 0 = ostre), --svetel <n> kolik nejblizsich bodovych svetel
// se kresli (vychozi 8, 0 = zadne), --stinicich <n> kolik z nich vrha stin
// (vychozi 3); vsechno jen OpenGL a Direct3D 12.
//
// --prikazy <soubor> cte ze souboru prikazy konzole, i ty, ktere do nej za behu pribudou;
// odpovedi pise do <soubor>.answers.
// Skoro kazdy prepinac jde za behu zmenit v konzoli: "show settings" vypise vsechna nastaveni,
// "show keys" klavesy.
//
// --castice 0 vypne mistni mlhu, prach, trist vodopadu a kour (castice.txt).
//
// --vlneni <nasobek> meni silu vlneni horkeho vzduchu nad plameny (HeatHaze.h; vychozi 1, 0 =
// bez); jen OpenGL a Direct3D 12.
//
// --vitr <nasobek> meni silu vetru ve stromech, kerich a trave (vychozi 1 = podle pocasi, 0 =
// bez; vic nez boure s nasobkem 1 to neni), na vsech backendech.
//
// Slozka s pocasi.txt ma denni dobu, pocasi, oblohu, mlhu, dest a blesky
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
//   - alfa test v materialu (Material::alphaTest, Funkce-32) pro textury
//     z radku "alpha" - listi, trava
//   - chuze: hledani pevnych trojuhelniku a pohyb postavy (Physics::CollisionWorld,
//     moveCharacter, Funkce-62) a kamera, ktera neprojde stenou (moveSphere,
//     sweepSphere, distanceToNearest, Geometry::nearPlaneFor, Funkce-67); svet vybira, co je pevne, a rozmery postavy
//   - konzole (Settings::console, registerCommands, Funkce-77): svet dodava
//     jen prikazy
//   - rostouci stav (SlerpInto, drawListCapacity podle stavu, Engine-18):
//     vlozenych objektu muze byt kolik chce
//   - prepinace hostitele --backend a --present (Host::applyHostOption)
//   - odrezani kusu mimo pohled: dela engine podle obalky meshe (Funkce-16)
//   - argumenty v UTF-8 (Platform::commandLineArgumentsUtf8) a cesty v UTF-8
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

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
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

#include "HostBackends.h"

#include "DrawCommand.h"
#include "DrawListSource.h"
#include "GameLogic.h"
#include "ResourceManager.h"
#include "AssetLoader.h"
#include "Camera.h"
#include "Mathematics.h"
#include "Mtx4.h"
#include "Vec4.h"
#include "Keymap.h"
#include "InputState.h"
#include "Log.h"
#include "CommandLineWin32.h"
#include "FatalErrorWin32.h"
#include "Utf8Path.h"

#include "Character.h"
#include "CollisionWorld.h"
#include "SphereMotion.h"

#include "HeatHaze.h"
#include "Particles.h"
#include "SceneFile.h"
#include "SolidWorld.h"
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
    namespace Platform = GLibpp::Platform;
    namespace Render = GLibpp::Render;

    using Weather::operator*;
    using Weather::operator+;

    // obecna vychozi slozka (vyrobi ji tools/priprav_svet.py); jina data --data
    const char* const kDefaultData = "data/svet";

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

        Vec4 origin() const
        {
            return Vec4(place.at(0, 3), place.at(1, 3), place.at(2, 3), 1.0f);
        }
    };

    struct ViewerState
    {
        Vec4 position{ 0.0f, 0.0f, 0.0f, 1.0f };
        Vec4 velocity{ 0.0f, 0.0f, 0.0f, 0.0f };  // m/s, vyhlazena
        float yaw = 0.0f;         // 0 = pohled do -Z, kladny doprava
        float pitch = -0.35f;     // kladny nahoru
        float baseSpeed = 12.0f;  // m/s, jen pri letu
        bool walking = false;     // klavesa F: chodi po zemi, jinak leti
        bool ghost = false;       // klavesa G: pri letu prochazi vsim
        Physics::CharacterState body;   // plati pri chuzi, kamera je v jejich ocich
        float eyeLag = 0.0f;      // o kolik je kamera pod ocima, nez po schodu plynule dojede
        double seconds = 0.0;     // cas behu: tekouci voda, ohen
        bool timePaused = false;  // klavesa C: seconds a day stoji
        bool torch = false;       // klavesa L: pochoden v ruce
        bool normalMaps = true;   // klavesa N: nerovnosti povrchu
        bool specular = true;     // klavesa O: odlesky
        float fov = 70.0f;        // stupne, svisly zorny uhel
        float nearPlane = 0.25f;  // m, nejvetsi; u sten bliz, viz ViewerGame::nearPlane
        float farPlane = 4000.0f; // m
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
        float heatStrength = 1.0f;      // vlneni vzduchu nad plameny, 0 = bez
        double day = 0.4;         // cas sveta ve dnech, zlomek = denni doba (0 pulnoc)
        double daySkip = 0.0;     // kolik dne jeste rychle pretocit (klavesa T)
        size_t weather = 0;       // cilove pocasi, index do ViewerGame::climate
        Weather::Air air;         // vzduch, ktery k nemu plynule prechazi

        WorldCursor cursor;
        std::vector<PlacedObject> placed;   // stoji, proto se neinterpoluji

        // out uz je kopii b
        friend void SlerpInto(ViewerState& out, const ViewerState& a, const ViewerState& b, float t)
        {
            out.position = Lerp(a.position, b.position, t);
            // uhly se meni po malych krocich a yaw se nezalamuje (zadny skok o 2 pi)
            out.yaw = a.yaw + (b.yaw - a.yaw) * t;
            out.pitch = a.pitch + (b.pitch - a.pitch) * t;
            out.seconds = a.seconds + (b.seconds - a.seconds) * t;
            out.day = a.day + (b.day - a.day) * t;
            out.air = Weather::mix(a.air, b.air, t);
            out.cursor = Lerp(a.cursor, b.cursor, t);
        }
    };

    constexpr float kMaxPitch = 1.55f;     // rad, kousek pred kolmym pohledem
    constexpr float kCalmWind = 0.2f;      // vitr ve svete bez pocasi
    constexpr float kSunSize = 0.03f;      // ShadowSettings::lightSize; trikrat vic nez skutecne slunce, at je to videt
    constexpr float kSoftnessSteps[] = { 0.0f, 0.5f, 1.0f, 2.0f, 4.0f };
    constexpr float kFlameSize = 0.25f;    // prumer plamene v metrech
    constexpr double kHoursPerDay = 24.0;
    constexpr double kMinutesPerDay = 24.0 * 60.0;
    const Vec4 kUp(0.0f, 1.0f, 0.0f, 0.0f);

    Vec4 forwardOf(float yaw, float pitch)
    {
        const float horizontal = std::cos(pitch);
        return Vec4(std::sin(yaw) * horizontal, std::sin(pitch), -std::cos(yaw) * horizontal, 0.0f);
    }

    Vec4 rightOf(float yaw)
    {
        return Vec4(std::cos(yaw), 0.0f, std::sin(yaw), 0.0f);
    }

    // cas dne v <0, 1); tesne pred pulnoci se zaokrouhli na 1, to uz je pulnoc
    float timeOfDay(double day)
    {
        const float dayTime = static_cast<float>(day - std::floor(day));
        return dayTime < 1.0f ? dayTime : 0.0f;
    }

    // meze stejne pro prepinace i prikazy konzole
    constexpr float kSoftest = 8.0f;
    constexpr float kLongestShadows = 2000.0f;   // m
    constexpr float kLeastShadowDetail = 0.05f;
    constexpr float kLargestSmallCaster = 1000.0f;
    constexpr float kStrongestWind = 5.0f;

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
        ViewerState start;               // prepinace, ktere jdou za behu menit konzoli
        float startHour = 9.5f;          // --hodina
        std::string startWeather;        // --pocasi: jmeno z pocasi.txt; prazdne = prvni
        std::optional<SceneFile::Start> startOverride;   // --start: misto radku start
        bool walkAtStart = false;        // --chuze

        // nastavi setup, pak se nemeni (cte je i render vlakno)
        Assets::StaticSetHandle pieces = Assets::STATIC_SET_HANDLE_INVALID;   // zapecene kusy sveta
        Physics::CollisionWorld solid;            // do ceho se pri chuzi narazi
        float lowestGround = 0.0f;                // spodek sveta, hloubeji uz zem neni
        std::vector<SceneFile::Lamp> lamps;
        SceneFile::Lamp handLamp;                 // poloha = nad pocatkem modelu pochodne
        std::vector<Assets::MeshInstance> hand;   // model pochodne; prazdny = svet ji nema
        std::vector<SceneFile::Model> models;     // co jde vlozit prikazem add object
        std::optional<size_t> lampModel;          // ktery z nich sviti jako pochoden v ruce
        WorldCursorLook cursorLook;
        Weather::Climate climate;                 // prazdne = svet bez pocasi
        Weather::Sky sky;
        HeatHaze heat;                            // vlneni vzduchu nad plameny
        Particles::System haze;                   // mistni mlha, prach, trist; prazdna = svet ji nema

        static constexpr size_t kHandParts = 8;
        static constexpr float kMinSpeed = 1.0f;             // m/s
        static constexpr float kMaxSpeed = 500.0f;
        static constexpr double kDaySeconds = 24.0 * 60.0;   // jak dlouho trva den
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
            return 16 + Weather::Sky::kCommands + Particles::System::kCommands + Render::PointLights::kMax + 1 + kHandParts + heatColumns
                + placedParts + WorldCursorLook::kCommands;
        }

        void setup(Host::SetupContext& context, ViewerState& initial)
        {
            try
            {
                context.assets.setRoot(dataDir, "scena.txt");
            }
            catch (const std::runtime_error& error)
            {
                throw std::runtime_error(std::string("Svet: ") + error.what()
                    + "\n(data pripravi Examples/Svet/tools/priprav_svet.py; slozka se zada --data)");
            }
            const std::string scenePath = context.assets.path("scena.txt");
            SceneFile::World world = SceneFile::Reader(context.assets, context.resources, kHandParts).read(scenePath);
            if (start.torch && world.hand.empty())
            {
                throw std::runtime_error("Svet: --pochoden potrebuje ve scena.txt radek hand");
            }
            solid = Physics::CollisionWorld(SolidWorld::trianglesOf(context.resources, world.pieces));
            lowestGround = world.boundsMin.y;
            Core::Log::info("Svet: %zu pevnych trojuhelniku pro chuzi (F)", solid.triangleCount());
            pieces = context.resources.staticSetRegister(world.pieces);
            lamps = std::move(world.lamps);
            handLamp = world.handLamp;
            hand = std::move(world.hand);
            models = std::move(world.models);
            lampModel = world.handModel;
            cursorLook.setup(context.resources);
            heat.setup(context.resources);

            initial = start;
            if (startOverride)
            {
                world.start = startOverride;
            }
            placeCamera(initial, world);
            if (walkAtStart)
            {
                startWalking(initial);
            }
            setupWeather(context, initial, scenePath);
        }

        static void placeCamera(ViewerState& initial, const SceneFile::World& world)
        {
            if (world.start)
            {
                initial.position = world.start->position;
                initial.yaw = world.start->yaw;
                initial.pitch = -0.1f;
                return;
            }
            // start nad stredem sveta (vyska pevne - obalku muze zkreslit
            // objekt daleko pod svetem), pohled sikmo dolu
            const float middleX = (world.boundsMin.x + world.boundsMax.x) * 0.5f;
            const float middleZ = (world.boundsMin.z + world.boundsMax.z) * 0.5f;
            initial.position = Vec4(middleX, kStartHeight, middleZ, 1.0f);
        }

        // Pocasi je v souboru pocasi.txt vedle scena.txt; bez nej ma svet pevne svetlo.
        void setupWeather(Host::SetupContext& context, ViewerState& initial, const std::string& scenePath)
        {
            std::filesystem::path weatherPath = Core::pathFromUtf8(scenePath);
            weatherPath.replace_filename("pocasi.txt");
            climate = Weather::load(Core::pathToUtf8(weatherPath));
            if (climate.kinds.empty())
            {
                if (!startWeather.empty())
                {
                    throw std::runtime_error("Svet: --pocasi potrebuje soubor pocasi.txt ve slozce sveta");
                }
                return;
            }
            sky.setup(context.assets, context.resources);
            if (start.particles)
            {
                haze.setup(weatherPath.replace_filename("castice.txt"), context.assets, context.resources);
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
            initial.day = startHour / kHoursPerDay;
            initial.air = climate.at(initial.weather, timeOfDay(initial.day), initial.position);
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
                state.day += step.dt / kDaySeconds;
            }
            lookAround(state, mouse);
            state.baseSpeed = std::clamp(state.baseSpeed * std::pow(1.25f, mouse.wheel()), kMinSpeed, kMaxSpeed);
            if (climate.kinds.empty())
            {
                // bez pocasi klavesy + a - nemeni cas, ale rychlost
                const float faster = keys.isDown(Input::KeyMap::KEY_PLUS) ? 1.0f : 0.0f;
                const float slower = keys.isDown(Input::KeyMap::KEY_MINUS) ? 1.0f : 0.0f;
                const float factor = std::exp2((faster - slower) * step.dt);
                state.baseSpeed = std::clamp(state.baseSpeed * factor, kMinSpeed, kMaxSpeed);
            }
            else
            {
                updateDayTime(state, keys, step.dt);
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
            state.cursor.update(keys, solid, state.position, forwardOf(state.yaw, state.pitch), rightOf(state.yaw), step.dt);
        }

        // Nastaveni pro konzoli; menene hodnoty jsou v ViewerState jako u klaves.
        // Vypnute stiny si mekkost pamatuji: "on" ji vrati.
        static bool setShadows(ViewerState& state, const Host::CommandArguments& arguments)
        {
            if (arguments.count() != 1)
            {
                return false;
            }
            float softness = state.softness;
            if (arguments.number(0, softness))
            {
                if (softness < 0.0f || softness > kSoftest)
                {
                    return false;
                }
                state.softness = softness;
                state.shadows = true;
                return true;
            }
            return arguments.flag(0, state.shadows);
        }

        void registerCommands(Host::CommandTable<ViewerState>& commands) const
        {
            using Arguments = Host::CommandArguments;
            commands.addSetting({
                .name = "camera",
                .parameters = "x y z [natočení] [sklon]",
                .description = "poloha kamery v metrech, úhly v radiánech; vezme i zápis přepínače --start s čárkami",
            },
                [](ViewerState& state)
                {
                    return std::format("{} {:.3f} {:.3f}", written(state.position), state.yaw, state.pitch);
                },
                [this](ViewerState& state, const Arguments& arguments) { return moveCamera(state, arguments); });
            describeKeys(commands);
            registerLensCommands(commands);
            commands.addSetting({
                .name = "walk",
                .parameters = "on | off",
                .description = "chůze po zemi, jinak let",
                .choices = { "on", "off", "toggle" },
            },
                [](ViewerState& state) { return std::string(state.walking ? "on" : "off"); },
                [this](ViewerState& state, const Arguments& arguments) { return setWalking(state, arguments); });
            commands.addVariable("speed", "rychlost letu v m/s",
                [](ViewerState& state) -> float& { return state.baseSpeed; }, kMinSpeed, kMaxSpeed);
            commands.addVariable("ghost", "kamera při letu prochází vším",
                [](ViewerState& state) -> bool& { return state.ghost; });
            commands.addVariable("pause", "čas stojí: voda, oheň, déšť i denní doba",
                [](ViewerState& state) -> bool& { return state.timePaused; });
            commands.addSetting({
                .name = "shadows",
                .parameters = "on | off | měkkost 0 až 8",
                .description = "stíny a měkkost jejich okrajů: 0 = ostré, 1 = běžné; on vrátí poslední měkkost",
                .choices = { "off", "on", "0", "0.5", "1", "2", "4" },
            },
                [](ViewerState& state) { return state.shadows ? std::format("{:g}", state.softness) : std::string("off"); },
                [](ViewerState& state, const Arguments& arguments) { return setShadows(state, arguments); },
                [](ViewerState& state)
                {
                    const bool withoutSun = state.shadows && state.shadowRange <= 0.0f;
                    return std::string(withoutSun ? "slunce a měsíc teď stín nevrhají, shadows range je 0" : "");
                });
            commands.addVariable("shadows range",
                "dosah stínů slunce a měsíce v metrech, 0 = bez nich; po startu se --stiny 0 zapni i set shadowmap 4096",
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
            commands.addVariable("heat", "vlnění horkého vzduchu nad plameny, 1 = běžné, 0 = bez",
                [](ViewerState& state) -> float& { return state.heatStrength; }, 0.0, HeatHaze::kStrongest);
            commands.addVariable("normalmaps", "nerovnosti povrchu z normálových map",
                [](ViewerState& state) -> bool& { return state.normalMaps; });
            commands.addVariable("specular", "odlesky na lesklých površích",
                [](ViewerState& state) -> bool& { return state.specular; });
            if (!hand.empty())
            {
                commands.addVariable("torch", "pochodeň v ruce",
                    [](ViewerState& state) -> bool& { return state.torch; });
            }
            if (!climate.kinds.empty())
            {
                if (start.particles)
                {
                    commands.addVariable("particles", "místní mlha, prach, tříšť vodopádů a kouř",
                        [](ViewerState& state) -> bool& { return state.particles; });
                }
                commands.addSetting({
                    .name = "hour",
                    .parameters = "číslo 0 až 24 | next",
                    .description = "denní doba; next přetočí na další část dne jako klávesa T",
                    .choices = { "next" },
                },
                    [](ViewerState& state) { return std::format("{:.2f}", timeOfDay(state.day) * kHoursPerDay); },
                    [](ViewerState& state, const Arguments& arguments) { return setHour(state, arguments); });
                Host::CommandInfo weather{ .name = "weather", .parameters = "jméno", .description = "počasí, přejde plynule" };
                for (size_t i = 0; i < climate.selectable(); ++i)
                {
                    weather.choices.push_back(climate.kinds[i].name);
                }
                commands.addSetting(std::move(weather),
                    [this](ViewerState& state) { return climate.kinds[state.weather].name; },
                    [this](ViewerState& state, const Arguments& arguments) { return setWeather(state, arguments); });
            }
            registerObjectCommands(commands);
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
            if (!climate.kinds.empty())
            {
                commands.describeKey("+ -", "čas dopředu a zpět");
                commands.describeKey("T", "další část dne");
                commands.describeKey("P", "další počasí");
            }
            else
            {
                commands.describeKey("+ -", "rychlost letu");
            }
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
                [](ViewerState& state) -> float& { return state.fov; }, 1.0, 150.0);
            commands.addVariable("camera near", "blízká ořezová rovina v metrech; u stěn se sama přiblíží",
                [](ViewerState& state) -> float& { return state.nearPlane; }, 0.02, 9.0);
            commands.addVariable("camera far", "vzdálená ořezová rovina v metrech; menší ořízne i oblohu",
                [](ViewerState& state) -> float& { return state.farPlane; }, 10.0, 50000.0);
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
                .name = "cursor",
                .parameters = "on | off",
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
                .name = "cursor position",
                .parameters = "x y z",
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
                .name = "cursor rotation",
                .parameters = "svislá-osa předklon náklon",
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

            commands.add({ .name = "show objects", .description = "vložené objekty a kde stojí" },
                [this](ViewerState& state, const Arguments&, Output& out) { listObjects(state, out); });
            if (models.empty())
            {
                return;
            }
            Host::CommandInfo addObject{
                .name = "add object",
                .parameters = "model",
                .description = "vloží model na místo a s natočením kurzoru",
            };
            for (const SceneFile::Model& model : models)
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
                out.fail("nejdřív zapni kurzor: set cursor on");
                return;
            }
            const auto wanted = [&](const SceneFile::Model& model) { return model.name == arguments.text(0); };
            const auto model = std::find_if(models.begin(), models.end(), wanted);
            if (arguments.count() != 1 || model == models.end())
            {
                out.fail("čekám jméno modelu, nabídka se ukáže při psaní");
                return;
            }
            state.cursor.aim(solid, state.position, forwardOf(state.yaw, state.pitch));   // kurzor zapnuty v temze kroku
            state.placed.push_back({ .model = size_t(model - models.begin()), .place = state.cursor.place() });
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

        bool moveCamera(ViewerState& state, const Host::CommandArguments& given) const
        {
            Host::CommandArguments arguments = given;
            if (given.count() == 1)
            {
                // "240,80,-60,-2.3" jako u prepinace --start
                std::string spaced(given.text(0));
                std::replace(spaced.begin(), spaced.end(), ',', ' ');
                arguments = Host::CommandArguments(Host::splitCommandLine(spaced));
            }
            Vec4 position = state.position;
            float yaw = state.yaw;
            const bool placed = arguments.number(0, position.x) && arguments.number(1, position.y) && arguments.number(2, position.z);
            const bool turned = arguments.count() < 4 || arguments.number(3, yaw);
            float pitch = state.pitch;
            const bool tilted = arguments.count() < 5 || arguments.number(4, pitch);
            if (!placed || !turned || !tilted || arguments.count() > 5)
            {
                return false;
            }
            state.position = position;
            state.yaw = yaw;
            state.pitch = std::clamp(pitch, -kMaxPitch, kMaxPitch);
            state.velocity = Vec4(0.0f, 0.0f, 0.0f, 0.0f);
            if (state.walking)
            {
                startWalking(state);
            }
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
            state.walking = walking;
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
            if (keys.wasPressed(Input::KeyMap::KEY_L) && !hand.empty())
            {
                state.torch = !state.torch;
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
            if (keys.wasPressed(Input::KeyMap::KEY_K))
            {
                // ostre, pak cim dal mekci, a znovu
                const float* const end = std::end(kSoftnessSteps);
                const float* const next = std::upper_bound(std::begin(kSoftnessSteps), end, state.softness);
                state.softness = next == end ? kSoftnessSteps[0] : *next;
                Core::Log::info("Svet: mekkost stinu %.3g", state.softness);
            }
        }

        static void lookAround(ViewerState& state, const Input::Mouse& mouse)
        {
            constexpr float kRadiansPerCount = 0.0022f;
            if (!mouse.isLocked())
            {
                return;
            }
            state.yaw += static_cast<float>(mouse.motionX()) * kRadiansPerCount;
            state.pitch -= static_cast<float>(mouse.motionY()) * kRadiansPerCount;
            state.pitch = std::clamp(state.pitch, -kMaxPitch, kMaxPitch);
        }

        // kam klavesy posilaji kameru, pitch = sklon smeru dopredu; delka nic neznamena, 0 = stat
        static Vec4 wantedDirection(const ViewerState& state, const Input::Keyboard& keys, float pitch)
        {
            const Vec4 forward = forwardOf(state.yaw, pitch);
            const Vec4 right = rightOf(state.yaw);
            Vec4 direction(0.0f, 0.0f, 0.0f, 0.0f);
            if (keys.isDown(Input::KeyMap::KEY_W))
            {
                direction = direction + forward;
            }
            if (keys.isDown(Input::KeyMap::KEY_S))
            {
                direction = direction - forward;
            }
            if (keys.isDown(Input::KeyMap::KEY_D))
            {
                direction = direction + right;
            }
            if (keys.isDown(Input::KeyMap::KEY_A))
            {
                direction = direction - right;
            }
            if (keys.isDown(Input::KeyMap::KEY_E) || keys.isDown(Input::KeyMap::KEY_SPACE))
            {
                direction = direction + kUp;
            }
            if (keys.isDown(Input::KeyMap::KEY_Q))
            {
                direction = direction - kUp;
            }
            return direction;
        }

        // Oci jsou tam, kde byla kamera; kdyz je bliz u zeme, postavi se na ni. Z vysky spadne.
        void startWalking(ViewerState& state) const
        {
            const Vec4 down = kUp * -(kEyeHeight - kHeadRadius);
            const std::optional<Physics::SweepHit> hit = Physics::sweepSphere(solid, kHeadRadius, state.position, down);
            const Vec4 lowest = state.position + down * (hit ? hit->fraction : 1.0f);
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
            Vec4 direction = wantedDirection(state, keys, 0.0f);
            direction.y = 0.0f;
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
            state.position = eyesOf(state);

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

            accelerate(state, wantedDirection(state, keys, state.pitch), speed, dt);
            const Vec4 displacement = state.velocity * dt;
            state.position = state.ghost
                ? state.position + displacement
                : Physics::moveSphere(solid, kFlightRadius, state.position, displacement);
            state.position.w = 1.0f;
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

        void updateWeather(ViewerState& state, const Input::Keyboard& keys, float dt) const
        {
            if (keys.wasPressed(Input::KeyMap::KEY_P))
            {
                state.weather = (state.weather + 1) % climate.selectable();
                Core::Log::info("Svet: pocasi %s", climate.kinds[state.weather].name.c_str());
            }
            const Weather::Air target = climate.at(state.weather, timeOfDay(state.day), state.position);
            const float approach = 1.0f - std::exp(-dt / kWeatherTau);
            state.air = Weather::mix(state.air, target, approach);
        }

        // ---- kresleni ----

        // Pochoden v ruce: porad na stejnem miste pred kamerou, vpravo dole. Se
        // sklonem pohledu se naklani jen zpola, plamen ma mirit nahoru.
        static Mtx4 handPlace(const ViewerState& state)
        {
            constexpr float kRightAngle = 1.5707963f;
            constexpr float kScale = 0.42f;
            const Vec4 ahead = forwardOf(state.yaw, state.pitch);
            const Vec4 right = rightOf(state.yaw);
            const Vec4 up = forwardOf(state.yaw, state.pitch + kRightAngle);
            const Vec4 position = state.position + ahead * 0.95f + right * 0.5f - up * 0.95f;
            return Mtx4::Translation(position.x, position.y, position.z)
                * Mtx4::RotationY(-state.yaw)
                * Mtx4::RotationX(0.5f * state.pitch)
                * Mtx4::RotationZ(-0.08f)
                * Mtx4::Scaling(kScale, kScale, kScale);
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
                out.drawMesh(place, part);
            }
        }

        // Vlozene objekty. Neprusvitne patri pred svet (jeho voda je pak
        // prekryje), prusvitne az za nej.
        void drawPlaced(Render::DrawList& out, const ViewerState& state, bool blended) const
        {
            for (const PlacedObject& object : state.placed)
            {
                const Vec4 origin = object.origin();
                const Vec4 offset = origin - state.position;
                const float distance = std::sqrt(offset.x * offset.x + offset.y * offset.y + offset.z * offset.z);
                for (const SceneFile::ModelPart& part : models[object.model].parts)
                {
                    const bool tooFar = part.piece.visibleTo > 0.0f && distance >= part.piece.visibleTo;
                    if (part.blends != blended || distance < part.piece.visibleFrom || tooFar)
                    {
                        continue;
                    }
                    Assets::MeshInstance piece = part.piece;
                    piece.motionPhase = part.burns ? SceneFile::motionPhaseAt(origin) : 0.0f;
                    out.drawMesh(object.place, piece);
                }
            }
        }

        // Svetla sveta a za nimi vlozene objekty, z nichz sviti jen pochodne.
        size_t lampCount(const ViewerState& state) const
        {
            return lamps.size() + state.placed.size();
        }

        std::optional<SceneFile::Lamp> lampAt(const ViewerState& state, size_t index) const
        {
            if (index < lamps.size())
            {
                return lamps[index];
            }
            const PlacedObject& object = state.placed[index - lamps.size()];
            if (!lampModel || object.model != *lampModel)
            {
                return std::nullopt;
            }
            SceneFile::Lamp lamp = handLamp;
            lamp.light.position = object.place * handLamp.light.position;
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
            return {
                .distance = state.shadowRange,
                .lightSize = flash ? 0.0f : kSunSize * state.softness,
                .minCasterTexels = state.smallestCaster,
                .casterDetail = state.shadowDetail,
                .farInterval = state.shadowInterval,
            };
        }

        void addLamp(Render::DrawList& out, const ViewerState& state, const SceneFile::Lamp& lamp, double phase,
            float strength) const
        {
            Render::PointLight light = flicker(lamp.light, lamp.flicker, state.seconds, phase);
            light.size = kFlameSize * state.softness;
            light.color = light.color * strength;
            // ztlumene ve dne uz na stiny nestoji za to
            const bool castsShadow = state.shadows && strength > 0.3f;
            out.addPointLight(light, castsShadow ? pieces : Assets::STATIC_SET_HANDLE_INVALID);
        }

        // Pochoden v ruce a nejblizsi bodova svetla od nejblizsiho: prvni z nich vrhaji stin.
        // most = kolik jich pobere vykreslovani (FrameInfo::pointLights).
        void addLamps(Render::DrawList& out, const ViewerState& state, float strength, uint32_t most) const
        {
            uint32_t remaining = most;
            if (state.torch && remaining > 0)
            {
                SceneFile::Lamp torch = handLamp;
                torch.light.position = handPlace(state) * torch.light.position;
                addLamp(out, state, torch, 0.7, strength);
                --remaining;
            }

            const Vec4 ahead = forwardOf(state.yaw, state.pitch);
            std::optional<size_t> previous;
            float previousDistance = 0.0f;
            for (; remaining > 0; --remaining)
            {
                // nejblizsi z tech, ktere jeste nebyly; stejne vzdalene podle poradi
                std::optional<size_t> nearest;
                float nearestDistance = 0.0f;   // na druhou
                for (size_t i = 0; i < lampCount(state); ++i)
                {
                    const std::optional<SceneFile::Lamp> lamp = lampAt(state, i);
                    if (!lamp)
                    {
                        continue;
                    }
                    const Vec4 offset = lamp->light.position - state.position;
                    const float alongView = offset.x * ahead.x + offset.y * ahead.y + offset.z * ahead.z;
                    if (alongView < -lamp->light.range)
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

        // Blizka rovina: u steny bliz, aby nebylo videt skrz ni, jinak ViewerState::nearPlane kvuli presnosti hloubky v dalce.
        float nearPlane(const ViewerState& state, float aspect) const
        {
            if (state.orthographic || (state.ghost && !state.walking))
            {
                return state.nearPlane;
            }
            const float nearPerMeter = Geometry::nearPlaneFor(1.0f, GLibpp::Math::deg2rad(state.fov), aspect);
            const float clearance = Physics::distanceToNearest(solid, state.position, state.nearPlane / nearPerMeter);
            constexpr float kClosest = 0.02f;   // m, kdyby kamera presto byla uplne u steny
            return std::max(kClosest, clearance * nearPerMeter);
        }

        void buildDrawList(Render::DrawList& out, const ViewerState& state, const Render::FrameInfo& frame) const
        {
            const Vec4 target = state.position + forwardOf(state.yaw, state.pitch);
            const float aspect = frame.viewport.computeAspectRatio();
            const float nearZ = nearPlane(state, aspect);
            const Geometry::Camera camera(state.position, target, kUp, GLibpp::Math::deg2rad(state.fov), nearZ, state.farPlane);
            const Mtx4 projection = state.orthographic
                ? Mtx4::Orthographic(state.orthographicSize, aspect, nearZ, state.farPlane)
                : Mtx4::Perspective(camera.fovRad, aspect, nearZ, state.farPlane);

            out.setFramebuffer(frame.framebuffer);
            out.setDepthbuffer(frame.depthbuffer);
            out.setView(camera.calculateViewMatrix());
            out.setProjection(projection);
            out.setViewport(frame.viewport);
            out.setAnimationTime(state.seconds);
            out.setNormalMaps(state.normalMaps);
            out.setSpecular(state.specular);
            if (climate.kinds.empty())
            {
                out.setVertexParams<VertexWind>(windOf(state, kCalmWind));
                drawInFixedLight(out, state, frame.pointLights);
            }
            else
            {
                out.setVertexParams<VertexWind>(windOf(state, state.air.wind));
                drawInWeather(out, state, frame.pointLights);
            }
            cursorLook.draw(out, state.cursor, state.position);
        }

        // Mlha je svetlejsi nez dalka: rozptyluje svetlo oblohy i slunce kolem sebe.
        static Render::LightColor hazeLight(const Weather::Lighting& light)
        {
            const Render::LightColor scattered = light.ambient * 0.5f + light.diffuse * 0.35f;
            return light.fog * 0.8f + scattered;
        }

        // svet bez pocasi
        void drawInFixedLight(Render::DrawList& out, const ViewerState& state, uint32_t mostLights) const
        {
            const Vec4 towardSun(-0.35f, 0.85f, 0.4f, 0.0f);   // vysoko, z jihozapadu
            out.clear(Core::Color(150, 180, 215));
            out.setLight(towardSun, 0.45f);
            if (state.shadows && state.shadowRange > 0.0f)
            {
                out.castShadows(pieces, shadowsOf(state, false));
            }
            addLamps(out, state, 1.0f, mostLights);
            drawPlaced(out, state, false);
            out.drawStatic(pieces);
            drawPlaced(out, state, true);
            drawHand(out, state);
            drawHeat(out, state);
        }

        // Horky vzduch nad vsim, co se miha jako ohen; az po nem jen dest.
        void drawHeat(Render::DrawList& out, const ViewerState& state) const
        {
            if (state.heatStrength <= 0.0f)
            {
                return;
            }
            const Vec4 ahead = forwardOf(state.yaw, state.pitch);
            for (size_t i = 0; i < lampCount(state); ++i)
            {
                const std::optional<SceneFile::Lamp> lamp = lampAt(state, i);
                if (lamp && lamp->flicker > 0.0f)
                {
                    const float phase = SceneFile::motionPhaseAt(lamp->light.position);
                    heat.draw(out, lamp->light.position, state.position, ahead, phase, state.heatStrength);
                }
            }
            if (state.torch && handLamp.flicker > 0.0f)
            {
                heat.drawInHand(out, handPlace(state) * handLamp.light.position, state.position, state.heatStrength);
            }
        }

        void drawInWeather(Render::DrawList& out, const ViewerState& state, uint32_t mostLights) const
        {
            const float dayTime = timeOfDay(state.day);
            const Weather::Flash flash = Weather::lightning(state.seconds, state.air.thunder);
            const Weather::Lighting light = Weather::lightingAt(state.air, dayTime, flash);
            out.clear(Weather::color(light.sky));
            sky.draw(out, state.position, dayTime, state.air, light, flash);
            out.setFog(Weather::color(light.fog), light.fogDensity);

            // se stiny patri osmina slunce k okoli, at stin neni moc tmavy;
            // plne osvetlene plochy zustanou stejne
            const bool sunCastsShadows = state.shadows && state.shadowRange > 0.0f;
            const float spread = sunCastsShadows ? 0.125f : 0.0f;
            const Render::LightColor diffuse = light.diffuse * (1.0f - spread);
            const Render::LightColor ambient = light.ambient + light.diffuse * spread;
            out.setLight(light.toward, diffuse, ambient);
            if (sunCastsShadows)
            {
                out.castShadows(pieces, shadowsOf(state, flash.power > 0.0f));
            }

            // ve dne pochoden proti slunci skoro nesviti: obraz nema rozsah, v
            // kterem by se to poznalo samo (HDR, Funkce-43)
            const Render::LightColor all = light.diffuse + light.ambient;
            const float brightness = std::max({ all.r, all.g, all.b });
            // v noci sviti naplno, i kdyz ma svet jasny mesic
            const float excess = std::max(brightness - 0.25f, 0.0f) * (1.0f - light.night);
            const float lampStrength = 1.0f / (1.0f + 8.0f * excess);
            addLamps(out, state, lampStrength, mostLights);

            drawPlaced(out, state, false);
            out.drawStatic(pieces);
            drawPlaced(out, state, true);
            drawHand(out, state);
            if (state.particles)
            {
                const float wind = state.windScale * state.air.wind;
                haze.draw(out, state.position, forwardOf(state.yaw, state.pitch), state.seconds, wind, hazeLight(light), 1.0f);
            }
            drawHeat(out, state);
            sky.drawRain(out, state.position, state.seconds, state.air, light);
        }
    };

    // ---- prikazova radka ----

    struct Options
    {
        ViewerGame game;
        Host::BackendRequest backend = Host::BackendRequest::Auto;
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

    // Prepinace jsou popsane na zacatku souboru; args[0] je program.
    void parseArguments(const std::vector<std::string>& args, Options& options)
    {
        ViewerGame& game = options.game;
        Host::Settings& settings = options.settings;
        size_t i = 1;
        const auto nextValue = [&]() -> const std::string&
        {
            if (i + 1 >= args.size())
            {
                throw std::runtime_error("prepinac " + args[i] + " potrebuje hodnotu");
            }
            return args[++i];
        };

        for (; i < args.size(); ++i)
        {
            const std::string& arg = args[i];
            if (arg == "--data")
            {
                game.dataDir = nextValue();
            }
            else if (arg == "--hodina")
            {
                const bool valid = parseNumber(nextValue(), game.startHour);
                if (!valid || !(game.startHour >= 0.0f && game.startHour <= 24.0f))
                {
                    throw std::runtime_error("--hodina chce cislo od 0 do 24 (treba 21.5)");
                }
            }
            else if (arg == "--pocasi")
            {
                game.startWeather = nextValue();
            }
            else if (arg == "--start")
            {
                std::istringstream in(nextValue());
                Vec4 position(0.0f, 0.0f, 0.0f, 1.0f);
                float yaw = 0.0f;
                char comma[3] = {};
                in >> position.x >> comma[0] >> position.y >> comma[1] >> position.z >> comma[2] >> yaw;
                const bool separated = comma[0] == ',' && comma[1] == ',' && comma[2] == ',';
                if (in.fail() || !in.eof() || !separated)
                {
                    throw std::runtime_error("--start chce x,y,z,natoceni bez mezer (metry a radiany, treba 240,80,-60,-2.3)");
                }
                game.startOverride = SceneFile::Start{ .position = position, .yaw = yaw };
            }
            else if (arg == "--pochoden")
            {
                game.start.torch = true;
            }
            else if (arg == "--chuze")
            {
                game.walkAtStart = true;
            }
            else if (arg == "--kurzor")
            {
                game.start.cursor.shown = true;
            }
            else if (arg == "--bez-narazu")
            {
                game.start.ghost = true;
            }
            else if (arg == "--stiny")
            {
                game.start.shadowRange = numberBetween(nextValue(), 0.0f, kLongestShadows,
                    "--stiny chce dosah stinu v metrech 0 az 2000 (0 = bez stinu)");
            }
            else if (arg == "--detail-stinu")
            {
                game.start.shadowDetail = numberBetween(nextValue(), kLeastShadowDetail, 1.0f,
                    "--detail-stinu chce 0.05 az 1 (0.5 = stin vrha silueta uz od poloviny vzdalenosti, 1 = stejne jako obraz)");
            }
            else if (arg == "--obnova-stinu")
            {
                const float frames = numberBetween(nextValue(), 1.0f, float(Render::ShadowSettings::kMaxFarInterval),
                    "--obnova-stinu chce 1 az 64 (kolikaty snimek nejpozdeji prekresli nejvzdalenejsi stiny, zaokrouhli se dolu na 1, 2, 4, 8...; 1 = kazdy)");
                game.start.shadowInterval = static_cast<uint32_t>(frames);
            }
            else if (arg == "--vitr")
            {
                game.start.windScale = numberBetween(nextValue(), 0.0f, kStrongestWind,
                    "--vitr chce nasobek sily vetru 0 az 5 (1 = podle pocasi, 0 = bezvetri; nejvic je boure)");
            }
            else if (arg == "--prikazy")
            {
                settings.console.commandFile = nextValue();
            }
            else if (arg == "--castice")
            {
                game.start.particles = numberBetween(nextValue(), 0.0f, 1.0f, "--castice chce 0 nebo 1") > 0.0f;
            }
            else if (arg == "--vlneni")
            {
                game.start.heatStrength = numberBetween(nextValue(), 0.0f, HeatHaze::kStrongest,
                    "--vlneni chce nasobek vlneni vzduchu nad plameny 0 az 5 (0 = bez)");
            }
            else if (arg == "--drobne-stiny")
            {
                game.start.smallestCaster = numberBetween(nextValue(), 0.0f, kLargestSmallCaster,
                    "--drobne-stiny chce polomer nejmensiho predmetu se stinem v bodech mapy 0 az 1000 (0 = stini vse)");
            }
            else if (arg == "--mekkost")
            {
                game.start.softness = numberBetween(nextValue(), 0.0f, kSoftest,
                    "--mekkost chce nasobek 0 az 8 (1 = vychozi, 0 = ostre stiny)");
            }
            else if (arg == "--svetel" || arg == "--stinicich")
            {
                constexpr int kMaxLights = int(Render::PointLights::kMax);
                const std::string errorText = arg + " chce cislo 0 az " + std::to_string(kMaxLights);
                uint32_t& target = arg == "--svetel" ? settings.render.pointLights : settings.render.pointShadowLights;
                target = uint32_t(numberBetween(nextValue(), 0, kMaxLights, errorText));
            }
            else if (arg == "--msaa")
            {
                settings.render.samples = numberBetween<decltype(settings.render.samples)>(nextValue(), 1, 16,
                    "--msaa chce pocet vzorku na pixel 1 az 16 (1 = bez vyhlazovani)");
            }
            else if (arg == "--stats")
            {
                settings.render.triangleStats = true;   // trojuhelniky v titulku
            }
            else if (arg == "--telemetrie")
            {
                // telemetrie snimku a kroku logiky, volitelne i do souboru CSV
                settings.render.telemetry = true;
                const bool hasFile = i + 1 < args.size() && args[i + 1][0] != '-';
                if (hasFile)
                {
                    settings.render.telemetryCsv = nextValue();
                }
            }
            else if (arg == "--pohledy")
            {
                settings.splitView = true;
            }
            else if (arg == "--bez-vsync")
            {
                // mereni: snimky bez vazby na obrazovku a bez stropu
                settings.render.vsync = false;
                settings.render.fpsLimit = 0;
            }
            else if (arg == "--backend" || arg == "--present")
            {
                Host::applyHostOption(arg, nextValue(), options.backend, settings.presenter);
            }
            else
            {
                throw std::runtime_error("neznamy prepinac: " + arg
                    + " (znam --data, --chuze, --bez-narazu, --stats, --telemetrie, --bez-vsync, --pohledy, --hodina, --pocasi, --start, --msaa,"
                    + " --stiny, --detail-stinu, --obnova-stinu, --vitr, --vlneni, --drobne-stiny, --mekkost, --svetel, --stinicich, --pochoden, --kurzor, --prikazy, "
                    + std::string(Host::kHostOptionsHelp) + ")");
            }
        }
    }

}

int main()
{
    try
    {
        Options options;
        options.settings.render.pointShadowLights = 3;
        // argumenty v UTF-8 - cesty v enginu jsou UTF-8, argv z main by byl
        // v ANSI kodove strance a cesta s diakritikou by se nenasla
        parseArguments(Platform::commandLineArgumentsUtf8(), options);

        Host::Settings& settings = options.settings;
        settings.render.shadowMapSize = options.game.start.shadowRange > 0.0f ? 4096 : 0;
        settings.width = 1280;
        settings.height = 720;
        settings.title = "Svet";
        settings.mouseLook = true;
        settings.console.enabled = true;
        settings.console.folder = "work/konzole/svet";   // historie, pohledy a zkratky
        settings.console.height = 0.42f;   // stred obrazu s kurzorem zustane videt

        Host::runWithBackend(options.game, settings, options.backend);
    }
    catch (const std::exception& error)
    {
        return Platform::reportFatalError(error.what(), "Svet");
    }
    catch (...)
    {
        return Platform::reportFatalError("neznama chyba (vyjimka, ktera neni std::exception)", "Svet");
    }

    return 0;
}
