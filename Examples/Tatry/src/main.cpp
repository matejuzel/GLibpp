// Tatry - volny prulet nad terenem Vysokych Tater (backlog Funkce-13).
//
// Treti klient enginu vedle dema a krychle. Teren je realny: site po blocich
// 2,5 x 2 km postavene z vyskove mapy (DMR CUZK / UGKK SR / GUGiK) a ortofoto
// stejnych bloku. Data pripravuje nastroj tools/export_glibpp.py v projektu
// terrainviews (mimo toto repo); priklad cte jeho vystup:
//   scena.txt        seznam kusu (radky "block <jmeno> <vrcholy> <trojuhelniky>")
//   <kus>.glmesh     sit kusu s UV (osy enginu: X vychod, Y vyska, Z -sever,
//                    metry); <kus>.obj totez textove, pouzije se bez .glmesh
//   <kus>_r4.jpg     zakladni ortofoto kusu (4 m/px, vzdy v pameti; bez nej <kus>.jpg)
//   <kus>.jpg, <kus>_r1.jpg, <kus>_r05.jpg, <kus>_r025.jpg
//                    kvalitnejsi ortofoto (2, 1, 0,5 a 0,25 m/px, tools/ortho_detail.py)
//                    - streamuje se jen pro kusy blizko kamery (kDetailLevels)
//   vysky.txt        hruba vyskova mrizka, aby kamera neprosla terenem
// Urovne detailu: kus blizko kamery (nejblizsi bod kusu do 1,5 km, zpet nad
// 2,1 km; --lod-blizko <m>) se kresli
// blizkou, detailnejsi siti, vzdalenejsi hrubsi. Obe urovne SITE se nactou
// pri startu; sukne na okrajich kusu zakryji spary mezi nimi. Textury
// kvalitnejsi nez zakladni se streamuji (viz kDetailLevels).
// Slozka s daty: --data <blizka> a --data-far <vzdalena>, jinak kDefaultData
// a kDefaultDataFar; samotne --data = jedna uroven. --stats ukaze v titulku
// vykreslene / odeslane trojuhelniky, --lod-debug zapne pohled kvality textur (L).
// Data nejsou v gitu
// (stovky MB) a jsou jen na stroji s terrainviews; na kvalitu je dimenzovany
// CUDA backend, DIB pobezi, ale pomalu.
//
// Zdroj dat: Ortofoto (c) CUZK, UGKK SR (CC BY 4.0), Zrodlo: GUGiK.
//
// Ovladani:
//   kliknuti do okna   zamkne kurzor - mys pak otaci pohledem
//   ESC                pusti kurzor; dalsi ESC ukonci program
//   W / S              dopredu / dozadu ve smeru pohledu
//   A / D              do stran
//   E nebo mezernik    nahoru, Q dolu
//   Shift / Ctrl       rychle (x4) / pomalu (x0,25)
//   kolecko mysi       zakladni rychlost (x1,25 za zarazku)
//   + / -              zakladni rychlost: stisk x1,25, drzeni dele nez 0,3 s
//                      plynule (x2 za sekundu); na ceske klavesnici spolehlive
//                      numericke +/-
//   T                  zastavit / pustit cas
//   L                  ladici pohled kvality textur zapnout / vypnout: cim
//                      kvalitnejsi textura se opravdu kresli, tim cervenejsi
//                      (4 m/px skoro beze zmeny ... 0,25 m/px nejsytejsi)
//   K                  zakriveni Zeme s lomem svetla ve vzduchu zapnout / vypnout
//                      (vychozi zapnuto): 30 km daleko klesne teren o 61 m
//   F                  mlha: opar v dalce (vychozi) -> v udolich, ridne s
//                      vyskou -> zadna; ma barvu oblohy
//   N / M              lom svetla (koeficient refrakce, vychozi 0,13) mensi /
//                      vetsi v rozsahu 0..1: stisk o 0,01, drzeni dele nez
//                      0,3 s plynule (0,2 za sekundu); hodnota se vypise do konzole
//   num 4 / num 6      cas rucne zpet / dopredu (stisk 10 min, drzeni dele nez
//                      0,3 s 2 h za sekundu) - zaroven cas zastavi, T ho zase pusti; bez
//                      NumLocku posilaji num 4/6 kody sipek, proto i <- / ->
//   O / P              cas pomaleji / rychleji (x0,5 / x2)
//
// Slunce: skutecna poloha slunce nad stredem Tater (49,22 s. s., 20,04 v. d.)
// pro zvoleny den (--den 1..365, vychozi 172 = 21. cerven) a mistni slunecni
// cas. Den zacina ve 3:30 a cas bezi (vychozi 1 hodina za 10 s), takze slunce
// vyjde na severovychode, prejde jihem a zapadne na severozapade; v noci je
// teren jen v ambientnim svetle. Obloha meni barvu podle vysky slunce. Stiny
// (zakryti slunce horou) engine nepocita - osvetleni dava jen sklon svahu.
// Kazdou celou hodinu se do konzole vypise cas a poloha slunce.
//
// ---------------------------------------------------------------------------
// CO SLO POUZIT TAK, JAK TO JE
// ---------------------------------------------------------------------------
//   - hostitel (Host::runWithBackend) vcetne rozhlizeni mysi
//     (Settings::mouseLook, Funkce-14) a kolecka (Input::Mouse)
//   - nacitani ze souboru (SetupContext::assets, Registr-5): binarni site
//     .glmesh (Streaming-6), jinak .obj s texturovacimi souradnicemi (vt,
//     Funkce-13), a JPEG
//   - uloziste assetu, materialy (Registr-2), draw list, shader TexturedLit
//   - streamovani textur (Streaming-12): mista textureRegisterStreamed s
//     retezem nahradnich textur, step.textures.load / release; na
//     pripravenost se hra nepta
//   - vlastni vertex shader (zakriveni Zeme, VertexEarthCurvature.h) v materialu
//     a jeho parametry pres DrawList::setVertexParams (Funkce-26)
//   - DrawList::setFog a setHeightFog (mlha, Funkce-25)
//   - odrezani kusu mimo pohled: dela engine podle obalky meshe (Funkce-16)
//   - argumenty v UTF-8 (Platform::commandLineArgumentsUtf8) a otevirani
//     souboru s cestou v UTF-8 (Core::pathFromUtf8, Chyba-11)
//
// ---------------------------------------------------------------------------
// CO TATRY MUSELY OBEJIT
// ---------------------------------------------------------------------------
//   (nic - kusy mimo pohled odrezava engine sam, Funkce-16)

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdlib>
#include <cmath>
#include <cstddef>
#include <exception>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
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
#include "VertexEarthCurvature.h"
#include "Log.h"
#include "CommandLineWin32.h"
#include "FatalErrorWin32.h"
#include "Utf8Path.h"

