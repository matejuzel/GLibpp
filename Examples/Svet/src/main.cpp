// Svet - volny prulet pripravenym 3D svetem (backlog Funkce-18).
//
// Ctvrty klient enginu vedle dema, krychle a Tater. Cte slozku, kterou
// pripravi Examples/Svet/tools/priprav_svet.py z OBJ s materialy:
//   scena.txt        "bounds minx miny minz maxx maxy maxz" (metry) a radky
//                    "mesh <kus>.glmesh <textura.png | ->" (textura = zbytek
//                    radku, smi obsahovat mezery) - kusy jsou
//                    trojuhelniky jedne textury v jedne bunce mrizky, takze
//                    engine odrezava kusy mimo pohled a kresli po texturach
//   <kus>.glmesh     sit kusu s UV (osy enginu: Y nahoru, pravotocive, metry)
//   volitelne radek "start x y z [yaw]" - kde kamera zacne (metry, yaw v
//                    radianech, 0 = pohled do -Z); bez nej nad stredem sveta
//   volitelne radky "alpha <textura.png>" (pred radky mesh) - material s touto
//                    texturou ma alfa test (listi, trava; Funkce-32)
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
//                    z dalky dva obdelniky. "partblend" = dil s michanim (pavuciny)
//   radky "place <jmeno> <12 cisel>" - umisteni modelu, matice 3x4 po radcich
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
//   C                  zastavi / pusti cas: vodu, ohen, dest, blesky i denni
//                      dobu; kamera, + / -, T a P funguji dal
//   L                  pochoden v ruce, znovu ji zhasne; od zacatku s prepinacem
//                      --pochoden (jen svet s radkem hand)
//   K                  mekkost okraju stinu podle vzdalenosti prekazky (PCSS):
//                      ostre, 0,5, 1 (vychozi), 2, 4; zacatek urci --mekkost
//   N                  normalove mapy vypne a zapne (radky bump, normal)
//   O                  odlesky vypne a zapne (radky gloss)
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
// Prepinace --hodina <0..24> a --pocasi <jmeno> urci zacatek, --msaa <vzorku>
// vyhlazeni hran (vychozi 4, 1 = bez), --stiny <metru> dosah stinu slunce a
// mesice (vychozi 160, 0 = bez), --mekkost <nasobek> sirka jejich okraju
// (vychozi 1, 0 = ostre), --svetel <n> kolik nejblizsich bodovych svetel
// se kresli (vychozi 8, 0 = zadne), --stinicich <n> kolik z nich vrha stin
// (vychozi 3); vsechno jen OpenGL a Direct3D 12.
//
// Slozka s pocasi.txt ma denni dobu, pocasi, oblohu, mlhu, dest a blesky
// (na okamzik sviti a vrhaji stiny misto slunce), jina pevne slunce shora z boku s ambientem 0,45. Dest
// pada i pod strechou. Kolize s terenem nejsou (kamera prochazi vsim).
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

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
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

#include "Weather.h"

namespace
{

    namespace Assets = GLibpp::Assets;
    namespace Core = GLibpp::Core;
    namespace Geometry = GLibpp::Geometry;
    namespace Host = GLibpp::Host;
    namespace Input = GLibpp::Input;
    namespace Platform = GLibpp::Platform;
    namespace Render = GLibpp::Render;

    const char* const kDefaultData = "data/svet";   // obecna vychozi slozka (vyrobi ji tools/priprav_svet.py); jina data --data

    // Stav sveta: kamera a jeji rychlost. Kopiruje se pri publikovani i
    // interpolaci, proto zadna halda.
    struct ViewerState
    {
        Vec4 position{ 0.0f, 0.0f, 0.0f, 1.0f };
        Vec4 velocity{ 0.0f, 0.0f, 0.0f, 0.0f };  // m/s, vyhlazena
        float yaw = 0.0f;         // 0 = pohled do -Z, kladny doprava
        float pitch = -0.35f;     // kladny nahoru
        float baseSpeed = 12.0f;  // m/s
        double seconds = 0.0;     // cas behu: tekouci voda, ohen
        bool timePaused = false;  // klavesa C: seconds a day stoji
        bool torch = false;       // klavesa L: pochoden v ruce
        bool normalMaps = true;   // klavesa N: nerovnosti povrchu
        bool specular = true;     // klavesa O: odlesky
        float softness = 1.0f;    // klavesa K: mekkost okraju stinu, 0 = ostre
        double day = 0.4;         // cas sveta ve dnech, zlomek = denni doba (0 pulnoc)
        double daySkip = 0.0;     // kolik dne jeste rychle pretocit (klavesa T)
        size_t weather = 0;       // cilove pocasi, index do ViewerGame::climate
        Weather::Air air;         // vzduch, ktery k nemu plynule prechazi

        friend ViewerState Slerp(const ViewerState& a, const ViewerState& b, float t)
        {
            ViewerState r = b;
            r.position = Lerp(a.position, b.position, t);
            // uhly se meni po malych krocich a yaw se nezalamuje (zadny skok o 2 pi)
            r.yaw = a.yaw + (b.yaw - a.yaw) * t;
            r.pitch = a.pitch + (b.pitch - a.pitch) * t;
            r.seconds = a.seconds + (b.seconds - a.seconds) * t;
            r.day = a.day + (b.day - a.day) * t;
            r.air = Weather::mix(a.air, b.air, t);
            return r;
        }
    };

