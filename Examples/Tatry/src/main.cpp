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
// vykreslene / odeslane trojuhelniky, --lod-debug zapne ladeni urovni (L).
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
//   L                  ladici pohled dokola: urovne site (vzdalene kusy cervene,
//                      bez textury) -> kvalita textur (4 m/px modre, 2 m/px
//                      tyrkysove, 1 m/px zelene, 0,5 m/px zlute, 0,25 m/px
//                      oranzove - co je
//                      opravdu nahrane) -> vypnuto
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
//     (Settings::mouseLook, Funkce-14) a kolecka (Core::Mouse)
//   - ModelImporter: binarni site .glmesh (GlmeshLoader, Streaming-6), jinak
//     ObjLoader s texturovacimi souradnicemi (vt, Funkce-13)
//   - ImageLoaderWin32 (JPEG), uloziste assetu, draw list, shader TexturedLit
//   - streamovani textur (Streaming-12): mista textureRegisterStreamed s
//     retezem nahradnich textur, step.textures.load / release; na
//     pripravenost se hra nepta
//
// ---------------------------------------------------------------------------
// CO TATRY MUSELY OBEJIT
// ---------------------------------------------------------------------------
//  1. Engine neodrezava cele meshe mimo pohled: bez toho by se kazdy snimek
//     transformovaly vsechny trojuhelniky vsech bloku. Priklad si proto bloky
//     mimo pohledove teleso vyradi sam (cullBlock) - podle obalky bloku.
//  2. Titulek okna prepisuje vykreslovaci smycka statistikami (Engine-7),
//     "Tatry" je videt jen prvni sekundu.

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
#include <filesystem>
#include <fstream>
#include <iostream>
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
#include "ModelImporter.h"
#include "ImageLoaderWin32.h"
#include "Camera.h"
#include "Mathematics.h"
#include "Mtx4.h"
#include "Vec4.h"
#include "Keymap.h"
#include "Input.h"
#include "Log.h"

namespace {

    namespace Assets = GLibpp::Assets;
    namespace Core = GLibpp::Core;
    namespace Geometry = GLibpp::Geometry;
    namespace Host = GLibpp::Host;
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
    // uroven, ktera uz je v zarizeni (retez az k zakladni). Kus dostane misto
    // jen pro urovne, ke kterym soubor existuje. Nacita se, kdyz je kamera
    // blize nez `enter`, pousti nad `leave`; naraz nejvys `maxActive` kusu
    // (pamet i s filtracnimi urovnemi: 1 m/px ~80 MB, 0,5 m/px ~320 MB na kus).
    struct DetailLevel {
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

    enum class DebugView : uint8_t { Off, Lod, Textures, Count };

    // Ladici odstiny kvalit textur (DebugView::Textures): zakladni 4 m/px
    // modra, pak podle kDetailLevels 2 m/px tyrkysova, 1 m/px zelena,
    // 0,5 m/px zluta, 0,25 m/px oranzova. Odstin
    // dava engine podle textury, kterou opravdu kresli (ne podle pozadavku).
    constexpr uint32_t kBaseTint = 0xFF7090FFu;
    constexpr uint32_t kDetailTints[] = { 0xFF60E0E0u, 0xFF70FF70u, 0xFFFFF050u, 0xFFFF9040u };
    static_assert(std::size(kDetailTints) == kDetailLevelCount, "odstin pro kazdou kvalitu");

    // Stav sveta: kamera a jeji rychlost. Kopiruje se pri publikovani i
    // interpolaci, proto zadna halda.
    struct FlightState {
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

        // ladici pohled (klavesa L): vypnuto, urovne site (vzdalene kusy
        // cervene), kvalita textur (kazda kvalita svym odstinem)
        DebugView debugView = DebugView::Off;

