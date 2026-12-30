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
#include <cstdlib>
#include <cmath>
#include <cstddef>
#include <exception>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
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
        float enter;          // m
        float leave;          // m
        uint32_t maxActive;   // kusu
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
    constexpr size_t kDetailLevelCount = std::size(kDetailLevels);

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
        enum class Fog : uint8_t { Distance, Valley, None, Count };   // opar v dalce, mlha v udolich
        Fog fog = Fog::Distance;    // mlha (F)
        float refraction = kStandardRefraction;   // lom svetla (N, M)
        float refractionKeyHeld = 0.0f;

        friend FlightState Slerp(const FlightState& a, const FlightState& b, float t)
        {
            FlightState result = b;   // nearMask zustava z b
            result.position = Lerp(a.position, b.position, t);
            // uhly se meni po malych krocich a yaw se nezalamuje (zadny skok o 2 pi)
            result.yaw = a.yaw + (b.yaw - a.yaw) * t;
            result.pitch = a.pitch + (b.pitch - a.pitch) * t;
            result.timeHours = a.timeHours + (b.timeHours - a.timeHours) * double(t);
            result.refraction = a.refraction + (b.refraction - a.refraction) * t;
            return result;
        }
    };

    Vec4 forwardOf(float yaw, float pitch)
    {
        const float horizontal = std::cos(pitch);
        return Vec4(std::sin(yaw) * horizontal, std::sin(pitch), -std::cos(yaw) * horizontal, 0.0f);
    }

    Vec4 rightOf(float yaw)
    {
        return Vec4(std::cos(yaw), 0.0f, std::sin(yaw), 0.0f);
    }

    const Vec4 kUp(0.0f, 1.0f, 0.0f, 0.0f);

    // hruba vyskova mrizka (max. vyska v bunce), radek 0 = sever
    struct HeightGrid
    {
        int cols = 0;
        int rows = 0;
        float step = 1.0f;   // m mezi radky i sloupci
        float left = 0.0f;   // x prvniho sloupce
        float top = 0.0f;    // z prvniho radku
        std::vector<float> heights;

        // nejvyssi teren v okoli bodu (x, z); mimo mrizku NaN
        float maxAround(float x, float z) const
        {
            if (cols == 0)
            {
                return NAN;
            }
            const int column = static_cast<int>(std::floor((x - left) / step));
            const int row = static_cast<int>(std::floor((z - top) / step));
            if (column < 0 || row < 0 || column >= cols || row >= rows)
            {
                return NAN;
            }
            const int firstColumn = std::max(column - 1, 0);
            const int lastColumn = std::min(column + 1, cols - 1);
            const int firstRow = std::max(row - 1, 0);
            const int lastRow = std::min(row + 1, rows - 1);
            float highest = -1e9f;
            for (int r = firstRow; r <= lastRow; ++r)
            {
                for (int c = firstColumn; c <= lastColumn; ++c)
                {
                    highest = std::max(highest, heights[static_cast<size_t>(r) * cols + c]);
                }
            }
            return highest;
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

        // obalka ve svete; dokud ji zadna sit nerozsiri, je obracena (prazdna)
        Vec4 boundsMin{ 1e30f, 1e30f, 1e30f, 1.0f };
        Vec4 boundsMax{ -1e30f, -1e30f, -1e30f, 1.0f };

        void extendBounds(const Vec4& lowest, const Vec4& highest)
        {
            boundsMin.x = std::min(boundsMin.x, lowest.x);
            boundsMin.y = std::min(boundsMin.y, lowest.y);
            boundsMin.z = std::min(boundsMin.z, lowest.z);
            boundsMax.x = std::max(boundsMax.x, highest.x);
            boundsMax.y = std::max(boundsMax.y, highest.y);
            boundsMax.z = std::max(boundsMax.z, highest.z);
        }

        // vzdalenost bodu od nejblizsiho mista obalky, uvnitr 0
        float distanceTo(const Vec4& point) const
        {
            const float dx = std::max({ boundsMin.x - point.x, 0.0f, point.x - boundsMax.x });
            const float dy = std::max({ boundsMin.y - point.y, 0.0f, point.y - boundsMax.y });
            const float dz = std::max({ boundsMin.z - point.z, 0.0f, point.z - boundsMax.z });
            return std::sqrt(dx * dx + dy * dy + dz * dz);
        }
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
        const double latitude = latitudeDeg * kPi / 180.0;
        const double yearAngle = 2.0 * kPi / 365.0 * (dayOfYear + 10);
        const double declination = -23.44 * kPi / 180.0 * std::cos(yearAngle);
        double hourOfDay = std::fmod(solarHours, 24.0);
        if (hourOfDay < 0.0)
        {
            hourOfDay += 24.0;
        }
        const double hourAngle = (hourOfDay - 12.0) * 15.0 * kPi / 180.0;   // rano zaporny

        const double sinElevation = std::sin(latitude) * std::sin(declination)
            + std::cos(latitude) * std::cos(declination) * std::cos(hourAngle);
        SunPosition sun;
        sun.elevation = std::asin(std::clamp(sinElevation, -1.0, 1.0));
        // azimut od severu: rano (hourAngle < 0) na vychode, v poledne na jihu
        const double east = -std::sin(hourAngle);
        const double north = std::tan(declination) * std::cos(latitude) - std::sin(latitude) * std::cos(hourAngle);
        sun.azimuth = std::atan2(east, north);
        if (sun.azimuth < 0.0)
        {
            sun.azimuth += 2.0 * kPi;
        }
        return sun;
    }

    // Smer KE slunci v osach sceny (X vychod mrizky, Y nahoru, Z jih mrizky).
    // Mrizka S-JTSK je v Tatrach proti skutecnemu severu natocena: skutecny
    // sever lezi 3,58 st. od severu mrizky smerem na vychod.
    Vec4 sunDirection(const SunPosition& sun)
    {
        constexpr double kConvergence = Math::deg2rad(3.58);
        const double horizontal = std::cos(sun.elevation);
        const double north = std::cos(sun.azimuth) * horizontal;   // slozka ke skutecnemu severu
        const double east = std::sin(sun.azimuth) * horizontal;    // slozka ke skutecnemu vychodu
        // skutecny sever = (sin k, 0, -cos k), skutecny vychod = (cos k, 0, sin k)
        const double x = north * std::sin(kConvergence) + east * std::cos(kConvergence);
        const double y = std::sin(sun.elevation);
        const double z = -north * std::cos(kConvergence) + east * std::sin(kConvergence);
        return Vec4(float(x), float(y), float(z), 0.0f);
    }

    // Ambientni svetlo podle vysky slunce (stupne): ve dne rozptylene svetlo z
    // oblohy prosviti i stiny (0,45), v noci jen 0,2 (vychozi enginu);
    // plynuly prechod mezi 0 a 20 stupni.
    float ambientLight(double elevationDeg)
    {
        constexpr double kNight = 0.2;
        constexpr double kDay = 0.45;
        const double part = std::clamp(elevationDeg / 20.0, 0.0, 1.0);
        const double smoothPart = part * part * (3.0 - 2.0 * part);
        return float(kNight + smoothPart * (kDay - kNight));
    }

    // Barva oblohy podle vysky slunce (stupne): den, zlata hodinka, soumrak, noc.
    Core::Color skyColor(double elevationDeg)
    {
        struct Key
        {
            double elevation;   // stupne
            float r;
            float g;
            float b;

            Core::Color color() const
            {
                return Core::Color(uint8_t(r), uint8_t(g), uint8_t(b));
            }
        };
        static constexpr Key kKeys[] = {
            { -12.0,  10.0f,  12.0f,  28.0f },  // noc
            {  -4.0,  45.0f,  50.0f,  95.0f },  // soumrak
            {   0.0, 225.0f, 135.0f,  90.0f },  // vychod / zapad
            {   8.0, 220.0f, 190.0f, 150.0f },  // zlata hodinka
            {  20.0, 150.0f, 185.0f, 225.0f },  // den
        };
        const Key& lowest = kKeys[0];
        if (elevationDeg <= lowest.elevation)
        {
            return lowest.color();
        }
        for (size_t i = 1; i < std::size(kKeys); ++i)
        {
            const Key& below = kKeys[i - 1];
            const Key& above = kKeys[i];
            if (elevationDeg <= above.elevation)
            {
                const float t = float((elevationDeg - below.elevation) / (above.elevation - below.elevation));
                const Key between{
                    .elevation = elevationDeg,
                    .r = below.r + (above.r - below.r) * t,
                    .g = below.g + (above.g - below.g) * t,
                    .b = below.b + (above.b - below.b) * t,
                };
                return between.color();
            }
        }
        return std::end(kKeys)[-1].color();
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

        // ramec snimku (10 prikazu vcetne svetla, zakriveni a mlhy, s rezervou
        // 16) a na kazdy kus mesh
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

            std::string line;
            while (std::getline(list, line))
            {
                std::istringstream in(line);
                std::string keyword;
                std::string name;
                in >> keyword >> name;
                if (keyword == "block")
                {
                    blocks.push_back(loadBlock(context, name, farDir));
                }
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

        // Nacte kus: textury, material a site obou urovni (farDir prazdny = jen blizka).
        static Block loadBlock(Host::SetupContext& context, const std::string& name, const std::string& farDir)
        {
            Block block;
            const Assets::MaterialHandle material = context.resources.materialRegister({
                .shader = Assets::FragmentShaderId::TexturedLit,
                .texture = registerTextures(context, name, block),
                .vertexShader = &Assets::kVertexProgram<VertexEarthCurvature>,
            });
            block.instance = loadLevel(context, name, block, material);
            // vzdalena uroven: tytez kusy (jmena), stejny material i UV 0..1
            if (!farDir.empty())
            {
                block.instanceFar = loadLevel(context, farDir + "/" + name, block, material);
            }
            return block;
        }

        // Zakladni textura je vzdy v backendu. Kvalitnejsi (tools/ortho_detail.py
        // v terrainviews) jsou jen mista, kazde s predchozi urovni jako
        // nahradni; nacitaji se az za letu. Vraci nejlepsi, kterou kus ma:
        // dokud neni v backendu, kresli engine sam nahradni z retezu.
        static Assets::TextureHandle registerTextures(Host::SetupContext& context, const std::string& name,
            Block& block)
        {
            Assets::AssetLoader& assets = context.assets;
            std::string baseFile = name + kBaseSuffix + ".jpg";
            if (!assets.exists(baseFile))
            {
                baseFile = name + ".jpg";
            }
            Assets::TextureHandle best = assets.texture(baseFile);
            context.resources.textureSetDebugTint(best, kBaseTint);
            for (size_t level = 0; level < kDetailLevelCount; ++level)
            {
                const std::string file = name + kDetailLevels[level].suffix + ".jpg";
                if (file == baseFile || !assets.exists(file))
                {
                    continue;
                }
                best = context.resources.textureRegisterStreamed(best);
                context.resources.textureSetDebugTint(best, kDetailTints[level]);
                block.detail[level] = best;
                block.detailPath[level] = assets.path(file);
            }
            return best;
        }

        // Nacte sit kusu, rozsiri jeho obalku a slozi instanci. path = slozka a
        // jmeno bez pripony; .glmesh (binarni, jen se precte) ma prednost pred
        // .obj (parsovani textu je v Debugu radove pomalejsi).
        static Assets::MeshInstance loadLevel(Host::SetupContext& context, const std::string& path, Block& block,
            Assets::MaterialHandle material)
        {
            const std::string binaryFile = path + ".glmesh";
            const std::string file = context.assets.exists(binaryFile) ? binaryFile : path + ".obj";
            const Assets::MeshHandle mesh = context.assets.mesh(file);
            const Geometry::MeshBounds& bounds = context.resources.meshBounds(mesh);
            if (bounds.bounded)   // prazdna sit obalku nema
            {
                block.extendBounds(bounds.min, bounds.max);
            }
            return Assets::MeshInstance{
                .mesh = mesh,
                .color = Core::Color(255, 255, 255),   // jen kdyby textura chybela
                .material = material,
            };
        }

        void loadGround(const std::string& path)
        {
            std::ifstream file(Core::pathFromUtf8(path));
            if (!file)
            {
                Core::Log::warning("Tatry: chybi %s - kamera nebude hlidat teren", path.c_str());
                return;
            }
            std::string line;
            while (std::getline(file, line))
            {
                if (line.rfind("grid", 0) != 0)
                {
                    continue;
                }
                std::istringstream in(line.substr(4));
                in >> ground.cols >> ground.rows >> ground.step >> ground.left >> ground.top;
                break;
            }
            const size_t expectedCount = static_cast<size_t>(ground.cols) * ground.rows;
            ground.heights.reserve(expectedCount);
            float height = 0.0f;
            while (file >> height)
            {
                ground.heights.push_back(height);
            }
            const bool validHeader = ground.cols > 0 && ground.rows > 0 && ground.step > 0.0f;
            if (!validHeader || ground.heights.size() != expectedCount)
            {
                ground = HeightGrid{};
                throw std::runtime_error("Tatry: " + path + " ma neplatnou hlavicku nebo jiny pocet vysek, nez rika");
            }
        }

        void clampAboveGround(Vec4& position) const
        {
            const float highest = ground.maxAround(position.x, position.z);   // NaN = mimo mrizku
            if (!std::isnan(highest) && position.y < highest + kClearance)
            {
                position.y = highest + kClearance;
            }
        }

        // Kvalitnejsi textury po kusech a urovnich: kazdy krok rekne
        // streamingu, co chce - blizke kusy load, vzdalene release (s hysterezi
        // podle toho, zda o texturu uz zada, a se stropem urovne). Opakovany
        // load streaming odfiltruje; neprijaty pozadavek (plna fronta, odstup
        // po selhani) se sam zopakuje v dalsim kroku. Co je v backendu, hra
        // nevi a nemusi - do te doby engine kresli nahradni texturu.
        void selectDetail(const Vec4& camera, Render::TextureStreaming& textures) const
        {
            for (size_t level = 0; level < kDetailLevelCount; ++level)
            {
                selectDetailLevel(level, camera, textures);
            }
        }

        void selectDetailLevel(size_t levelIndex, const Vec4& camera, Render::TextureStreaming& textures) const
        {
            const DetailLevel& level = kDetailLevels[levelIndex];
            uint32_t active = 0;   // kolik kusu o tuto uroven uz zada
            for (const Block& block : blocks)
            {
                const Assets::TextureHandle slot = block.detail[levelIndex];
                if (slot != Assets::TEXTURE_HANDLE_INVALID && textures.isLoadRequested(slot))
                {
                    ++active;
                }
            }

            for (const Block& block : blocks)
            {
                const Assets::TextureHandle slot = block.detail[levelIndex];
                if (slot == Assets::TEXTURE_HANDLE_INVALID)
                {
                    continue;
                }
                const float distance = block.distanceTo(camera);
                const bool requested = textures.isLoadRequested(slot);
                const bool wanted = requested
                    ? distance < level.leave
                    : distance < level.enter && active < level.maxActive;
                if (wanted)
                {
                    const bool accepted = textures.load(slot, block.detailPath[levelIndex]);
                    if (accepted && !requested)
                    {
                        ++active;
                    }
                }
                else if (requested && textures.release(slot))
                {
                    --active;
                }
            }
        }

        // Uroven detailu po kusech podle vzdalenosti kamery od obalky kusu, s
        // hysterezi (blizka pod nearEnter, zpet na vzdalenou az nad nearLeave).
        void selectLod(FlightState& state) const
        {
            for (size_t i = 0; i < blocks.size(); ++i)
            {
                const float distance = blocks[i].distanceTo(state.position);
                const bool wasNear = isNearLevel(state, i);
                const bool isNear = distance < (wasNear ? nearLeave : nearEnter);
                uint64_t& word = state.nearMask[i / 64];
                const uint64_t bit = uint64_t(1) << (i % 64);
                word = isNear ? (word | bit) : (word & ~bit);
            }
        }

        static bool isNearLevel(const FlightState& state, size_t blockIndex)
        {
            const uint64_t bit = uint64_t(1) << (blockIndex % 64);
            return (state.nearMask[blockIndex / 64] & bit) != 0;
        }

        // Jeden krok logiky: prepinace, cas dne, rozhlizeni mysi a pohyb.
        void update(FlightState& state, Host::LogicStep& step) const
        {
            const Input::Keyboard& keys = step.input.keyboard;
            const Input::Mouse& mouse = step.input.mouse;

            if (keys.wasPressed(Input::KeyMap::KEY_ESC))
            {
                step.requestQuit();
            }
            updateSwitches(state, keys);
            updateRefraction(state, keys, step.dt);
            updateDayTime(state, keys, step.dt);
            lookAround(state, mouse);
            updateBaseSpeed(state, keys, mouse, step.dt);
            move(state, keys, step.dt);
            clampAboveGround(state.position);

            selectLod(state);
            selectDetail(state.position, step.textures);
        }

        static void updateSwitches(FlightState& state, const Input::Keyboard& keys)
        {
            if (keys.wasPressed(Input::KeyMap::KEY_T))
            {
                state.timePaused = !state.timePaused;
            }
            if (keys.wasPressed(Input::KeyMap::KEY_L))
            {
                state.qualityView = !state.qualityView;
            }
            if (keys.wasPressed(Input::KeyMap::KEY_F))
            {
                const int next = (int(state.fog) + 1) % int(FlightState::Fog::Count);
                state.fog = static_cast<FlightState::Fog>(next);
            }
            if (keys.wasPressed(Input::KeyMap::KEY_K))
            {
                state.earthCurved = !state.earthCurved;
            }
        }

        // ---- klavesy, ktere neco meni po krocich a pri drzeni plynule ----

        // lom svetla: N mene, M vice
        static void updateRefraction(FlightState& state, const Input::Keyboard& keys, float dt)
        {
            changeRefraction(state, keys, Input::KeyMap::KEY_N, -1.0f, dt);
            changeRefraction(state, keys, Input::KeyMap::KEY_M, 1.0f, dt);
            const bool anyDown = keys.isDown(Input::KeyMap::KEY_N) || keys.isDown(Input::KeyMap::KEY_M);
            state.refractionKeyHeld = anyDown ? state.refractionKeyHeld + dt : 0.0f;
        }

        static void changeRefraction(FlightState& state, const Input::Keyboard& keys, Input::KeyMap key, float sign,
            float dt)
        {
            if (keys.wasPressed(key))
            {
                state.refraction += sign * 0.01f;
                state.refractionKeyHeld = 0.0f;
            }
            else if (keys.isDown(key) && state.refractionKeyHeld >= kHoldDelay)
            {
                state.refraction += sign * 0.2f * dt;
            }
            state.refraction = std::clamp(state.refraction, 0.0f, 1.0f);

            // vypise se az po pusteni klavesy, ne kazdy krok
            if (keys.wasReleased(key))
            {
                constexpr double kDistance = 50000.0;   // m
                const double bend = double(earthBend(kEarthRadiusMeters, state.refraction));
                Core::Log::info("Tatry: lom svetla %.2f - na 50 km klesne teren o %.0f m%s",
                    double(state.refraction), bend * kDistance * kDistance,
                    state.earthCurved ? "" : " (zakriveni je vypnute, K)");
            }
        }

        // cas dne: plyne sam (T zastavi, O a P zpomali a zrychli), nebo ho posune klavesa
        void updateDayTime(FlightState& state, const Input::Keyboard& keys, float dt) const
        {
            const double before = state.timeHours;
            using Input::KeyMap;
            const bool backDown = shiftDayTime(state, keys, KeyMap::KEY_NUM4, KeyMap::KEY_LEFT, -1.0, dt);
            const bool forwardDown = shiftDayTime(state, keys, KeyMap::KEY_NUM6, KeyMap::KEY_RIGHT, 1.0, dt);
            state.timeKeyHeld = backDown || forwardDown ? state.timeKeyHeld + dt : 0.0f;

            if (keys.wasPressed(Input::KeyMap::KEY_O))
            {
                state.hoursPerSecond = std::max(state.hoursPerSecond * 0.5f, 1.0f / 3600.0f);
            }
            if (keys.wasPressed(Input::KeyMap::KEY_P))
            {
                state.hoursPerSecond = std::min(state.hoursPerSecond * 2.0f, 2.0f);
            }
            if (!state.timePaused)
            {
                state.timeHours += double(state.hoursPerSecond) * double(dt);
            }
            if (std::floor(state.timeHours) != std::floor(before))
            {
                reportSun(before, state.timeHours);
            }
        }

        // Rucni posun casu zaroven cas zastavi. Vraci, zda je nektera ze dvou
        // rovnocennych klaves drzena.
        static bool shiftDayTime(FlightState& state, const Input::Keyboard& keys, Input::KeyMap key,
            Input::KeyMap otherKey, double sign, float dt)
        {
            const bool down = keys.isDown(key) || keys.isDown(otherKey);
            if (keys.wasPressed(key) || keys.wasPressed(otherKey))
            {
                state.timeHours += sign * (10.0 / 60.0);        // stisk: 10 minut
                state.timePaused = true;
                state.timeKeyHeld = 0.0f;
            }
            else if (down && state.timeKeyHeld >= kHoldDelay)
            {
                state.timeHours += sign * 2.0 * double(dt);     // drzeni: 2 h za sekundu
            }
            return down;
        }

        // cas presel pres celou hodinu
        void reportSun(double hoursBefore, double hoursNow) const
        {
            const SunPosition sun = sunPosition(kLatitudeDeg, dayOfYear, hoursNow);
            double hour = std::fmod(std::floor(std::max(hoursNow, hoursBefore)), 24.0);
            if (hour < 0.0)
            {
                hour += 24.0;
            }
            Core::Log::info("Tatry: %02d:00, slunce %.0f st. nad obzorem, azimut %.0f st.",
                int(hour), Math::rad2deg(sun.elevation), Math::rad2deg(sun.azimuth));
        }

        // zakladni rychlost: kolecko, + a -
        static void updateBaseSpeed(FlightState& state, const Input::Keyboard& keys, const Input::Mouse& mouse,
            float dt)
        {
            float factor = std::pow(1.25f, mouse.wheel());
            factor *= speedFactor(state, keys, Input::KeyMap::KEY_PLUS, 1.0f, dt);
            factor *= speedFactor(state, keys, Input::KeyMap::KEY_MINUS, -1.0f, dt);
            const bool anyDown = keys.isDown(Input::KeyMap::KEY_PLUS) || keys.isDown(Input::KeyMap::KEY_MINUS);
            state.speedKeyHeld = anyDown ? state.speedKeyHeld + dt : 0.0f;
            state.baseSpeed = std::clamp(state.baseSpeed * factor, 10.0f, 3000.0f);
        }

        // kolikrat jedna klavesa v tomto kroku zmeni rychlost
        static float speedFactor(FlightState& state, const Input::Keyboard& keys, Input::KeyMap key, float sign,
            float dt)
        {
            if (keys.wasPressed(key))
            {
                state.speedKeyHeld = 0.0f;
                return std::pow(1.25f, sign);        // stisk: o krok
            }
            if (keys.isDown(key) && state.speedKeyHeld >= kHoldDelay)
            {
                return std::pow(2.0f, sign * dt);    // drzeni: plynule
            }
            return 1.0f;
        }

        // ---- pohyb ----

        static void lookAround(FlightState& state, const Input::Mouse& mouse)
        {
            constexpr float kRadiansPerCount = 0.0022f;
            constexpr float kMaxPitch = 1.55f;   // kousek pred kolmym pohledem
            if (!mouse.isLocked())
            {
                return;
            }
            state.yaw += static_cast<float>(mouse.motionX()) * kRadiansPerCount;
            state.pitch -= static_cast<float>(mouse.motionY()) * kRadiansPerCount;
            state.pitch = std::clamp(state.pitch, -kMaxPitch, kMaxPitch);
        }

        // kam klavesy posilaji kameru; delka nic neznamena, 0 = stat
        static Vec4 wantedDirection(const FlightState& state, const Input::Keyboard& keys)
        {
            const Vec4 forward = forwardOf(state.yaw, state.pitch);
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

        // Pohyb s plynulym rozjezdem a dojezdem.
        static void move(FlightState& state, const Input::Keyboard& keys, float dt)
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

            const Vec4 direction = wantedDirection(state, keys);
            const float length = direction.length();
            const bool moving = length > 1e-4f;
            const Vec4 wantedVelocity = moving ? direction * (speed / length) : Vec4(0.0f, 0.0f, 0.0f, 0.0f);

            // rozjezd i dojezd s casovou konstantou ~0,15 s, nezavisle na kroku
            constexpr float kTau = 0.15f;
            const float approach = 1.0f - std::exp(-dt / kTau);
            state.velocity = state.velocity + (wantedVelocity - state.velocity) * approach;
            state.velocity.w = 0.0f;

            state.position = state.position + state.velocity * dt;
            state.position.w = 1.0f;
        }

        void buildDrawList(Render::DrawList& out, const FlightState& state, const Render::FrameInfo& frame) const
        {
            const Vec4 target = state.position + forwardOf(state.yaw, state.pitch);
            const Geometry::Camera camera(state.position, target, kUp, Math::deg2rad(kFovDeg), kNear, kFar);

            out.setFramebuffer(frame.framebuffer);
            out.setDepthbuffer(frame.depthbuffer);
            out.setView(camera.calculateViewMatrix());
            out.setProjection(Mtx4::Perspective(camera.fovRad, frame.viewport.computeAspectRatio(), kNear, kFar));
            out.setViewport(frame.viewport);

            const SunPosition sun = sunPosition(kLatitudeDeg, dayOfYear, state.timeHours);
            const double sunElevationDeg = Math::rad2deg(sun.elevation);
            const Core::Color sky = skyColor(sunElevationDeg);
            out.clear(sky);
            // zakriveni Zeme (svet je v metrech) pro vrcholy i vysku mlhy
            const float bend = state.earthCurved ? earthBend(kEarthRadiusMeters, state.refraction) : 0.0f;
            out.setVertexParams<VertexEarthCurvature>({ .bend = bend });
            // barva oblohy, jinak by vzdaleny teren koncil viditelnou hranou
            if (state.fog == FlightState::Fog::Distance)
            {
                out.setFog(sky, kHazeDensity);
            }
            if (state.fog == FlightState::Fog::Valley)
            {
                out.setHeightFog(sky, kValleyFogDensity, kValleyFogBase, kValleyFogFalloff, bend);
            }
            out.setDebugTint(state.qualityView);
            // slunce pod obzorem sviti zespodu - teren pak dostane jen ambient (noc)
            out.setLight(sunDirection(sun), ambientLight(sunElevationDeg));

            for (size_t i = 0; i < blocks.size(); ++i)
            {
                const Block& block = blocks[i];
                const bool onlyOneLevel = block.instanceFar.mesh == Assets::MESH_HANDLE_INVALID;
                const bool useNear = onlyOneLevel || isNearLevel(state, i);
                out.drawMesh(Mtx4::Identity(), useNear ? block.instance : block.instanceFar);
            }
        }
    };

    // ---- prikazova radka ----

    struct Options
    {
        FlightGame game;
        Host::BackendRequest backend = Host::BackendRequest::Auto;
        Host::Settings settings;
    };

    // Prepinace jsou popsane na zacatku souboru; args[0] je program.
    void parseArguments(const std::vector<std::string>& args, Options& options)
    {
        FlightGame& game = options.game;
        Host::Settings& settings = options.settings;
        bool farGiven = false;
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
                // jen --data = jedna uroven (vzdalenou lze pridat --data-far)
                game.dataDir = nextValue();
                if (!farGiven)
                {
                    game.dataDirFar.clear();
                }
            }
            else if (arg == "--data-far")
            {
                game.dataDirFar = nextValue();
                farGiven = true;
            }
            else if (arg == "--lod-blizko")
            {
                const std::string& text = nextValue();
                const float meters = float(std::atof(text.c_str()));
                if (!(meters > 0.0f))
                {
                    throw std::runtime_error("--lod-blizko: '" + text + "' neni kladna vzdalenost v metrech");
                }
                game.nearEnter = meters;
                game.nearLeave = meters * 1.4f;
            }
            else if (arg == "--den")
            {
                const std::string& text = nextValue();
                const int day = std::atoi(text.c_str());
                if (day < 1 || day > 365)
                {
                    throw std::runtime_error("--den: '" + text + "' neni den v roce 1..365");
                }
                game.dayOfYear = day;
            }
            else if (arg == "--stats")
            {
                settings.render.triangleStats = true;   // trojuhelniky v titulku
            }
            else if (arg == "--telemetrie")
            {
                // souhrn 1x za s a zaseky do vypisu; volitelne soubor CSV
                settings.render.telemetry = true;
                const bool hasFile = i + 1 < args.size() && args[i + 1][0] != '-';
                if (hasFile)
                {
                    settings.render.telemetryCsv = nextValue();
                }
            }
            else if (arg == "--lod-debug")
            {
                game.lodDebugAtStart = true;   // pohled kvality textur
            }
            else if (arg == "--bez-vsync")
            {
                // mereni: snimky bez vazby na obrazovku a bez stropu (jinak
                // FPS skacou po celych podilech obnovovaci frekvence)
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
                    + " (znam --data, --data-far, --lod-blizko, --den, --stats, --telemetrie, --lod-debug, "
                    + "--bez-vsync, "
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
        options.game.dataDir = kDefaultData;
        options.game.dataDirFar = kDefaultDataFar;
        // argumenty v UTF-8 - cesty v enginu jsou UTF-8, argv z main by byl
        // v ANSI kodove strance a cesta s diakritikou by se nenasla
        parseArguments(Platform::commandLineArgumentsUtf8(), options);

        Host::Settings& settings = options.settings;
        settings.width = 1280;
        settings.height = 720;
        settings.title = "Tatry";
        settings.mouseLook = true;

        Host::runWithBackend(options.game, settings, options.backend);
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