    constexpr float kSunSize = 0.03f;      // ShadowSettings::lightSize; trikrat vic nez skutecne slunce, at je to videt
    constexpr float kSoftnessSteps[] = { 0.0f, 0.5f, 1.0f, 2.0f, 4.0f };
    constexpr float kFlameSize = 0.25f;    // prumer plamene v metrech

    Vec4 forwardOf(float yaw, float pitch)
    {
        const float cp = std::cos(pitch);
        return Vec4(std::sin(yaw) * cp, std::sin(pitch), -std::cos(yaw) * cp, 0.0f);
    }

    Vec4 rightOf(float yaw)
    {
        return Vec4(std::cos(yaw), 0.0f, std::sin(yaw), 0.0f);
    }

    // cas dne v <0, 1); tesne pred pulnoci se zaokrouhli na 1, to uz je pulnoc
    float timeOfDay(double day)
    {
        const float t = static_cast<float>(day - std::floor(day));
        return t < 1.0f ? t : 0.0f;
    }

    // Mihotani ohne: sila svetla kolem 1 a drobny pohyb jeho stredu. phase
    // rozlisi pochodne mezi sebou. Z casu sveta, tedy s klavesou C stoji.
    Render::PointLight flicker(Render::PointLight light, float amount, double seconds, double phase)
    {
        const auto wave = [&](double speed, double shift) { return static_cast<float>(std::sin(std::fmod(seconds * speed + phase * 2.4 + shift, 6.283185307179586))); };
        const float level = 1.0f + amount * (0.16f * wave(9.1, 0.0) + 0.12f * wave(14.7, 1.3) + 0.09f * wave(23.9, 2.1));
        light.color = { light.color.r * level, light.color.g * level, light.color.b * level };
        light.position.x += amount * 0.05f * (wave(7.3, 0.5) + 0.6f * wave(17.1, 2.9));
        light.position.y += amount * 0.05f * wave(11.9, 1.7);
        light.position.z += amount * 0.05f * (wave(8.3, 4.1) + 0.6f * wave(19.3, 0.2));
        return light;
    }

    struct ViewerGame
    {

        using State = ViewerState;

        std::string dataDir = kDefaultData;
        float shadowDistance = 160.0f;   // --stiny; 0 = bez stinu
        uint32_t lightLimit = 8;         // --svetel
        float startHour = 9.5f;
        std::string startWeather;   // jmeno z pocasi.txt; prazdne = prvni

        // nastavi setup, pak se nemeni (cte je i render vlakno)
        Assets::StaticSetHandle pieces = Assets::STATIC_SET_HANDLE_INVALID;   // zapecene kusy sveta; texturu ma kazdy ve svem materialu
        Vec4 boundsMin{ 0, 0, 0, 1 }, boundsMax{ 0, 0, 0, 1 };
        struct Lamp
        {
            Render::PointLight light;
            float flicker = 0.0f;
        };
        std::vector<Lamp> lamps;    // radky light
        Lamp handLamp;              // radek hand; poloha = nad pocatkem modelu
        std::vector<Assets::MeshInstance> hand;   // jeji model, nejdriv neprusvitne dily; prazdny = svet ji nema
        bool torchAtStart = false;  // --pochoden
        float softness = 1.0f;      // --mekkost
        Weather::Climate climate;   // prazdne = svet bez pocasi
        Weather::Sky sky;

        static constexpr size_t kHandParts = 8;
        static constexpr float kNear = 0.25f;
        static constexpr float kFar = 4000.0f;
        static constexpr float kFovDeg = 70.0f;
        static constexpr double kDaySeconds = 24.0 * 60.0;   // jak dlouho trva den
        static constexpr double kSkipRate = 0.12;            // dne za sekundu pri pretaceni
        static constexpr float kWeatherTau = 1.2f;           // s, casova konstanta prechodu pocasi
        static constexpr float kStartHeight = 150.0f; // m nad pocatkem, odkud je videt cely svet