        friend FlightState Slerp(const FlightState& a, const FlightState& b, float t)
        {
            FlightState r = b;
            r.position = Lerp(a.position, b.position, t);
            // uhly se meni po malych krocich a yaw se nezalamuje (zadny skok o 2 pi)
            r.yaw = a.yaw + (b.yaw - a.yaw) * t;
            r.pitch = a.pitch + (b.pitch - a.pitch) * t;
            r.timeHours = a.timeHours + (b.timeHours - a.timeHours) * double(t);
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
    struct HeightGrid {
        int cols = 0, rows = 0;
        float step = 1.0f, left = 0.0f, top = 0.0f;
        std::vector<float> heights;

        // nejvyssi teren v okoli bodu (x, z); mimo mrizku NaN
        float maxAround(float x, float z) const
        {
            if (cols == 0) return NAN;
            const int c = static_cast<int>(std::floor((x - left) / step));
            const int r = static_cast<int>(std::floor((z - top) / step));
            if (c < 0 || r < 0 || c >= cols || r >= rows) return NAN;
            float h = -1e9f;
            for (int dr = -1; dr <= 1; ++dr)
                for (int dc = -1; dc <= 1; ++dc) {
                    const int rr = std::clamp(r + dr, 0, rows - 1), cc = std::clamp(c + dc, 0, cols - 1);
                    h = std::max(h, heights[static_cast<size_t>(rr) * cols + cc]);
                }
            return h;
        }
    };

    struct Block {
        Assets::MeshInstanceHandle instance = Assets::MESH_INSTANCE_HANDLE_INVALID;      // blizka (detailni) uroven
        Assets::MeshInstanceHandle instanceFar = Assets::MESH_INSTANCE_HANDLE_INVALID;   // vzdalena; INVALID = jen jedna uroven
        Assets::TextureHandle texture = Assets::TEXTURE_HANDLE_INVALID;       // zakladni (r2), vzdy v zarizeni
        // streamovana mista kvalitnejsich textur (kDetailLevels); INVALID = kus
        // tu uroven nema
        std::array<Assets::TextureHandle, kDetailLevelCount> detail{};
        std::array<std::string, kDetailLevelCount> detailPath;

        // nejlepsi textura, kterou kus ma (engine po retezu dosadi nahranou)
        Assets::TextureHandle bestTexture() const
        {
            for (size_t l = kDetailLevelCount; l-- > 0; )
                if (detail[l] != Assets::TEXTURE_HANDLE_INVALID) return detail[l];
            return texture;
        }
        Vec4 boundsMin{ 0, 0, 0, 1 }, boundsMax{ 0, 0, 0, 1 };
    };

    // Je obalka cela mimo pohledove teleso? Rohy v clip prostoru; blok se
    // vyradi, kdyz jsou vsechny rohy za jednou rovinou (x, y nebo za kamerou).
    bool cullBlock(const Mtx4& viewProj, const Block& b)
    {
        int outside[5] = { 0, 0, 0, 0, 0 };
        for (int i = 0; i < 8; ++i) {
            const Vec4 p((i & 1) ? b.boundsMax.x : b.boundsMin.x,
                         (i & 2) ? b.boundsMax.y : b.boundsMin.y,
                         (i & 4) ? b.boundsMax.z : b.boundsMin.z, 1.0f);
            const Vec4 c = viewProj * p;
            if (c.x < -c.w) ++outside[0];
            if (c.x > c.w) ++outside[1];
            if (c.y < -c.w) ++outside[2];
            if (c.y > c.w) ++outside[3];
            if (c.w <= 0.0f) ++outside[4];
        }
        for (int n : outside) if (n == 8) return true;
        return false;
    }

    // Poloha slunce na obloze: vyska nad obzorem a azimut (od skutecneho
    // severu po smeru hodin), oboji v radianech. Zjednodusene vzorce
    // (deklinace kosinovou aproximaci, elevace a azimut presne):
    // deklinace podle dne v roce, hodinovy uhel z mistniho slunecniho casu
    // (bez casove rovnice - chyba do ~15 minut, na pohled nepodstatna).
    struct SunPosition {
        double elevation = 0.0;
        double azimuth = 0.0;
    };

    SunPosition sunPosition(double latitudeDeg, int dayOfYear, double solarHours)
    {
        constexpr double kPi = 3.14159265358979323846;
        const double phi = latitudeDeg * kPi / 180.0;
        const double decl = -23.44 * kPi / 180.0 * std::cos(2.0 * kPi / 365.0 * (dayOfYear + 10));
        double h = std::fmod(solarHours, 24.0);
        if (h < 0.0) h += 24.0;
        const double H = (h - 12.0) * 15.0 * kPi / 180.0; // hodinovy uhel, rano zaporny

        const double sinEl = std::sin(phi) * std::sin(decl) + std::cos(phi) * std::cos(decl) * std::cos(H);
        SunPosition p;
        p.elevation = std::asin(std::clamp(sinEl, -1.0, 1.0));
        // azimut od severu: rano (H < 0) na vychode, v poledne na jihu
        p.azimuth = std::atan2(-std::sin(H), std::tan(decl) * std::cos(phi) - std::sin(phi) * std::cos(H));
        if (p.azimuth < 0.0) p.azimuth += 2.0 * kPi;
        return p;
    }

    // Smer KE slunci v osach sceny (X vychod mrizky, Y nahoru, Z jih mrizky).
    // Mrizka S-JTSK je v Tatrach proti skutecnemu severu natocena: skutecny
    // sever lezi 3,58 st. od severu mrizky smerem na vychod.
    Vec4 sunDirection(const SunPosition& p)
    {
        constexpr double kConvergence = 3.58 * 3.14159265358979323846 / 180.0;
        const double c = std::cos(p.elevation);
        const double north = std::cos(p.azimuth) * c; // slozka ke skutecnemu severu
        const double east = std::sin(p.azimuth) * c;  // slozka ke skutecnemu vychodu
        // skutecny sever = (sin k, 0, -cos k), skutecny vychod = (cos k, 0, sin k)
        const double x = north * std::sin(kConvergence) + east * std::cos(kConvergence);
        const double z = -north * std::cos(kConvergence) + east * std::sin(kConvergence);
        return Vec4(float(x), float(std::sin(p.elevation)), float(z), 0.0f);
    }

    // Barva oblohy podle vysky slunce (stupne): den, zlata hodinka, soumrak, noc.
    Render::Color skyColor(double elevationDeg)
    {
        struct Key { double el; float r, g, b; };
        static constexpr Key kKeys[] = {
            { -12.0,  10.0f,  12.0f,  28.0f },  // noc
            {  -4.0,  45.0f,  50.0f,  95.0f },  // soumrak
            {   0.0, 225.0f, 135.0f,  90.0f },  // vychod / zapad
            {   8.0, 220.0f, 190.0f, 150.0f },  // zlata hodinka
            {  20.0, 150.0f, 185.0f, 225.0f },  // den
        };
        constexpr size_t n = sizeof(kKeys) / sizeof(kKeys[0]);
        if (elevationDeg <= kKeys[0].el) return Render::Color(uint8_t(kKeys[0].r), uint8_t(kKeys[0].g), uint8_t(kKeys[0].b));
        for (size_t i = 1; i < n; ++i) {
            if (elevationDeg <= kKeys[i].el) {
                const float t = float((elevationDeg - kKeys[i - 1].el) / (kKeys[i].el - kKeys[i - 1].el));
                const Key& a = kKeys[i - 1];
                const Key& b = kKeys[i];
                return Render::Color(uint8_t(a.r + (b.r - a.r) * t), uint8_t(a.g + (b.g - a.g) * t), uint8_t(a.b + (b.b - a.b) * t));
            }
        }
        return Render::Color(uint8_t(kKeys[n - 1].r), uint8_t(kKeys[n - 1].g), uint8_t(kKeys[n - 1].b));
    }

    constexpr double kLatitudeDeg = 49.22;

    struct FlightGame {

        using State = FlightState;

        std::string dataDir;
        std::string dataDirFar; // prazdne = jedna uroven

        // vzdalenost kamery od obalky kusu, pod kterou se prepne na blizkou
        // uroven, a nad kterou zpet na vzdalenou (hystereze)
        // (--lod-blizko <m>; navrat na vzdalenou az o 40 % dal)
        float nearEnter = 1500.0f;
        float nearLeave = 2100.0f;

        static constexpr Render::Color kFarDebugColor = Render::Color(230, 60, 50);

        // nastavi setup, pak se nemeni (cte je i render vlakno)
        std::vector<Block> blocks;
        HeightGrid ground;

        static constexpr float kNear = 5.0f;
        static constexpr float kFar = 90000.0f;
        static constexpr float kFovDeg = 60.0f;
        static constexpr float kClearance = 15.0f;  // m nad nejvyssim terenem v okoli
        static constexpr float kHoldDelay = 0.3f;   // s drzeni, nez zacne plynula zmena

        // den v roce pro polohu slunce (1..365)
        int dayOfYear = 172;

        // --lod-debug: ladeni urovni site zapnute od startu
        bool lodDebugAtStart = false;

        // ramec snimku (8 prikazu vcetne svetla, s rezervou 16) + na kazdy kus
        // textura a mesh
        size_t drawListCapacity() const { return 16 + 2 * blocks.size(); } // + 2 prikazy ladeni urovni se vejdou do rezervy

        void setup(Host::SetupContext& context, FlightState& initial)
        {
            const std::string listPath = dataDir + "/scena.txt";
            std::ifstream list(listPath);
            if (!list) throw std::runtime_error("Tatry: nelze otevrit " + listPath
                + " (data pripravi terrainviews tools/export_glibpp.py; slozka se zada --data)");

            // .glmesh (binarni, jen se precte) ma prednost pred .obj (parsovani
            // textu je v Debugu radove pomalejsi); vybira ModelImporter podle pripony
            const Assets::ModelImporter importer;
            auto meshPath = [](const std::string& dir, const std::string& name) {
                const std::string binary = dir + "/" + name + ".glmesh";
                return std::filesystem::exists(binary) ? binary : dir + "/" + name + ".obj";
            };

            // nacte sit kusu, rozsiri obalku a zaregistruje instanci
            auto loadLevel = [&](const std::string& dir, const std::string& name, Block& b,
                                 Render::Color color = Render::Color(255, 255, 255)) {
                Geometry::Mesh mesh = importer.load(meshPath(dir, name)).mesh;
                for (const Vec4& p : mesh.getVertexBuffer()) {
                    b.boundsMin = Vec4(std::min(b.boundsMin.x, p.x), std::min(b.boundsMin.y, p.y), std::min(b.boundsMin.z, p.z), 1.0f);
                    b.boundsMax = Vec4(std::max(b.boundsMax.x, p.x), std::max(b.boundsMax.y, p.y), std::max(b.boundsMax.z, p.z), 1.0f);
                }
                const Assets::MeshHandle mh = context.resources.meshRegister(std::move(mesh));
                // barvu instance texturovany shader nepouziva; vidi ji jen
                // ladeni urovni (Lambert bez textury)
                return context.resources.meshInstanceRegister(mh, Mtx4::Identity(), color, false);
            };

            std::string line;
            while (std::getline(list, line)) {
                std::istringstream in(line);
                std::string keyword, name;
                in >> keyword;
                if (keyword != "block") continue;
                in >> name;

                Block b;
                b.boundsMin = Vec4(1e30f, 1e30f, 1e30f, 1.0f);
                b.boundsMax = Vec4(-1e30f, -1e30f, -1e30f, 1.0f);
                b.instance = loadLevel(dataDir, name, b);
                // vzdalena uroven: tytez kusy (jmena), stejna textura i UV 0..1
                if (!dataDirFar.empty()) b.instanceFar = loadLevel(dataDirFar, name, b, kFarDebugColor);
                std::string basePath = dataDir + "/" + name + kBaseSuffix + ".jpg";
                if (!std::filesystem::exists(basePath)) basePath = dataDir + "/" + name + ".jpg";
                b.texture = context.resources.textureRegister(Platform::ImageLoaderWin32::Load(basePath));
                context.resources.textureSetDebugTint(b.texture, kBaseTint);
                // kvalitnejsi textury (tools/ortho_detail.py v terrainviews):
                // jen mista, kazde s predchozi urovni jako nahradni; nacitaji
                // se az za letu
                Assets::TextureHandle previous = b.texture;
                for (size_t l = 0; l < kDetailLevelCount; ++l) {
                    const std::string path = dataDir + "/" + name + kDetailLevels[l].suffix + ".jpg";
                    if (path == basePath || !std::filesystem::exists(path)) continue;
                    b.detail[l] = context.resources.textureRegisterStreamed(previous);
                    b.detailPath[l] = path;
                    context.resources.textureSetDebugTint(b.detail[l], kDetailTints[l]);
                    previous = b.detail[l];
                }
                blocks.push_back(b);
            }
            if (blocks.empty()) throw std::runtime_error("Tatry: " + listPath + " neobsahuje zadny blok");
            if (blocks.size() > kMaxBlocks)
                throw std::runtime_error("Tatry: " + listPath + " ma vic nez " + std::to_string(kMaxBlocks) + " kusu");

            loadGround(dataDir + "/vysky.txt");
            initial = FlightState{};
            initial.debugView = lodDebugAtStart ? DebugView::Lod : DebugView::Off;
            // uroven detailu uz pro prvni snimky (jinak by byly cele vzdalenou siti)
            clampAboveGround(initial.position);
            selectLod(initial);
        }

        void loadGround(const std::string& path)
        {
            std::ifstream f(path);
            if (!f) {
                Core::Log::warning("Tatry: chybi %s - kamera nebude hlidat teren", path.c_str());
                return;
            }
            std::string line;
            while (std::getline(f, line)) {
                if (line.rfind("grid", 0) != 0) continue;
                std::istringstream in(line.substr(4));
                in >> ground.cols >> ground.rows >> ground.step >> ground.left >> ground.top;
                break;
            }
            ground.heights.reserve(static_cast<size_t>(ground.cols) * ground.rows);
            float h = 0.0f;
            while (f >> h) ground.heights.push_back(h);
            if (ground.cols <= 0 || ground.rows <= 0 || !(ground.step > 0.0f)
                || ground.heights.size() != static_cast<size_t>(ground.cols) * ground.rows) {
                ground = HeightGrid{};
                throw std::runtime_error("Tatry: " + path + " ma neplatnou hlavicku nebo jiny pocet vysek, nez rika");
            }
        }

        void clampAboveGround(Vec4& p) const
        {
            const float h = ground.maxAround(p.x, p.z);
            if (!std::isnan(h) && p.y < h + kClearance) p.y = h + kClearance;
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
        // po selhani) se sam zopakuje v dalsim kroku. Co je v zarizeni, hra
        // nevi a nemusi - do te doby engine kresli nahradni texturu.
        void selectDetail(const FlightState& s, Render::TextureStreaming& textures) const
        {
            for (size_t l = 0; l < kDetailLevelCount; ++l) {
                const DetailLevel& level = kDetailLevels[l];
                uint32_t active = 0;
                for (const Block& b : blocks)
                    if (b.detail[l] != Assets::TEXTURE_HANDLE_INVALID && textures.isLoadRequested(b.detail[l])) ++active;

                for (const Block& b : blocks) {
                    const Assets::TextureHandle slot = b.detail[l];
                    if (slot == Assets::TEXTURE_HANDLE_INVALID) continue;
                    const bool on = textures.isLoadRequested(slot);
                    const float d = distanceTo(b, s.position);
                    const bool want = on ? (d < level.leave) : (d < level.enter && active < level.maxActive);
                    if (want) {
                        if (textures.load(slot, b.detailPath[l]) && !on) ++active;
                    }
                    else if (on && textures.release(slot)) {
                        --active;
                    }
                }
            }
        }

        void selectLod(FlightState& s) const
        {
            for (size_t i = 0; i < blocks.size(); ++i) {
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
            const Core::Keyboard& keys = step.input.keyboard;
            const Core::Mouse& mouse = step.input.mouse;

            if (keys.wasPressed(Core::KeyMap::KEY_ESC)) step.requestQuit();

            // cas dne
            if (keys.wasPressed(Core::KeyMap::KEY_T)) s.timePaused = !s.timePaused;
            if (keys.wasPressed(Core::KeyMap::KEY_L))
                s.debugView = DebugView((uint8_t(s.debugView) + 1) % uint8_t(DebugView::Count));

            // rucni posun casu: zaroven cas zastavi
            const double before = s.timeHours;
            bool timeKeyDown = false;
            for (const auto& [a, b, sign] : { std::tuple{ Core::KeyMap::KEY_NUM4, Core::KeyMap::KEY_LEFT, -1.0 },
                                              std::tuple{ Core::KeyMap::KEY_NUM6, Core::KeyMap::KEY_RIGHT, 1.0 } }) {
                if (keys.wasPressed(a) || keys.wasPressed(b)) {
                    s.timeHours += sign * (10.0 / 60.0);               // stisk: 10 minut
                    s.timePaused = true;
                    s.timeKeyHeld = 0.0f;
                }
                else if (keys.isDown(a) || keys.isDown(b)) {
                    if (s.timeKeyHeld >= kHoldDelay) s.timeHours += sign * 2.0 * double(step.dt); // drzeni: 2 h za sekundu
                }
                timeKeyDown = timeKeyDown || keys.isDown(a) || keys.isDown(b);
            }
            s.timeKeyHeld = timeKeyDown ? s.timeKeyHeld + step.dt : 0.0f;
            if (keys.wasPressed(Core::KeyMap::KEY_O)) s.hoursPerSecond = std::max(s.hoursPerSecond * 0.5f, 1.0f / 3600.0f);
            if (keys.wasPressed(Core::KeyMap::KEY_P)) s.hoursPerSecond = std::min(s.hoursPerSecond * 2.0f, 2.0f);
            if (!s.timePaused) s.timeHours += double(s.hoursPerSecond) * double(step.dt);
            if (std::floor(s.timeHours) != std::floor(before)) {
                const SunPosition sun = sunPosition(kLatitudeDeg, dayOfYear, s.timeHours);
                double hour = std::fmod(std::floor(std::max(s.timeHours, before)), 24.0);
                if (hour < 0.0) hour += 24.0;
                Core::Log::info("Tatry: %02d:00, slunce %.0f st. nad obzorem, azimut %.0f st.",
                    int(hour), sun.elevation * 180.0 / 3.14159265358979, sun.azimuth * 180.0 / 3.14159265358979);
            }

            constexpr float kRadiansPerCount = 0.0022f;
            if (mouse.isLocked()) {
                s.yaw += static_cast<float>(mouse.motionX()) * kRadiansPerCount;
                s.pitch -= static_cast<float>(mouse.motionY()) * kRadiansPerCount;
                s.pitch = std::clamp(s.pitch, -1.55f, 1.55f);
            }

            // zakladni rychlost: kolecko, + a -
            float speedFactor = std::pow(1.25f, mouse.wheel());
            bool speedKeyDown = false;
            for (const auto& [key, sign] : { std::pair{ Core::KeyMap::KEY_PLUS, 1.0f }, std::pair{ Core::KeyMap::KEY_MINUS, -1.0f } }) {
                if (keys.wasPressed(key)) {
                    speedFactor *= std::pow(1.25f, sign);                                   // stisk: o krok
                    s.speedKeyHeld = 0.0f;
                }
                else if (keys.isDown(key) && s.speedKeyHeld >= kHoldDelay) {
                    speedFactor *= std::pow(2.0f, sign * step.dt);                          // drzeni: plynule
                }
                speedKeyDown = speedKeyDown || keys.isDown(key);
            }
            s.speedKeyHeld = speedKeyDown ? s.speedKeyHeld + step.dt : 0.0f;
            s.baseSpeed = std::clamp(s.baseSpeed * speedFactor, 10.0f, 3000.0f);

            const Vec4 fwd = forwardOf(s.yaw, s.pitch);
            const Vec4 right = rightOf(s.yaw);
            Vec4 dir(0.0f, 0.0f, 0.0f, 0.0f);
            if (keys.isDown(Core::KeyMap::KEY_W)) dir = dir + fwd;
            if (keys.isDown(Core::KeyMap::KEY_S)) dir = dir - fwd;
            if (keys.isDown(Core::KeyMap::KEY_D)) dir = dir + right;
            if (keys.isDown(Core::KeyMap::KEY_A)) dir = dir - right;
            if (keys.isDown(Core::KeyMap::KEY_E) || keys.isDown(Core::KeyMap::KEY_SPACE)) dir = dir + Vec4(0.0f, 1.0f, 0.0f, 0.0f);
            if (keys.isDown(Core::KeyMap::KEY_Q)) dir = dir - Vec4(0.0f, 1.0f, 0.0f, 0.0f);

            float speed = s.baseSpeed;
            if (keys.isDown(Core::KeyMap::KEY_SHIFT)) speed *= 4.0f;
            if (keys.isDown(Core::KeyMap::KEY_CTRL)) speed *= 0.25f;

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
                GLibpp::Math::deg2rad(kFovDeg), kNear, kFar);

            const Mtx4 view = camera.calculateViewMatrix();
            const Mtx4 proj = Mtx4::Perspective(camera.fovRad, frame.viewport.computeAspectRatio(), kNear, kFar);
            const Mtx4 viewProj = proj * view;

            out.setFramebuffer(frame.framebuffer);
            out.setDepthbuffer(frame.depthbuffer);
            out.setView(view);
            out.setProjection(proj);
            out.setViewport(frame.viewport);
            const SunPosition sun = sunPosition(kLatitudeDeg, dayOfYear, s.timeHours);
            out.clear(skyColor(sun.elevation * 180.0 / 3.14159265358979));
            out.setShader(Render::FragmentShaderId::TexturedLit);
            // slunce pod obzorem sviti zespodu - teren pak dostane jen ambient (noc)
            out.setLight(sunDirection(sun));

            const Mtx4 world = Mtx4::Identity();
            // nejdriv kusy kreslene detailni siti, pak vzdalene - v ladicim
            // rezimu se vzdalene kresli jinym shaderem (cervene, bez textury),
            // takze se shader prepne jen jednou za snimek
            auto isNear = [&](size_t i) {
                return blocks[i].instanceFar == Assets::MESH_INSTANCE_HANDLE_INVALID
                    || (s.nearMask[i / 64] & (uint64_t(1) << (i % 64))) != 0;
            };
            for (int pass = 0; pass < 2; ++pass) {
                const bool nearPass = pass == 0;
                const bool lodDebug = s.debugView == DebugView::Lod;
                if (!nearPass && lodDebug) {
                    out.setShader(Render::FragmentShaderId::Lambert);
                    out.setTexture(Assets::TEXTURE_HANDLE_INVALID);
                }
                for (size_t i = 0; i < blocks.size(); ++i) {
                    if (isNear(i) != nearPass) continue;
                    const Block& b = blocks[i];
                    if (cullBlock(viewProj, b)) continue;
                    // streamovane misto: engine sam kresli zakladni texturu,
                    // dokud kvalitni neni v zarizeni
                    if (!(!nearPass && lodDebug))
                        out.setTexture(b.bestTexture(), s.debugView == DebugView::Textures);
                    out.drawMesh(world, nearPass ? b.instance : b.instanceFar);
                }
            }
        }
    };

}

static int reportFatal(const char* what)
{
    std::cerr << "chyba: " << what << std::endl;

    // text vyjimky je UTF-8; neni-li, prevede se z ANSI (jako u Krychle)
    auto widen = [what](UINT codePage, DWORD flags) {
        const int length = MultiByteToWideChar(codePage, flags, what, -1, nullptr, 0);
        std::wstring wide(length > 0 ? static_cast<size_t>(length) : 1, L'\0');
        if (length > 0) MultiByteToWideChar(codePage, flags, what, -1, wide.data(), length);
        wide.resize(wcslen(wide.c_str()));
        return wide;
    };
    std::wstring text = widen(CP_UTF8, MB_ERR_INVALID_CHARS);
    if (text.empty() && what[0] != '\0') text = widen(CP_ACP, 0);
    MessageBoxW(nullptr, text.c_str(), L"Tatry - chyba", MB_OK | MB_ICONERROR);
    return 1;
}

int main(int argc, char** argv)
{
    try
    {
        FlightGame game;
        game.dataDir = kDefaultData;
        game.dataDirFar = kDefaultDataFar;
        Host::BackendRequest backend = Host::BackendRequest::Auto;
        Host::Settings settings;
        bool farGiven = false;

        // --data <slozka>, --data-far <slozka>, --lod-blizko <m>, --den <1..365>,
        // --stats (trojuhelniky v titulku), --lod-debug (vzdalene kusy cervene),
        // --bez-vsync (mereni: snimky bez vazby na obrazovku),
        // --backend auto|dib|cuda (verifier-gui -Backend)
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--stats") { settings.render.triangleStats = true; continue; }
            // mereni: snimky bez vazby na obrazovku a bez stropu (jinak FPS
            // skacou po celych podilech obnovovaci frekvence)
            if (arg == "--bez-vsync") { settings.render.vsync = false; settings.render.fpsLimit = 0; continue; }
            if (arg == "--lod-debug") { game.lodDebugAtStart = true; continue; }
            if ((arg == "--data" || arg == "--data-far" || arg == "--backend" || arg == "--den" || arg == "--lod-blizko") && i + 1 >= argc)
                throw std::runtime_error("prepinac " + arg + " potrebuje hodnotu");
            if (arg == "--data") {
                // jen --data = jedna uroven (vzdalenou lze pridat --data-far)
                game.dataDir = argv[++i];
                if (!farGiven) game.dataDirFar.clear();
            }
            else if (arg == "--data-far") { game.dataDirFar = argv[++i]; farGiven = true; }
            else if (arg == "--backend") {
                const auto parsed = Host::parseBackendRequest(argv[++i]);
                if (!parsed) throw std::runtime_error(std::string("--backend: '") + argv[i] + "' neni auto, dib ani cuda");
                backend = *parsed;
            }
            else if (arg == "--lod-blizko") {
                const float meters = float(std::atof(argv[++i]));
                if (!(meters > 0.0f)) throw std::runtime_error(std::string("--lod-blizko: '") + argv[i] + "' neni kladna vzdalenost v metrech");
                game.nearEnter = meters;
                game.nearLeave = meters * 1.4f;
            }
            else if (arg == "--den") {
                const int day = std::atoi(argv[++i]);
                if (day < 1 || day > 365) throw std::runtime_error(std::string("--den: '") + argv[i] + "' neni den v roce 1..365");
                game.dayOfYear = day;
            }
            else throw std::runtime_error("neznamy prepinac: " + arg + " (znam --data, --data-far, --lod-blizko, --den, --stats, --lod-debug, --bez-vsync a --backend)");
        }

        settings.width = 1280;
        settings.height = 720;
        settings.title = "Tatry";
        settings.mouseLook = true;

        Host::runWithBackend(game, settings, backend);
    }
    catch (const std::exception& error)
    {
        return reportFatal(error.what());
    }
    catch (...)
    {
        return reportFatal("neznama chyba (vyjimka, ktera neni std::exception)");
    }

    return 0;
}