namespace
{

    namespace Assets = GLibpp::Assets;
    namespace Core = GLibpp::Core;
    namespace Geometry = GLibpp::Geometry;
    namespace Host = GLibpp::Host;
    namespace Input = GLibpp::Input;
    namespace Math = GLibpp::Math;
    namespace Platform = GLibpp::Platform;
    namespace Render = GLibpp::Render;

    // vychozi data: blizka uroven (adaptivni sit, zlomy 1 m, plane 4 m) a
    // vzdalena (krok 5 m), obe se sukni 10 m proti sparam mezi urovnemi
    // kusy 1 x 1 blok (2,5 x 2 km, 270 kusu): od Funkce-15 (tabulka
    // vykresleni v CUDA) uz pocet vykresleni skoro nestoji - 1 x 1 je stejne
    // rychle jako vetsi kusy (Release bez vsync 184 FPS) a uroven detailu i
    // odrezani jsou jemnejsi
    const char* const kDefaultData = "E:/terrainviews-data/export/glibpp_tatry/lod_blizko_r2_e1_f4_s10_m1";
    const char* const kDefaultDataFar = "E:/terrainviews-data/export/glibpp_tatry/lod_daleko_r5_e1_s10_m1";

    // nejvic kusu, pro ktere stav nese volbu urovne (bitova maska)
    constexpr size_t kMaxBlocks = 512;

    // Kvalitnejsi textury kusu (Streaming-12), od nejhorsi k nejlepsi. Kazda
    // uroven je soubor kus_<i>_<j>_<pripona>.jpg vedle zakladni textury
    // (terrainviews tools/ortho_detail.py) a streamovane misto, jehoz
    // nahradni texturou je predchozi uroven - engine tak kresli nejlepsi
    // uroven, ktera uz je v backendu (retez az k zakladni). Kus dostane misto
    // jen pro urovne, ke kterym soubor existuje. Nacita se, kdyz je kamera
    // blize nez `enter`, pousti nad `leave`; naraz nejvys `maxActive` kusu
    // (pamet i s filtracnimi urovnemi: 1 m/px ~80 MB, 0,5 m/px ~320 MB na kus).
    struct DetailLevel
    {
        const char* suffix;
        float enter;
        float leave;
        uint32_t maxActive;
    };
    // Zakladni textura (vzdy v pameti) je <kus>_r4.jpg (4 m/px); bez ni
    // <kus>.jpg a uroven 2 m/px pak odpada. suffix = pripona souboru.
    constexpr const char* kBaseSuffix = "_r4";
    constexpr DetailLevel kDetailLevels[] = {
        { "",     3000.0f, 3600.0f, 64 },   // 2 m/px (~25 MB na kus)
        { "_r1",  1000.0f, 1400.0f, 16 },   // 1 m/px
        { "_r05",  400.0f,  600.0f,  4 },   // 0,5 m/px
        { "_r025", 150.0f,  250.0f,  2 },   // 0,25 m/px (~1,3 GB na kus i s urovnemi)
    };
    constexpr size_t kDetailLevelCount = sizeof(kDetailLevels) / sizeof(kDetailLevels[0]);

    // Ladici pohled kvality textur (klavesa L): cim kvalitnejsi textura, tim
    // sytejsi cervena - zakladni 4 m/px skoro beze zmeny, 0,25 m/px nejcervenejsi.
    // Odstin dava engine podle textury, kterou opravdu kresli (ne podle pozadavku).
    constexpr uint32_t kBaseTint = 0xFFFFE0E0u;
    constexpr uint32_t kDetailTints[] = { 0xFFFFB4B4u, 0xFFFF8888u, 0xFFFF5C5Cu, 0xFFFF2828u };
    static_assert(std::size(kDetailTints) == kDetailLevelCount, "odstin pro kazdou kvalitu");