        // ramec snimku a zapecena sada kusu, s rezervou, a obloha s destem
        size_t drawListCapacity() const
        {
            return 16 + Weather::Sky::kCommands + lightLimit + 1 + kHandParts;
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
            const std::string listPath = context.assets.path("scena.txt");
            std::ifstream list(Core::pathFromUtf8(listPath));
            if (!list)
            {
                throw std::runtime_error("Svet: nelze otevrit " + listPath);
            }

            // material podle jmena textury ("-" = bez textury): kusy s toutez
            // texturou ho sdili
            std::map<std::string, Assets::MaterialHandle> materials;
            std::vector<Assets::MeshInstance> instances;   // kusy sveta, na konci se zapecou do sady
            std::set<std::string> alphaTextures;             // textury s alfa testem (radky alpha)
            std::set<std::string> unlitTextures;             // textury, ktere sviti samy (radky unlit)
            std::map<std::string, Assets::TextureHandle> textures;   // textura podle jmena (sdili ji vic materialu)
            std::map<std::string, float> textureRange;               // dosah zobrazeni podle textury (radky range)
            std::set<std::string> solidTextures;                     // uzavrena telesa, rub se nekresli (radky solid)
            struct Bumps
            {
                Assets::TextureHandle map;
                float strength;
            };
            std::map<std::string, Bumps> bumps;                      // nerovnosti (radky bump, normal)
            struct Gloss
            {
                float specular = 0.0f;
                float shininess = 32.0f;
            };
            std::map<std::string, Gloss> glosses;                    // odlesky (radky gloss)
            std::map<std::string, float> shadowOpacity;              // kolik svetla zastavi (radky shadow)
            std::map<std::string, Assets::TextureMotion> motions;                   // pohyb textury (radky scroll, frames)
            bool haveBounds = false;
            bool haveStart = false;
            Vec4 start{ 0, 0, 0, 1 };
            float startYaw = 0.0f;

            // material podle textury a michani; shader je pro vsechny kusy
            // tyz (TexturedLitColored: kus bez barev vrcholu kresli jako
            // TexturedLit), takze se kusy s barvami a bez nich na CUDA
            // nerozdeli do ruznych davek (zmereno: 170 davek na snimek a
            // 34 FPS proti 67 se dvema shadery)
            const auto materialFor = [&](const std::string& textureName, bool blend)
            {
                const std::string key = textureName + (blend ? "|blend" : "");
                const auto [material, added] = materials.try_emplace(key);
                if (added)
                {
                    const auto [tex, newTexture] = textures.try_emplace(textureName);
                    if (newTexture)
                    {
                        tex->second = textureName == "-"
                            ? Assets::TEXTURE_HANDLE_INVALID : context.assets.texture(textureName);
                    }
                    const auto moving = motions.find(textureName);
                    const auto bumpy = bumps.find(textureName);
                    const auto glossy = glosses.find(textureName);
                    const Gloss gloss = glossy == glosses.end() ? Gloss{} : glossy->second;
                    material->second = context.resources.materialRegister({
                        .shader = unlitTextures.count(textureName) ? Assets::FragmentShaderId::TexturedAniso : Assets::FragmentShaderId::TexturedLitColored,
                        .texture = tex->second, .alphaTest = alphaTextures.count(textureName) != 0, .blend = blend,
                        .cullBack = solidTextures.count(textureName) != 0,
                        .shadowOpacity = shadowOpacity.count(textureName) ? shadowOpacity[textureName] : 1.0f,
                        .normalMap = bumpy == bumps.end() ? Assets::TEXTURE_HANDLE_INVALID : bumpy->second.map,
                        .normalStrength = bumpy == bumps.end() ? 1.0f : bumpy->second.strength,
                        .specular = gloss.specular,
                        .shininess = gloss.shininess,
                        .maxDistance = textureRange.count(textureName) ? textureRange[textureName] : 0.0f,
                        .motion = moving == motions.end() ? Assets::TextureMotion{} : moving->second });
                }
                return material->second;
            };
            const auto warnIfLate = [&](const std::string& name, const char* keyword)
            {
                if (textures.count(name))
                {
                    Core::Log::warning("Svet: radek '%s' pro %s je az za jejim kusem a nema vliv", keyword, name.c_str());
                }
            };
            // jmeno souboru .glmesh a textura = zbytek radku (muze obsahovat mezeru)
            const auto readPiece = [&](std::istringstream& in, const std::string& line, bool blend)
            {
                std::string meshName, textureName;
                in >> meshName;
                std::getline(in >> std::ws, textureName);
                while (!textureName.empty() && (textureName.back() == ' ' || textureName.back() == '\r'))
                {
                    textureName.pop_back();
                }
                if (meshName.empty() || textureName.empty())
                {
                    throw std::runtime_error("Svet: " + listPath + " ma neplatny radek: " + line);
                }
                // barvu instance pouzije shader jen u kusu bez textury
                return Assets::MeshInstance{ context.assets.mesh(meshName), Mtx4::Identity(), Core::Color(180, 180, 180),
                                             materialFor(textureName, blend) };
            };
            std::map<std::string, std::vector<Assets::MeshInstance>> models;   // dily modelu (radky model, part)
            std::vector<Assets::MeshInstance>* currentModel = nullptr;
            size_t placed = 0;
            std::string handModel;

            std::string line;
            while (std::getline(list, line))
            {
                std::istringstream in(line);
                std::string keyword;
                in >> keyword;
                if (keyword == "bounds")
                {
                    in >> boundsMin.x >> boundsMin.y >> boundsMin.z >> boundsMax.x >> boundsMax.y >> boundsMax.z;
                    haveBounds = !in.fail();
                    continue;
                }
                if (keyword == "start")
                {
                    in >> start.x >> start.y >> start.z;
                    haveStart = !in.fail();
                    if (haveStart && !(in >> startYaw))
                    {
                        startYaw = 0.0f;
                    }
                    continue;
                }
                if (keyword == "light")
                {
                    Lamp lamp;
                    in >> lamp.light.position.x >> lamp.light.position.y >> lamp.light.position.z
                       >> lamp.light.color.r >> lamp.light.color.g >> lamp.light.color.b >> lamp.light.range;
                    if (in.fail() || !lamp.light.shines())
                    {
                        throw std::runtime_error("Svet: " + listPath + " ma neplatny radek: " + line);
                    }
                    if (!(in >> lamp.flicker))
                    {
                        lamp.flicker = 0.0f;
                    }
                    lamps.push_back(lamp);
                    continue;
                }
                if (keyword == "hand")
                {
                    Render::PointLight& light = handLamp.light;
                    light.position = Vec4(0.0f, 0.0f, 0.0f, 1.0f);
                    in >> handModel >> light.position.y >> light.color.r >> light.color.g >> light.color.b >> light.range;
                    if (in.fail() || !light.shines())
                    {
                        throw std::runtime_error("Svet: " + listPath + " ma neplatny radek: " + line);
                    }
                    if (!(in >> handLamp.flicker))
                    {
                        handLamp.flicker = 0.0f;
                    }
                    continue;
                }
                if (keyword == "alpha")
                {
                    std::string name;
                    std::getline(in >> std::ws, name);
                    while (!name.empty() && (name.back() == ' ' || name.back() == '\r'))
                    {
                        name.pop_back();
                    }
                    if (!name.empty())
                    {
                        alphaTextures.insert(name);
                    }
                    continue;
                }
                if (keyword == "unlit")
                {
                    std::string name;
                    std::getline(in >> std::ws, name);
                    while (!name.empty() && (name.back() == ' ' || name.back() == '\r'))
                    {
                        name.pop_back();
                    }
                    if (!name.empty())
                    {
                        unlitTextures.insert(name);
                    }
                    warnIfLate(name, "unlit");
                    continue;
                }
                if (keyword == "solid")
                {
                    std::string name;
                    std::getline(in >> std::ws, name);
                    while (!name.empty() && (name.back() == ' ' || name.back() == '\r'))
                    {
                        name.pop_back();
                    }
                    if (!name.empty())
                    {
                        solidTextures.insert(name);
                    }
                    warnIfLate(name, "solid");
                    continue;
                }
                if (keyword == "bump" || keyword == "normal")
                {
                    float amount = 0.0f;
                    std::string image, name;
                    in >> amount >> image;
                    std::getline(in >> std::ws, name);
                    while (!name.empty() && (name.back() == ' ' || name.back() == '\r'))
                    {
                        name.pop_back();
                    }
                    if (name.empty() || !std::isfinite(amount))
                    {
                        throw std::runtime_error("Svet: " + listPath + " ma neplatny radek: " + line);
                    }
                    bumps[name] = keyword == "bump" ? Bumps{ context.assets.normalMapFromHeight(image, amount), 1.0f } : Bumps{ context.assets.texture(image), amount };
                    warnIfLate(name, keyword.c_str());
                    continue;
                }
                if (keyword == "gloss")
                {
                    Gloss gloss;
                    std::string name;
                    in >> gloss.specular >> gloss.shininess;
                    std::getline(in >> std::ws, name);
                    while (!name.empty() && (name.back() == ' ' || name.back() == '\r'))
                    {
                        name.pop_back();
                    }
                    if (name.empty() || !(gloss.specular >= 0.0f && gloss.specular <= 1.0f && gloss.shininess >= 1.0f && gloss.shininess <= 1000.0f))
                    {
                        throw std::runtime_error("Svet: " + listPath + " ma neplatny radek: " + line);
                    }
                    glosses[name] = gloss;
                    warnIfLate(name, "gloss");
                    continue;
                }
                if (keyword == "shadow")
                {
                    float opacity = 0.0f;
                    std::string name;
                    in >> opacity;
                    std::getline(in >> std::ws, name);
                    while (!name.empty() && (name.back() == ' ' || name.back() == '\r'))
                    {
                        name.pop_back();
                    }
                    if (name.empty() || !(opacity >= 0.0f && opacity <= 1.0f))
                    {
                        throw std::runtime_error("Svet: " + listPath + " ma neplatny radek: " + line);
                    }
                    shadowOpacity[name] = opacity;
                    warnIfLate(name, "shadow");
                    continue;
                }
                if (keyword == "range")
                {
                    float meters = 0.0f;
                    std::string name;
                    in >> meters;
                    std::getline(in >> std::ws, name);
                    while (!name.empty() && (name.back() == ' ' || name.back() == '\r'))
                    {
                        name.pop_back();
                    }
                    if (!name.empty() && meters > 0.0f)
                    {
                        textureRange[name] = meters;
                    }
                    continue;
                }
                if (keyword == "scroll" || keyword == "frames")
                {
                    Assets::TextureMotion m;   // scroll a frames teze textury se scitaji
                    if (keyword == "scroll")
                    {
                        in >> m.scrollU >> m.scrollV;
                    }
                    else
                    {
                        in >> m.columns >> m.rows >> m.frameRate;
                    }
                    std::string name;
                    std::getline(in >> std::ws, name);
                    while (!name.empty() && (name.back() == ' ' || name.back() == '\r'))
                    {
                        name.pop_back();
                    }
                    if (in.fail() || name.empty() || m.columns < 1 || m.rows < 1)
                    {
                        throw std::runtime_error("Svet: " + listPath + " ma neplatny radek: " + line);
                    }
                    Assets::TextureMotion& all = motions[name];
                    if (keyword == "scroll")
                    {
                        all.scrollU = m.scrollU;
                        all.scrollV = m.scrollV;
                    }
                    else
                    {
                        all.columns = m.columns;
                        all.rows = m.rows;
                        all.frameRate = m.frameRate;
                    }
                    warnIfLate(name, keyword.c_str());
                    continue;
                }
                if (keyword == "model")
                {
                    std::string name;
                    in >> name;
                    currentModel = &models[name];
                    continue;
                }
                if (keyword == "part" || keyword == "partblend")
                {
                    float from = 0.0f, to = 0.0f;
                    in >> from >> to;
                    if (in.fail() || !currentModel)
                    {
                        throw std::runtime_error("Svet: " + listPath + " ma neplatny radek: " + line);
                    }
                    currentModel->push_back(readPiece(in, line, keyword == "partblend"));
                    currentModel->back().visibleFrom = from;
                    currentModel->back().visibleTo = to;
                    continue;
                }
                if (keyword == "place")
                {
                    std::string name;
                    in >> name;
                    Mtx4 m = Mtx4::Identity();
                    for (int r = 0; r < 3; ++r)
                    {
                        for (int c = 0; c < 4; ++c)
                        {
                            in >> m.at(r, c);
                        }
                    }
                    const auto model = models.find(name);
                    if (in.fail() || model == models.end())
                    {
                        throw std::runtime_error("Svet: " + listPath + " ma neplatny radek: " + line);
                    }
                    for (Assets::MeshInstance part : model->second)
                    {
                        part.localTransform = m;
                        instances.push_back(part);
                    }
                    ++placed;
                    continue;
                }
                if (keyword != "mesh" && keyword != "meshblend")
                {
                    continue;
                }
                instances.push_back(readPiece(in, line, keyword == "meshblend"));
            }
            if (!handModel.empty())
            {
                const auto model = models.find(handModel);
                if (model == models.end() || model->second.empty() || model->second.size() > kHandParts)
                {
                    throw std::runtime_error("Svet: " + listPath + ": model " + handModel + " z radku hand chybi nebo ma vic nez "
                                             + std::to_string(kHandParts) + " dilu");
                }
                hand = model->second;
                std::stable_partition(hand.begin(), hand.end(), [&](const Assets::MeshInstance& part) { return !context.resources.materialGet(part.material).blend; });
            }
            if (torchAtStart && hand.empty())
            {
                throw std::runtime_error("Svet: --pochoden potrebuje ve scena.txt radek hand");
            }
            if (instances.empty())
            {
                throw std::runtime_error("Svet: " + listPath + " neobsahuje zadny kus");
            }
            for (const std::string& name : alphaTextures)   // radek alpha za radky mesh nebo s jinym jmenem
            {
                if (!textures.count(name))
                {
                    Core::Log::warning("Svet: radek 'alpha %s' nepouzila zadna textura (musi byt pred radky mesh)", name.c_str());
                }
            }
            pieces = context.resources.staticSetRegister(instances);
            if (!haveBounds)
            {
                throw std::runtime_error("Svet: " + listPath + " nema radek bounds");
            }
            Core::Log::info("Svet: %zu kusu (z toho %zu umistenych modelu), %zu textur podle %s", instances.size(), placed, textures.size() - textures.count("-"), listPath.c_str());

            // start nad stredem sveta (vyska pevne - obalku muze zkreslit
            // objekt daleko pod svetem), pohled sikmo dolu
            initial = ViewerState{};
            initial.position = Vec4((boundsMin.x + boundsMax.x) * 0.5f, kStartHeight, (boundsMin.z + boundsMax.z) * 0.5f, 1.0f);
            if (haveStart)
            {
                initial.position = start;
                initial.position.w = 1.0f;
                initial.yaw = startYaw;
                initial.pitch = -0.1f;
            }
            initial.torch = torchAtStart;
            initial.softness = softness;

            std::filesystem::path weatherPath = Core::pathFromUtf8(listPath);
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
            std::string names;
            bool known = startWeather.empty();
            for (size_t i = 0; i < climate.selectable(); ++i)
            {
                names += " " + climate.kinds[i].name;
                if (climate.kinds[i].name == startWeather)
                {
                    initial.weather = i;
                    known = true;
                }
            }
            if (!known)
            {
                throw std::runtime_error("Svet: nezname pocasi " + startWeather + ", znam:" + names);
            }
            initial.day = startHour / 24.0;
            initial.air = climate.at(initial.weather, timeOfDay(initial.day), initial.position);
            Core::Log::info("Svet: pocasi:%s (P dalsi, T cast dne, + a - cas)", names.c_str());
        }

        // Jeden krok logiky: rozhlizeni mysi, pohyb s plynulym rozjezdem a
        // dojezdem, kolecko meni zakladni rychlost; cas dne a pocasi.
        void update(ViewerState& s, Host::LogicStep& step) const
        {
            const Input::Keyboard& keys = step.input.keyboard;
            const Input::Mouse& mouse = step.input.mouse;

            if (keys.wasPressed(Input::KeyMap::KEY_ESC))
            {
                step.requestQuit();
            }

            if (keys.wasPressed(Input::KeyMap::KEY_C))
            {
                s.timePaused = !s.timePaused;
            }
            if (keys.wasPressed(Input::KeyMap::KEY_L) && !hand.empty())
            {
                s.torch = !s.torch;
            }
            if (keys.wasPressed(Input::KeyMap::KEY_N))
            {
                s.normalMaps = !s.normalMaps;
                Core::Log::info("Svet: normalove mapy %s", s.normalMaps ? "zapnute" : "vypnute");
            }
            if (keys.wasPressed(Input::KeyMap::KEY_O))
            {
                s.specular = !s.specular;
                Core::Log::info("Svet: odlesky %s", s.specular ? "zapnute" : "vypnute");
            }
            if (keys.wasPressed(Input::KeyMap::KEY_K))
            {
                // ostre, pak cim dal mekci, a znovu
                const float* const next = std::upper_bound(std::begin(kSoftnessSteps), std::end(kSoftnessSteps), s.softness);
                s.softness = next == std::end(kSoftnessSteps) ? 0.0f : *next;
                Core::Log::info("Svet: mekkost stinu %.3g", s.softness);
            }
            if (!s.timePaused)
            {
                s.seconds += step.dt;
                s.day += step.dt / kDaySeconds;
            }

            constexpr float kRadiansPerCount = 0.0022f;
            if (mouse.isLocked())
            {
                s.yaw += static_cast<float>(mouse.motionX()) * kRadiansPerCount;
                s.pitch -= static_cast<float>(mouse.motionY()) * kRadiansPerCount;
                s.pitch = std::clamp(s.pitch, -1.55f, 1.55f);
            }

            s.baseSpeed = std::clamp(s.baseSpeed * std::pow(1.25f, mouse.wheel()), 1.0f, 500.0f);
            if (!climate.kinds.empty())
            {
                updateWeather(s, keys, step.dt);
            }
            else
            {
                const float held = (keys.isDown(Input::KeyMap::KEY_PLUS) ? 1.0f : 0.0f) - (keys.isDown(Input::KeyMap::KEY_MINUS) ? 1.0f : 0.0f);
                s.baseSpeed = std::clamp(s.baseSpeed * std::exp2(held * step.dt), 1.0f, 500.0f);
            }

            const Vec4 fwd = forwardOf(s.yaw, s.pitch);
            const Vec4 right = rightOf(s.yaw);
            Vec4 dir(0.0f, 0.0f, 0.0f, 0.0f);
            if (keys.isDown(Input::KeyMap::KEY_W))
            {
                dir = dir + fwd;
            }
            if (keys.isDown(Input::KeyMap::KEY_S))
            {
                dir = dir - fwd;
            }
            if (keys.isDown(Input::KeyMap::KEY_D))
            {
                dir = dir + right;
            }
            if (keys.isDown(Input::KeyMap::KEY_A))
            {
                dir = dir - right;
            }
            if (keys.isDown(Input::KeyMap::KEY_E) || keys.isDown(Input::KeyMap::KEY_SPACE))
            {
                dir = dir + Vec4(0.0f, 1.0f, 0.0f, 0.0f);
            }
            if (keys.isDown(Input::KeyMap::KEY_Q))
            {
                dir = dir - Vec4(0.0f, 1.0f, 0.0f, 0.0f);
            }

            float speed = s.baseSpeed;
            if (keys.isDown(Input::KeyMap::KEY_SHIFT))
            {
                speed *= 4.0f;
            }
            if (keys.isDown(Input::KeyMap::KEY_CTRL))
            {
                speed *= 0.25f;
            }

            const float len = dir.length();
            const Vec4 target = (len > 1e-4f) ? dir * (speed / len) : Vec4(0.0f, 0.0f, 0.0f, 0.0f);

            // rozjezd i dojezd s casovou konstantou ~0,15 s, nezavisle na kroku
            constexpr float kTau = 0.15f;
            const float k = 1.0f - std::exp(-step.dt / kTau);
            s.velocity = s.velocity + (target - s.velocity) * k;
            s.velocity.w = 0.0f;

            s.position = s.position + s.velocity * step.dt;
            s.position.w = 1.0f;
        }