    // Stav sveta: kamera a jeji rychlost. Kopiruje se pri publikovani i
    // interpolaci, proto zadna halda.
    struct FlightState
    {
        Vec4 position{ 0.0f, 2600.0f, 12000.0f, 1.0f };
        Vec4 velocity{ 0.0f, 0.0f, 0.0f, 0.0f };  // m/s, vyhlazena
        float yaw = 0.0f;     // 0 = pohled na sever (-Z), kladny doprava (na vychod)
        float pitch = -0.15f; // kladny nahoru
        float baseSpeed = 150.0f; // m/s, meni kolecko

        // mistni slunecni cas v hodinach (neomezeny: 25,5 = 1:30 dalsiho dne,
        // aby se interpolace pres pulnoc netocila pozpatku)
        double timeHours = 3.5;
        float hoursPerSecond = 0.1f; // rychlost casu
        bool timePaused = false;

        // jak dlouho (s) je drzena klavesa posunu casu / rychlosti; plynula
        // zmena zacne az po kHoldDelay, jinak by i kratky stisk (nekolik
        // kroku logiky) zmenil hodnotu vic nez o jeden krok
        float timeKeyHeld = 0.0f;
        float speedKeyHeld = 0.0f;

        // Uroven detailu po kusech: bit = kus se kresli blizkou (detailni)
        // siti. Voli ji logika podle vzdalenosti kamery s hysterezi, aby kus
        // na hranici neprepinal sem a tam; interpolace bere novejsi stav.
        std::array<uint64_t, kMaxBlocks / 64> nearMask{};

        // ladici pohled kvality textur (klavesa L)
        bool qualityView = false;
        bool earthCurved = true;    // zakriveni Zeme (K)
        enum class Fog : uint8_t { Distance, Valley, None, Count };
        Fog fog = Fog::Distance;    // mlha (F)
        float refraction = kStandardRefraction;   // lom svetla (N, M)
        float refractionKeyHeld = 0.0f;

        friend FlightState Slerp(const FlightState& a, const FlightState& b, float t)
        {
            FlightState r = b;
            r.position = Lerp(a.position, b.position, t);
            // uhly se meni po malych krocich a yaw se nezalamuje (zadny skok o 2 pi)
            r.yaw = a.yaw + (b.yaw - a.yaw) * t;
            r.pitch = a.pitch + (b.pitch - a.pitch) * t;
            r.timeHours = a.timeHours + (b.timeHours - a.timeHours) * double(t);
            r.refraction = a.refraction + (b.refraction - a.refraction) * t;
            // nearMask zustava z b (r = b)
            return r;
        }
    };

    Vec4 forwardOf(float yaw, float pitch)
    {
        const float cp = std::cos(pitch);
        return Vec4(std::sin(yaw) * cp, std::sin(pitch), -std::cos(yaw) * cp, 0.0f);
    }

    Vec4 rightOf(float yaw)
    {
        return Vec4(std::cos(yaw), 0.0f, std::sin(yaw), 0.0f);
    }

    // hruba vyskova mrizka (max. vyska v bunce), radek 0 = sever
    struct HeightGrid
    {
        int cols = 0, rows = 0;
        float step = 1.0f, left = 0.0f, top = 0.0f;
        std::vector<float> heights;

        // nejvyssi teren v okoli bodu (x, z); mimo mrizku NaN
        float maxAround(float x, float z) const
        {
            if (cols == 0)
            {
                return NAN;
            }
            const int c = static_cast<int>(std::floor((x - left) / step));
            const int r = static_cast<int>(std::floor((z - top) / step));
            if (c < 0 || r < 0 || c >= cols || r >= rows)
            {
                return NAN;
            }
            float h = -1e9f;
            for (int dr = -1; dr <= 1; ++dr)
            {
                for (int dc = -1; dc <= 1; ++dc)
                {
                    const int rr = std::clamp(r + dr, 0, rows - 1), cc = std::clamp(c + dc, 0, cols - 1);
                    h = std::max(h, heights[static_cast<size_t>(rr) * cols + cc]);
                }
            }
            return h;
        }
    };

    struct Block
    {
        Assets::MeshInstance instance;      // blizka (detailni) uroven
        Assets::MeshInstance instanceFar;   // vzdalena; bez meshe = jen jedna uroven
        // streamovana mista kvalitnejsich textur (kDetailLevels); INVALID = kus
        // tu uroven nema
        std::array<Assets::TextureHandle, kDetailLevelCount> detail{};
        std::array<std::string, kDetailLevelCount> detailPath;

        Vec4 boundsMin{ 0, 0, 0, 1 }, boundsMax{ 0, 0, 0, 1 };
    };

    // Poloha slunce na obloze: vyska nad obzorem a azimut (od skutecneho
    // severu po smeru hodin), oboji v radianech. Zjednodusene vzorce
    // (deklinace kosinovou aproximaci, elevace a azimut presne):
    // deklinace podle dne v roce, hodinovy uhel z mistniho slunecniho casu
    // (bez casove rovnice - chyba do ~15 minut, na pohled nepodstatna).
    struct SunPosition
    {
        double elevation = 0.0;
        double azimuth = 0.0;
    };