        void updateWeather(ViewerState& s, const Input::Keyboard& keys, float dt) const
        {
            for (const auto& [key, sign] : { std::pair{ Input::KeyMap::KEY_PLUS, 1.0 }, std::pair{ Input::KeyMap::KEY_MINUS, -1.0 } })
            {
                if (keys.wasPressed(key))
                {
                    s.day += sign * (10.0 / (24.0 * 60.0));
                }
                else if (keys.isDown(key))
                {
                    s.day += sign * dt * (1.5 / 24.0);
                }
                else
                {
                    continue;
                }
                s.daySkip = 0.0;
            }
            if (keys.wasPressed(Input::KeyMap::KEY_T))
            {
                // rano, poledne, vecer, pulnoc; behem pretaceni az za jeho cil
                const double from = s.day + s.daySkip, begin = std::floor(from);
                for (const double part : { 0.29, 0.5, 0.86, 1.0, 1.29 })
                {
                    if (begin + part > from + 0.005)
                    {
                        s.daySkip = begin + part - s.day;
                        break;
                    }
                }
            }
            const double skip = std::min(s.daySkip, dt * kSkipRate);
            s.day += skip;
            s.daySkip -= skip;

            if (keys.wasPressed(Input::KeyMap::KEY_P))
            {
                s.weather = (s.weather + 1) % climate.selectable();
                Core::Log::info("Svet: pocasi %s", climate.kinds[s.weather].name.c_str());
            }
            s.air = Weather::mix(s.air, climate.at(s.weather, timeOfDay(s.day), s.position), 1.0f - std::exp(-dt / kWeatherTau));
        }

        // Pochoden v ruce: porad na stejnem miste pred kamerou, vpravo dole. Se
        // sklonem pohledu se naklani jen zpola, plamen ma mirit nahoru.
        Mtx4 handPlace(const ViewerState& s) const
        {
            const Vec4 ahead = forwardOf(s.yaw, s.pitch), right = rightOf(s.yaw), up = forwardOf(s.yaw, s.pitch + 1.5707963f);
            const Vec4 at = s.position + ahead * 0.95f + right * 0.5f - up * 0.95f;
            return Mtx4::Translation(at.x, at.y, at.z) * Mtx4::RotationY(-s.yaw) * Mtx4::RotationX(0.5f * s.pitch) * Mtx4::RotationZ(-0.08f) * Mtx4::Scaling(0.42f, 0.42f, 0.42f);
        }

        void drawHand(Render::DrawList& out, const ViewerState& s) const
        {
            if (!s.torch)
            {
                return;
            }
            const Mtx4 place = handPlace(s);
            for (const Assets::MeshInstance& part : hand)
            {
                out.drawMesh(place, part);
            }
        }

        // Pochoden v ruce a nejblizsi bodova svetla od nejblizsiho: prvni z nich vrhaji stin.
        // slunce a mesic; blesk ma okraje vzdy ostre
        Render::ShadowSettings shadowsOf(const ViewerState& s, bool flash) const
        {
            return { .distance = shadowDistance, .lightSize = flash ? 0.0f : kSunSize * s.softness };
        }