    SunPosition sunPosition(double latitudeDeg, int dayOfYear, double solarHours)
    {
        constexpr double kPi = Math::pi;
        const double phi = latitudeDeg * kPi / 180.0;
        const double decl = -23.44 * kPi / 180.0 * std::cos(2.0 * kPi / 365.0 * (dayOfYear + 10));
        double h = std::fmod(solarHours, 24.0);
        if (h < 0.0)
        {
            h += 24.0;
        }
        const double H = (h - 12.0) * 15.0 * kPi / 180.0; // hodinovy uhel, rano zaporny

        const double sinEl = std::sin(phi) * std::sin(decl) + std::cos(phi) * std::cos(decl) * std::cos(H);
        SunPosition p;
        p.elevation = std::asin(std::clamp(sinEl, -1.0, 1.0));
        // azimut od severu: rano (H < 0) na vychode, v poledne na jihu
        p.azimuth = std::atan2(-std::sin(H), std::tan(decl) * std::cos(phi) - std::sin(phi) * std::cos(H));
        if (p.azimuth < 0.0)
        {
            p.azimuth += 2.0 * kPi;
        }
        return p;
    }

    // Smer KE slunci v osach sceny (X vychod mrizky, Y nahoru, Z jih mrizky).
    // Mrizka S-JTSK je v Tatrach proti skutecnemu severu natocena: skutecny
    // sever lezi 3,58 st. od severu mrizky smerem na vychod.
    Vec4 sunDirection(const SunPosition& p)
    {
        constexpr double kConvergence = Math::deg2rad(3.58);
        const double c = std::cos(p.elevation);
        const double north = std::cos(p.azimuth) * c; // slozka ke skutecnemu severu
        const double east = std::sin(p.azimuth) * c;  // slozka ke skutecnemu vychodu
        // skutecny sever = (sin k, 0, -cos k), skutecny vychod = (cos k, 0, sin k)
        const double x = north * std::sin(kConvergence) + east * std::cos(kConvergence);
        const double z = -north * std::cos(kConvergence) + east * std::sin(kConvergence);
        return Vec4(float(x), float(std::sin(p.elevation)), float(z), 0.0f);
    }