        void addLamps(Render::DrawList& out, const ViewerState& s, float strength) const
        {
            const auto add = [&](Render::PointLight light, float amount, double phase)
            {
                light = flicker(light, amount, s.seconds, phase);
                light.size = kFlameSize * s.softness;
                light.color = { light.color.r * strength, light.color.g * strength, light.color.b * strength };
                // ztlumene ve dne uz na stiny nestoji za to
                out.addPointLight(light, strength > 0.3f ? pieces : Assets::STATIC_SET_HANDLE_INVALID);
            };
            if (s.torch && lightLimit > 0)
            {
                Render::PointLight light = handLamp.light;
                light.position = handPlace(s) * light.position;
                add(light, handLamp.flicker, 0.7);
            }
            const auto distance = [&](const Lamp& lamp)
            {
                const Vec4 d = lamp.light.position - s.position;
                return d.x * d.x + d.y * d.y + d.z * d.z;
            };
            const Vec4 ahead = forwardOf(s.yaw, s.pitch);
            const Lamp* last = nullptr;
            for (uint32_t i = s.torch ? 1 : 0; i < lightLimit; ++i)
            {
                const Lamp* next = nullptr;   // nejblizsi z tech, co jeste nebyly
                for (const Lamp& lamp : lamps)
                {
                    const Vec4 d = lamp.light.position - s.position;
                    if (d.x * ahead.x + d.y * ahead.y + d.z * ahead.z < -lamp.light.range)
                    {
                        continue;   // cele za zady
                    }
                    const bool done = last && (distance(lamp) < distance(*last) || (distance(lamp) == distance(*last) && &lamp <= last));
                    if (!done && (!next || distance(lamp) < distance(*next)))
                    {
                        next = &lamp;
                    }
                }
                if (!next)
                {
                    return;
                }
                add(next->light, next->flicker, double(next - lamps.data()));
                last = next;
            }
        }

        void buildDrawList(Render::DrawList& out, const ViewerState& s, const Render::FrameInfo& frame) const
        {
            const Vec4 target = s.position + forwardOf(s.yaw, s.pitch);
            const Geometry::Camera camera(s.position, target, Vec4(0.0f, 1.0f, 0.0f, 0.0f),
                GLibpp::Math::deg2rad(kFovDeg), kNear, kFar);

            out.setFramebuffer(frame.framebuffer);
            out.setDepthbuffer(frame.depthbuffer);
            out.setView(camera.calculateViewMatrix());
            out.setProjection(Mtx4::Perspective(camera.fovRad, frame.viewport.computeAspectRatio(), kNear, kFar));
            out.setViewport(frame.viewport);
            out.setAnimationTime(s.seconds);
            out.setNormalMaps(s.normalMaps);
            out.setSpecular(s.specular);
            if (climate.kinds.empty())
            {
                out.clear(Core::Color(150, 180, 215));
                // pevne slunce: vysoko, z jihozapadu
                out.setLight(Vec4(-0.35f, 0.85f, 0.4f, 0.0f), 0.45f);
                out.castShadows(pieces, shadowsOf(s, false));
                addLamps(out, s, 1.0f);
                out.drawStatic(pieces);
                drawHand(out, s);
                return;
            }

            const float t = timeOfDay(s.day);
            const Weather::Flash flash = Weather::lightning(s.seconds, s.air.thunder);
            const Weather::Lighting light = Weather::lightingAt(s.air, t, flash);
            out.clear(Weather::color(light.sky));
            sky.draw(out, s.position, t, s.air, light, flash);
            out.setFog(Weather::color(light.fog), light.fogDensity);
            // se stiny patri osmina slunce k okoli, at stin neni moc tmavy;
            // plne osvetlene plochy zustanou stejne
            const float spread = shadowDistance > 0.0f ? 0.125f : 0.0f;
            using Weather::operator*, Weather::operator+;
            out.setLight(light.toward, light.diffuse * (1.0f - spread), light.ambient + light.diffuse * spread);
            out.castShadows(pieces, shadowsOf(s, flash.power > 0.0f));
            // ve dne pochoden proti slunci skoro nesviti: obraz nema rozsah, v
            // kterem by se to poznalo samo (HDR, Funkce-43)
            const float day = std::max({ light.diffuse.r + light.ambient.r, light.diffuse.g + light.ambient.g, light.diffuse.b + light.ambient.b });
            addLamps(out, s, 1.0f / (1.0f + 8.0f * std::max(day - 0.25f, 0.0f)));
            out.drawStatic(pieces);
            drawHand(out, s);
            sky.drawRain(out, s.position, s.seconds, s.air, light);
        }
    };

}