    // Ambientni svetlo podle vysky slunce (stupne): ve dne rozptylene svetlo z
    // oblohy prosviti i stiny (0,45), v noci jen 0,2 (vychozi enginu);
    // plynuly prechod mezi 0 a 20 stupni.
    float ambientLight(double elevationDeg)
    {
        double t = elevationDeg / 20.0;
        t = t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);
        t = t * t * (3.0 - 2.0 * t);
        return float(0.2 + t * (0.45 - 0.2));
    }

    // Barva oblohy podle vysky slunce (stupne): den, zlata hodinka, soumrak, noc.
    Core::Color skyColor(double elevationDeg)
    {
        struct Key
        {
            double el;
            float r, g, b;
        };
        static constexpr Key kKeys[] = {
            { -12.0,  10.0f,  12.0f,  28.0f },  // noc
            {  -4.0,  45.0f,  50.0f,  95.0f },  // soumrak
            {   0.0, 225.0f, 135.0f,  90.0f },  // vychod / zapad
            {   8.0, 220.0f, 190.0f, 150.0f },  // zlata hodinka
            {  20.0, 150.0f, 185.0f, 225.0f },  // den
        };
        constexpr size_t n = sizeof(kKeys) / sizeof(kKeys[0]);
        if (elevationDeg <= kKeys[0].el)
        {
            return Core::Color(uint8_t(kKeys[0].r), uint8_t(kKeys[0].g), uint8_t(kKeys[0].b));
        }
        for (size_t i = 1; i < n; ++i)
        {
            if (elevationDeg <= kKeys[i].el)
            {
                const float t = float((elevationDeg - kKeys[i - 1].el) / (kKeys[i].el - kKeys[i - 1].el));
                const Key& a = kKeys[i - 1];
                const Key& b = kKeys[i];
                return Core::Color(uint8_t(a.r + (b.r - a.r) * t), uint8_t(a.g + (b.g - a.g) * t), uint8_t(a.b + (b.b - a.b) * t));
            }
        }
        return Core::Color(uint8_t(kKeys[n - 1].r), uint8_t(kKeys[n - 1].g), uint8_t(kKeys[n - 1].b));
    }

    constexpr double kLatitudeDeg = 49.22;

    struct FlightGame
    {

        using State = FlightState;

        std::string dataDir;
        std::string dataDirFar; // prazdne = jedna uroven

        // vzdalenost kamery od obalky kusu, pod kterou se prepne na blizkou
        // uroven, a nad kterou zpet na vzdalenou (hystereze)
        // (--lod-blizko <m>; navrat na vzdalenou az o 40 % dal)
        float nearEnter = 1500.0f;
        float nearLeave = 2100.0f;

        // nastavi setup, pak se nemeni (cte je i render vlakno)
        std::vector<Block> blocks;
        HeightGrid ground;

        static constexpr float kNear = 5.0f;
        static constexpr float kFar = 90000.0f;

        // Mlha: opar tak, aby ze svahu 60 km daleko zbylo 37 % barvy; mlha v
        // udolich ma ve vysce 700 m dohled asi 3 km a o 250 m vys je 2,7x ridsi.
        static constexpr float kHazeDensity = 1.0f / 60000.0f;
        static constexpr float kValleyFogDensity = 1.0f / 1000.0f;
        static constexpr float kValleyFogBase = 700.0f;
        static constexpr float kValleyFogFalloff = 250.0f;
        static constexpr float kFovDeg = 60.0f;
        static constexpr float kClearance = 15.0f;  // m nad nejvyssim terenem v okoli
        static constexpr float kHoldDelay = 0.3f;   // s drzeni, nez zacne plynula zmena

        // den v roce pro polohu slunce (1..365)
        int dayOfYear = 172;

        // --lod-debug: ladici pohled kvality textur zapnuty od startu
        bool lodDebugAtStart = false;

        // ramec snimku (10 prikazu vcetne svetla, zakriveni a mlhy, s rezervou 16) + na kazdy kus
        // mesh
        size_t drawListCapacity() const
        {
            return 16 + blocks.size();
        }

        void setup(Host::SetupContext& context, FlightState& initial)
        {
            Assets::AssetLoader& assets = context.assets;
            std::string farDir;   // cela cesta; prazdna = jedna uroven
            try
            {
                assets.setRoot(dataDir, "scena.txt");
                if (!dataDirFar.empty())
                {
                    farDir = assets.findDirectory(dataDirFar, "");
                }
            }
            catch (const std::runtime_error& error)
            {
                throw std::runtime_error(std::string("Tatry: ") + error.what()
                    + "\n(data pripravi terrainviews tools/export_glibpp.py; slozka se zada --data)");
            }
            const std::string listPath = assets.path("scena.txt");
            std::ifstream list(Core::pathFromUtf8(listPath));
            if (!list)
            {
                throw std::runtime_error("Tatry: nelze otevrit " + listPath);
            }

            // .glmesh (binarni, jen se precte) ma prednost pred .obj (parsovani
            // textu je v Debugu radove pomalejsi). path = slozka a jmeno bez pripony
            auto meshFile = [&assets](const std::string& path)
            {
                return assets.exists(path + ".glmesh") ? path + ".glmesh" : path + ".obj";
            };

            // nacte sit kusu, rozsiri obalku a slozi instanci
            auto loadLevel = [&](const std::string& path, Block& b, Assets::MaterialHandle material)
            {
                const Assets::MeshHandle mh = assets.mesh(meshFile(path));
                const Geometry::MeshBounds& bounds = context.resources.meshBounds(mh);
                // prazdna sit obalku nema (bounded == false) a kus nerozsiri
                if (bounds.bounded)
                {
                    for (const Vec4& p : { bounds.min, bounds.max })
                    {
                        b.boundsMin = Vec4(std::min(b.boundsMin.x, p.x), std::min(b.boundsMin.y, p.y), std::min(b.boundsMin.z, p.z), 1.0f);
                        b.boundsMax = Vec4(std::max(b.boundsMax.x, p.x), std::max(b.boundsMax.y, p.y), std::max(b.boundsMax.z, p.z), 1.0f);
                    }
                }
                // barvu instance texturovany shader nepouziva (jen kdyby textura chybela)
                return Assets::MeshInstance{ mh, Mtx4::Identity(), Core::Color(255, 255, 255), material };
            };

            std::string line;
            while (std::getline(list, line))
            {
                std::istringstream in(line);
                std::string keyword, name;
                in >> keyword;
                if (keyword != "block")
                {
                    continue;
                }
                in >> name;

                Block b;
                b.boundsMin = Vec4(1e30f, 1e30f, 1e30f, 1.0f);
                b.boundsMax = Vec4(-1e30f, -1e30f, -1e30f, 1.0f);
                std::string baseFile = name + kBaseSuffix + ".jpg";
                if (!assets.exists(baseFile))
                {
                    baseFile = name + ".jpg";
                }
                const Assets::TextureHandle base = assets.texture(baseFile);   // vzdy v backendu
                context.resources.textureSetDebugTint(base, kBaseTint);
                // kvalitnejsi textury (tools/ortho_detail.py v terrainviews):
                // jen mista, kazde s predchozi urovni jako nahradni; nacitaji
                // se az za letu
                Assets::TextureHandle best = base;
                for (size_t l = 0; l < kDetailLevelCount; ++l)
                {
                    const std::string file = name + kDetailLevels[l].suffix + ".jpg";
                    if (file == baseFile || !assets.exists(file))
                    {
                        continue;
                    }
                    b.detail[l] = context.resources.textureRegisterStreamed(best);
                    b.detailPath[l] = assets.path(file);
                    context.resources.textureSetDebugTint(b.detail[l], kDetailTints[l]);
                    best = b.detail[l];
                }

                // material kusu ukazuje na nejlepsi texturu, kterou kus ma:
                // dokud neni v backendu, kresli engine sam nahradni z retezu
                const Assets::MaterialHandle material =
                    context.resources.materialRegister({ .shader = Assets::FragmentShaderId::TexturedLit, .texture = best,
                                                         .vertexShader = &Assets::kVertexProgram<VertexEarthCurvature> });
                b.instance = loadLevel(name, b, material);
                // vzdalena uroven: tytez kusy (jmena), stejny material i UV 0..1
                if (!farDir.empty())
                {
                    b.instanceFar = loadLevel(farDir + "/" + name, b, material);
                }
                blocks.push_back(b);
            }
            if (blocks.empty())
            {
                throw std::runtime_error("Tatry: " + listPath + " neobsahuje zadny blok");
            }
            if (blocks.size() > kMaxBlocks)
            {
                throw std::runtime_error("Tatry: " + listPath + " ma vic nez " + std::to_string(kMaxBlocks) + " kusu");
            }

            loadGround(assets.path("vysky.txt"));
            initial = FlightState{};
            initial.qualityView = lodDebugAtStart;
            // uroven detailu uz pro prvni snimky (jinak by byly cele vzdalenou siti)
            clampAboveGround(initial.position);
            selectLod(initial);
        }

        void loadGround(const std::string& path)
        {
            std::ifstream f(Core::pathFromUtf8(path));
            if (!f)
            {
                Core::Log::warning("Tatry: chybi %s - kamera nebude hlidat teren", path.c_str());
                return;
            }
            std::string line;
            while (std::getline(f, line))
            {
                if (line.rfind("grid", 0) != 0)
                {
                    continue;
                }
                std::istringstream in(line.substr(4));
                in >> ground.cols >> ground.rows >> ground.step >> ground.left >> ground.top;
                break;
            }
            ground.heights.reserve(static_cast<size_t>(ground.cols) * ground.rows);
            float h = 0.0f;
            while (f >> h)
            {
                ground.heights.push_back(h);
            }
            if (ground.cols <= 0 || ground.rows <= 0 || !(ground.step > 0.0f)
                || ground.heights.size() != static_cast<size_t>(ground.cols) * ground.rows)
            {
                ground = HeightGrid{};
                throw std::runtime_error("Tatry: " + path + " ma neplatnou hlavicku nebo jiny pocet vysek, nez rika");
            }
        }

        void clampAboveGround(Vec4& p) const
        {
            const float h = ground.maxAround(p.x, p.z);
            if (!std::isnan(h) && p.y < h + kClearance)
            {
                p.y = h + kClearance;
            }
        }

        // Uroven detailu po kusech podle vzdalenosti kamery od obalky kusu, s
        // hysterezi (blizka pod nearEnter, zpet na vzdalenou az nad nearLeave).
        // vzdalenost kamery od nejblizsiho bodu obalky kusu
        static float distanceTo(const Block& b, const Vec4& p)
        {
            const float dx = std::max({ b.boundsMin.x - p.x, 0.0f, p.x - b.boundsMax.x });
            const float dy = std::max({ b.boundsMin.y - p.y, 0.0f, p.y - b.boundsMax.y });
            const float dz = std::max({ b.boundsMin.z - p.z, 0.0f, p.z - b.boundsMax.z });
            return std::sqrt(dx * dx + dy * dy + dz * dz);
        }

        // Kvalitnejsi textury po kusech a urovnich: kazdy krok rekne
        // streamingu, co chce - blizke kusy load, vzdalene release (s hysterezi
        // podle toho, zda o texturu uz zada, a se stropem urovne). Opakovany
        // load streaming odfiltruje; neprijaty pozadavek (plna fronta, odstup
        // po selhani) se sam zopakuje v dalsim kroku. Co je v backendu, hra
        // nevi a nemusi - do te doby engine kresli nahradni texturu.
        void selectDetail(const FlightState& s, Render::TextureStreaming& textures) const
        {
            for (size_t l = 0; l < kDetailLevelCount; ++l)
            {
                const DetailLevel& level = kDetailLevels[l];
                uint32_t active = 0;
                for (const Block& b : blocks)
                {
                    if (b.detail[l] != Assets::TEXTURE_HANDLE_INVALID && textures.isLoadRequested(b.detail[l]))
                    {
                        ++active;
                    }
                }

                for (const Block& b : blocks)
                {
                    const Assets::TextureHandle slot = b.detail[l];
                    if (slot == Assets::TEXTURE_HANDLE_INVALID)
                    {
                        continue;
                    }
                    const bool on = textures.isLoadRequested(slot);
                    const float d = distanceTo(b, s.position);
                    const bool want = on ? (d < level.leave) : (d < level.enter && active < level.maxActive);
                    if (want)
                    {
                        if (textures.load(slot, b.detailPath[l]) && !on)
                        {
                            ++active;
                        }
                    }
                    else if (on && textures.release(slot))
                    {
                        --active;
                    }
                }
            }
        }

        void selectLod(FlightState& s) const
        {
            for (size_t i = 0; i < blocks.size(); ++i)
            {
                const float d = distanceTo(blocks[i], s.position);
                uint64_t& word = s.nearMask[i / 64];
                const uint64_t bit = uint64_t(1) << (i % 64);
                const bool wasNear = (word & bit) != 0;
                const bool isNear = wasNear ? (d < nearLeave) : (d < nearEnter);
                word = isNear ? (word | bit) : (word & ~bit);
            }
        }

        // Jeden krok logiky: rozhlizeni mysi, pohyb s plynulym rozjezdem a
        // dojezdem, kolecko meni zakladni rychlost.
        void update(FlightState& s, Host::LogicStep& step) const
        {
            const Input::Keyboard& keys = step.input.keyboard;
            const Input::Mouse& mouse = step.input.mouse;

            if (keys.wasPressed(Input::KeyMap::KEY_ESC))
            {
                step.requestQuit();
            }

            // cas dne
            if (keys.wasPressed(Input::KeyMap::KEY_T))
            {
                s.timePaused = !s.timePaused;
            }
            if (keys.wasPressed(Input::KeyMap::KEY_L))
            {
                s.qualityView = !s.qualityView;
            }
            if (keys.wasPressed(Input::KeyMap::KEY_F))
            {
                s.fog = static_cast<FlightState::Fog>((int(s.fog) + 1) % int(FlightState::Fog::Count));
            }
            if (keys.wasPressed(Input::KeyMap::KEY_K))
            {
                s.earthCurved = !s.earthCurved;
            }

            // lom svetla; vypise se az po pusteni klavesy, ne kazdy krok
            bool refractionKeyDown = false;
            for (const auto& [key, sign] : { std::pair{ Input::KeyMap::KEY_N, -1.0f }, std::pair{ Input::KeyMap::KEY_M, 1.0f } })
            {
                if (keys.wasPressed(key))
                {
                    s.refraction += sign * 0.01f;
                    s.refractionKeyHeld = 0.0f;
                }
                else if (keys.isDown(key) && s.refractionKeyHeld >= kHoldDelay)
                {
                    s.refraction += sign * 0.2f * step.dt;
                }
                s.refraction = std::clamp(s.refraction, 0.0f, 1.0f);
                refractionKeyDown = refractionKeyDown || keys.isDown(key);
                if (keys.wasReleased(key))
                {
                    Core::Log::info("Tatry: lom svetla %.2f - na 50 km klesne teren o %.0f m%s", double(s.refraction),
                        double(earthBend(kEarthRadiusMeters, s.refraction)) * 50000.0 * 50000.0,
                        s.earthCurved ? "" : " (zakriveni je vypnute, K)");
                }
            }
            s.refractionKeyHeld = refractionKeyDown ? s.refractionKeyHeld + step.dt : 0.0f;

            // rucni posun casu: zaroven cas zastavi
            const double before = s.timeHours;
            bool timeKeyDown = false;
            for (const auto& [a, b, sign] : { std::tuple{ Input::KeyMap::KEY_NUM4, Input::KeyMap::KEY_LEFT, -1.0 },
                                              std::tuple{ Input::KeyMap::KEY_NUM6, Input::KeyMap::KEY_RIGHT, 1.0 } })
            {
                if (keys.wasPressed(a) || keys.wasPressed(b))
                {
                    s.timeHours += sign * (10.0 / 60.0);               // stisk: 10 minut
                    s.timePaused = true;
                    s.timeKeyHeld = 0.0f;
                }
                else if (keys.isDown(a) || keys.isDown(b))
                {
                    if (s.timeKeyHeld >= kHoldDelay)
                    {
                        s.timeHours += sign * 2.0 * double(step.dt); // drzeni: 2 h za sekundu
                    }
                }
                timeKeyDown = timeKeyDown || keys.isDown(a) || keys.isDown(b);
            }
            s.timeKeyHeld = timeKeyDown ? s.timeKeyHeld + step.dt : 0.0f;
            if (keys.wasPressed(Input::KeyMap::KEY_O))
            {
                s.hoursPerSecond = std::max(s.hoursPerSecond * 0.5f, 1.0f / 3600.0f);
            }
            if (keys.wasPressed(Input::KeyMap::KEY_P))
            {
                s.hoursPerSecond = std::min(s.hoursPerSecond * 2.0f, 2.0f);
            }
            if (!s.timePaused)
            {
                s.timeHours += double(s.hoursPerSecond) * double(step.dt);
            }
            if (std::floor(s.timeHours) != std::floor(before))
            {
                const SunPosition sun = sunPosition(kLatitudeDeg, dayOfYear, s.timeHours);
                double hour = std::fmod(std::floor(std::max(s.timeHours, before)), 24.0);
                if (hour < 0.0)
                {
                    hour += 24.0;
                }
                Core::Log::info("Tatry: %02d:00, slunce %.0f st. nad obzorem, azimut %.0f st.",
                    int(hour), Math::rad2deg(sun.elevation), Math::rad2deg(sun.azimuth));
            }

            constexpr float kRadiansPerCount = 0.0022f;
            if (mouse.isLocked())
            {
                s.yaw += static_cast<float>(mouse.motionX()) * kRadiansPerCount;
                s.pitch -= static_cast<float>(mouse.motionY()) * kRadiansPerCount;
                s.pitch = std::clamp(s.pitch, -1.55f, 1.55f);
            }

            // zakladni rychlost: kolecko, + a -
            float speedFactor = std::pow(1.25f, mouse.wheel());
            bool speedKeyDown = false;
            for (const auto& [key, sign] : { std::pair{ Input::KeyMap::KEY_PLUS, 1.0f }, std::pair{ Input::KeyMap::KEY_MINUS, -1.0f } })
            {
                if (keys.wasPressed(key))
                {
                    speedFactor *= std::pow(1.25f, sign);                                   // stisk: o krok
                    s.speedKeyHeld = 0.0f;
                }
                else if (keys.isDown(key) && s.speedKeyHeld >= kHoldDelay)
                {
                    speedFactor *= std::pow(2.0f, sign * step.dt);                          // drzeni: plynule
                }
                speedKeyDown = speedKeyDown || keys.isDown(key);
            }
            s.speedKeyHeld = speedKeyDown ? s.speedKeyHeld + step.dt : 0.0f;
            s.baseSpeed = std::clamp(s.baseSpeed * speedFactor, 10.0f, 3000.0f);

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
            clampAboveGround(s.position);

            selectLod(s);
            selectDetail(s, step.textures);
        }

        void buildDrawList(Render::DrawList& out, const FlightState& s, const Render::FrameInfo& frame) const
        {
            const Vec4 target = s.position + forwardOf(s.yaw, s.pitch);
            const Geometry::Camera camera(s.position, target, Vec4(0.0f, 1.0f, 0.0f, 0.0f),
                Math::deg2rad(kFovDeg), kNear, kFar);

            const Mtx4 view = camera.calculateViewMatrix();
            const Mtx4 proj = Mtx4::Perspective(camera.fovRad, frame.viewport.computeAspectRatio(), kNear, kFar);

            out.setFramebuffer(frame.framebuffer);
            out.setDepthbuffer(frame.depthbuffer);
            out.setView(view);
            out.setProjection(proj);
            out.setViewport(frame.viewport);
            const SunPosition sun = sunPosition(kLatitudeDeg, dayOfYear, s.timeHours);
            const Core::Color sky = skyColor(Math::rad2deg(sun.elevation));
            out.clear(sky);
            // zakriveni Zeme (svet je v metrech) pro vrcholy i vysku mlhy
            const float bend = s.earthCurved ? earthBend(kEarthRadiusMeters, s.refraction) : 0.0f;
            out.setVertexParams<VertexEarthCurvature>({ bend });
            // barva oblohy, jinak by vzdaleny teren koncil viditelnou hranou
            if (s.fog == FlightState::Fog::Distance)
            {
                out.setFog(sky, kHazeDensity);
            }
            if (s.fog == FlightState::Fog::Valley)
            {
                out.setHeightFog(sky, kValleyFogDensity, kValleyFogBase, kValleyFogFalloff, bend);
            }
            out.setDebugTint(s.qualityView);
            // slunce pod obzorem sviti zespodu - teren pak dostane jen ambient (noc)
            out.setLight(sunDirection(sun), ambientLight(Math::rad2deg(sun.elevation)));

            const Mtx4 world = Mtx4::Identity();
            for (size_t i = 0; i < blocks.size(); ++i)
            {
                const Block& b = blocks[i];
                const bool nearMesh = b.instanceFar.mesh == Assets::MESH_HANDLE_INVALID
                    || (s.nearMask[i / 64] & (uint64_t(1) << (i % 64))) != 0;
                out.drawMesh(world, nearMesh ? b.instance : b.instanceFar);
            }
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

        FlightGame game;
        game.dataDir = kDefaultData;
        game.dataDirFar = kDefaultDataFar;
        Host::BackendRequest backend = Host::BackendRequest::Auto;
        Host::Settings settings;
        bool farGiven = false;

        // --data <slozka>, --data-far <slozka>, --lod-blizko <m>, --den <1..365>,
        // --stats (trojuhelniky v titulku), --telemetrie [soubor.csv] (telemetrie snimku a kroku logiky),
        // --lod-debug (pohled kvality textur),
        // --bez-vsync (mereni: snimky bez vazby na obrazovku),
        // --backend auto|dib|cuda|opengl|d3d12 (verifier-gui -Backend), --present auto|gdi|d3d11|d3d12
        for (int i = 1; i < argc; ++i)
        {
            const std::string arg = args[i];
            if (arg == "--stats")
            {
                settings.render.triangleStats = true;
                continue;
            }
            if (arg == "--telemetrie")   // souhrn 1x za s a zaseky do vypisu; volitelne soubor CSV
            {
                settings.render.telemetry = true;
                if (i + 1 < argc && args[i + 1][0] != '-')
                {
                    settings.render.telemetryCsv = args[++i];
                }
                continue;
            }
            // mereni: snimky bez vazby na obrazovku a bez stropu (jinak FPS
            // skacou po celych podilech obnovovaci frekvence)
            if (arg == "--bez-vsync")
            {
                settings.render.vsync = false;
                settings.render.fpsLimit = 0;
                continue;
            }
            if (arg == "--lod-debug")
            {
                game.lodDebugAtStart = true;
                continue;
            }
            if ((arg == "--data" || arg == "--data-far" || arg == "--backend" || arg == "--present" || arg == "--den" || arg == "--lod-blizko") && i + 1 >= argc)
            {
                throw std::runtime_error("prepinac " + arg + " potrebuje hodnotu");
            }
            if (arg == "--data")
            {
                // jen --data = jedna uroven (vzdalenou lze pridat --data-far)
                game.dataDir = args[++i];
                if (!farGiven)
                {
                    game.dataDirFar.clear();
                }
            }
            else if (arg == "--data-far")
            {
                game.dataDirFar = args[++i];
                farGiven = true;
            }
            else if (arg == "--backend" || arg == "--present")
            {
                Host::applyHostOption(arg, args[++i], backend, settings.presenter);
            }
            else if (arg == "--lod-blizko")
            {
                const float meters = float(std::atof(args[++i].c_str()));
                if (!(meters > 0.0f))
                {
                    throw std::runtime_error(std::string("--lod-blizko: '") + args[i] + "' neni kladna vzdalenost v metrech");
                }
                game.nearEnter = meters;
                game.nearLeave = meters * 1.4f;
            }
            else if (arg == "--den")
            {
                const int day = std::atoi(args[++i].c_str());
                if (day < 1 || day > 365)
                {
                    throw std::runtime_error(std::string("--den: '") + args[i] + "' neni den v roce 1..365");
                }
                game.dayOfYear = day;
            }
            else
            {
                throw std::runtime_error("neznamy prepinac: " + arg + " (znam --data, --data-far, --lod-blizko, --den, --stats, --telemetrie, --lod-debug, --bez-vsync, "
                                         + std::string(Host::kHostOptionsHelp) + ")");
            }
        }

        settings.width = 1280;
        settings.height = 720;
        settings.title = "Tatry";
        settings.mouseLook = true;

        Host::runWithBackend(game, settings, backend);
    }
    catch (const std::exception& error)
    {
        return Platform::reportFatalError(error.what(), "Tatry");
    }
    catch (...)
    {
        return Platform::reportFatalError("neznama chyba (vyjimka, ktera neni std::exception)", "Tatry");
    }

    return 0;
}