int main()
{
    try
    {
        // argumenty v UTF-8 - cesty v enginu jsou UTF-8, argv z main by byl
        // v ANSI kodove strance a cesta s diakritikou by se nenasla
        const std::vector<std::string> args = Platform::commandLineArgumentsUtf8();
        const int argc = static_cast<int>(args.size());

        ViewerGame game;
        Host::BackendRequest backend = Host::BackendRequest::Auto;
        Host::Settings settings;
        settings.render.pointShadowLights = 3;

        // --data <slozka>, --stats (trojuhelniky v titulku),
        // --telemetrie [soubor.csv] (telemetrie snimku a kroku logiky),
        // --bez-vsync (mereni), --backend auto|dib|cuda|opengl|d3d12 (verifier-gui -Backend),
        // --present auto|gdi|d3d11|d3d12, --hodina <0..24>, --pocasi <jmeno>
        for (int i = 1; i < argc; ++i)
        {
            const std::string arg = args[i];
            if (arg == "--stats")
            {
                settings.render.triangleStats = true;
                continue;
            }
            if (arg == "--telemetrie")
            {
                settings.render.telemetry = true;
                if (i + 1 < argc && args[i + 1][0] != '-')
                {
                    settings.render.telemetryCsv = args[++i];
                }
                continue;
            }
            if (arg == "--pohledy")
            {
                settings.splitView = true;
                continue;
            }
            if (arg == "--mekkost" && i + 1 < argc)
            {
                std::istringstream value(args[++i]);
                if (!(value >> game.softness) || !value.eof() || !(game.softness >= 0.0f && game.softness <= 10.0f))
                {
                    throw std::runtime_error("--mekkost chce nasobek 0 az 10 (1 = vychozi, 0 = ostre stiny)");
                }
                continue;
            }
            if (arg == "--pochoden")
            {
                game.torchAtStart = true;
                continue;
            }
            if (arg == "--bez-vsync")
            {
                settings.render.vsync = false;
                settings.render.fpsLimit = 0;
                continue;
            }
            if (arg == "--msaa" && i + 1 < argc)
            {
                std::istringstream value(args[++i]);
                if (!(value >> settings.render.samples) || !value.eof() || settings.render.samples < 1 || settings.render.samples > 16)
                {
                    throw std::runtime_error("--msaa chce pocet vzorku na pixel 1 az 16 (1 = bez vyhlazovani)");
                }
                continue;
            }
            if (arg == "--stiny" && i + 1 < argc)
            {
                std::istringstream value(args[++i]);
                if (!(value >> game.shadowDistance) || !value.eof() || !(game.shadowDistance >= 0.0f && game.shadowDistance <= 2000.0f))
                {
                    throw std::runtime_error("--stiny chce dosah stinu v metrech 0 az 2000 (0 = bez stinu)");
                }
                continue;
            }
            if ((arg == "--svetel" || arg == "--stinicich") && i + 1 < argc)
            {
                std::istringstream value(args[++i]);
                int count = 0;
                if (!(value >> count) || !value.eof() || count < 0 || count > int(Render::PointLights::kMax))
                {
                    throw std::runtime_error(arg + " chce cislo 0 az " + std::to_string(Render::PointLights::kMax));
                }
                (arg == "--svetel" ? game.lightLimit : settings.render.pointShadowLights) = uint32_t(count);
                continue;
            }
            if ((arg == "--data" || arg == "--svetel" || arg == "--stinicich" || arg == "--stiny" || arg == "--mekkost" || arg == "--msaa" || arg == "--backend" || arg == "--present" || arg == "--hodina" || arg == "--pocasi") && i + 1 >= argc)
            {
                throw std::runtime_error("prepinac " + arg + " potrebuje hodnotu");
            }
            if (arg == "--data")
            {
                game.dataDir = args[++i];
            }
            else if (arg == "--pocasi")
            {
                game.startWeather = args[++i];
            }
            else if (arg == "--hodina")
            {
                std::istringstream value(args[++i]);
                if (!(value >> game.startHour) || !(game.startHour >= 0.0f && game.startHour < 24.0f))
                {
                    throw std::runtime_error("--hodina chce cislo od 0 do 24 (treba 21.5)");
                }
            }
            else if (arg == "--backend" || arg == "--present")
            {
                Host::applyHostOption(arg, args[++i], backend, settings.presenter);
            }
            else
            {
                throw std::runtime_error("neznamy prepinac: " + arg + " (znam --data, --stats, --telemetrie, --bez-vsync, --pohledy, --hodina, --pocasi, --msaa, --stiny, --mekkost, --svetel, --stinicich, --pochoden, "
                                         + std::string(Host::kHostOptionsHelp) + ")");
            }
        }

        settings.render.shadowMapSize = game.shadowDistance > 0.0f ? 4096 : 0;
        settings.render.pointLights = game.lightLimit;
        settings.width = 1280;
        settings.height = 720;
        settings.title = "Svet";
        settings.mouseLook = true;

        Host::runWithBackend(game, settings, backend);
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
