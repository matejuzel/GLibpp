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
// Slozka se zada --data <slozka>, jinak kDefaultData; relativni cesta se
// hleda vuci pracovni slozce, pak vuci slozce exe a jejim nadrazenym (koren
// repa). Data nejsou v gitu.
//
// Ovladani (jako Tatry):
//   kliknuti do okna   zamkne kurzor - mys pak otaci pohledem
//   ESC                pusti kurzor; dalsi ESC ukonci program
//   W / S              dopredu / dozadu ve smeru pohledu
//   A / D              do stran
//   E nebo mezernik    nahoru, Q dolu
//   Shift / Ctrl       rychle (x4) / pomalu (x0,25)
//   kolecko mysi, + / -  zakladni rychlost (x1,25 za zarazku nebo stisk;
//                      drzeni + / - dele nez 0,3 s plynule x2 za sekundu)
//
// Svetlo je pevne slunce shora z boku s ambientem 0,45; kolize s terenem
// nejsou (kamera prochazi vsim). Pruhledne casti textur (listi, ploty) engine
// zatim nekresli pruhledne - alfa kanal se ignoruje (Funkce-18, omezeni).
//
// ---------------------------------------------------------------------------
// CO SLO POUZIT TAK, JAK TO JE
// ---------------------------------------------------------------------------
//   - hostitel (Host::runWithBackend) vcetne rozhlizeni mysi a kolecka
//   - ModelImporter (.glmesh), ImageLoaderWin32 (PNG), uloziste assetu,
//     draw list, shader TexturedLit se smerovym svetlem (SetLight)
//   - odrezani kusu mimo pohled: dela engine podle obalky meshe (Funkce-16)
//   - argumenty v UTF-8 (Platform::commandLineArgumentsUtf8) a cesty v UTF-8
//     (Core::pathFromUtf8 / pathToUtf8, Chyba-11)
//
// ---------------------------------------------------------------------------
// CO SVET MUSEL OBEJIT
// ---------------------------------------------------------------------------
//   (nic)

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
#include <iostream>
#include <map>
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
#include "ModelImporter.h"
#include "ImageLoaderWin32.h"
#include "Camera.h"
#include "Mathematics.h"
#include "Mtx4.h"
#include "Vec4.h"
#include "Keymap.h"
#include "Input.h"
#include "Log.h"
#include "CommandLineWin32.h"
#include "Utf8Path.h"

namespace {

    namespace Assets = GLibpp::Assets;
    namespace Core = GLibpp::Core;
    namespace Geometry = GLibpp::Geometry;
    namespace Host = GLibpp::Host;
    namespace Platform = GLibpp::Platform;
    namespace Render = GLibpp::Render;

    const char* const kDefaultData = "data/svet";   // obecna vychozi slozka (vyrobi ji tools/priprav_svet.py); jina data --data

    // Relativni slozka s daty: nejdriv vuci pracovni slozce, pak vuci slozce
    // exe a jejim nadrazenym (exe lezi v <repo>/x64/<konfigurace>/, takze se
    // vychozi data najdou, at se program spusti odkudkoli). Nenalezena =
    // vrati cestu beze zmeny (chybu pak ohlasi setup).
    std::string resolveDataDir(const std::string& dir)
    {
        namespace fs = std::filesystem;
        const fs::path p = Core::pathFromUtf8(dir);   // dir je UTF-8
        if (p.is_absolute() || fs::exists(p / "scena.txt")) return dir;
        wchar_t exe[MAX_PATH] = {};
        const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
        if (n == 0 || n >= MAX_PATH) return dir;
        fs::path base = fs::path(exe).parent_path();
        for (int up = 0; up < 4 && !base.empty(); ++up, base = base.parent_path()) {
            const fs::path candidate = base / p;
            if (fs::exists(candidate / "scena.txt")) return Core::pathToUtf8(candidate);
            if (base == base.parent_path()) break;
        }
        return dir;
    }

    // Stav sveta: kamera a jeji rychlost. Kopiruje se pri publikovani i
    // interpolaci, proto zadna halda.
    struct ViewerState {
        Vec4 position{ 0.0f, 0.0f, 0.0f, 1.0f };
        Vec4 velocity{ 0.0f, 0.0f, 0.0f, 0.0f };  // m/s, vyhlazena
        float yaw = 0.0f;         // 0 = pohled do -Z, kladny doprava
        float pitch = -0.35f;     // kladny nahoru
        float baseSpeed = 12.0f;  // m/s
        float speedKeyHeld = 0.0f;

        friend ViewerState Slerp(const ViewerState& a, const ViewerState& b, float t)
        {
            ViewerState r = b;
            r.position = Lerp(a.position, b.position, t);
            // uhly se meni po malych krocich a yaw se nezalamuje (zadny skok o 2 pi)
            r.yaw = a.yaw + (b.yaw - a.yaw) * t;
            r.pitch = a.pitch + (b.pitch - a.pitch) * t;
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

    struct Piece {
        Assets::MeshInstanceHandle instance = Assets::MESH_INSTANCE_HANDLE_INVALID;
        Assets::TextureHandle texture = Assets::TEXTURE_HANDLE_INVALID;   // INVALID = bez textury (barva instance)
    };

    struct ViewerGame {

        using State = ViewerState;

        std::string dataDir = kDefaultData;

        // nastavi setup, pak se nemeni (cte je i render vlakno)
        std::vector<Piece> pieces;
        Vec4 boundsMin{ 0, 0, 0, 1 }, boundsMax{ 0, 0, 0, 1 };

        static constexpr float kNear = 0.25f;
        static constexpr float kFar = 4000.0f;
        static constexpr float kFovDeg = 70.0f;
        static constexpr float kHoldDelay = 0.3f;     // s drzeni, nez zacne plynula zmena rychlosti
        static constexpr float kStartHeight = 150.0f; // m nad pocatkem, odkud je videt cely svet

        // ramec snimku (8 prikazu, s rezervou 16) + na kazdy kus textura a mesh
        size_t drawListCapacity() const { return 16 + 2 * pieces.size(); }

        void setup(Host::SetupContext& context, ViewerState& initial)
        {
            const std::string listPath = dataDir + "/scena.txt";
            std::ifstream list(Core::pathFromUtf8(listPath));
            if (!list) throw std::runtime_error("Svet: nelze otevrit " + listPath
                + " (data pripravi Examples/Svet/tools/priprav_svet.py; slozka se zada --data)");

            const Assets::ModelImporter importer;
            std::map<std::string, Assets::TextureHandle> textures;   // cesta -> handle (sdilene kusy)
            bool haveBounds = false;
            bool haveStart = false;
            Vec4 start{ 0, 0, 0, 1 };
            float startYaw = 0.0f;

            std::string line;
            while (std::getline(list, line)) {
                std::istringstream in(line);
                std::string keyword;
                in >> keyword;
                if (keyword == "bounds") {
                    in >> boundsMin.x >> boundsMin.y >> boundsMin.z >> boundsMax.x >> boundsMax.y >> boundsMax.z;
                    haveBounds = !in.fail();
                    continue;
                }
                if (keyword == "start") {
                    in >> start.x >> start.y >> start.z;
                    haveStart = !in.fail();
                    if (haveStart && !(in >> startYaw)) startYaw = 0.0f;
                    continue;
                }
                if (keyword != "mesh") continue;
                // textura = zbytek radku (jmeno souboru muze obsahovat mezeru)
                std::string meshName, textureName;
                in >> meshName;
                std::getline(in >> std::ws, textureName);
                while (!textureName.empty() && (textureName.back() == ' ' || textureName.back() == '\r')) textureName.pop_back();
                if (meshName.empty() || textureName.empty())
                    throw std::runtime_error("Svet: " + listPath + " ma neplatny radek: " + line);

                Piece p;
                Geometry::MeshData mesh = importer.load(dataDir + "/" + meshName).mesh;
                const Assets::MeshHandle mh = context.resources.meshRegister(std::move(mesh));
                // barvu instance pouzije shader jen u kusu bez textury
                p.instance = context.resources.meshInstanceRegister(mh, Mtx4::Identity(), Render::Color(180, 180, 180), false);
                if (textureName != "-") {
                    const std::string path = dataDir + "/" + textureName;
                    auto it = textures.find(path);
                    if (it == textures.end())
                        it = textures.emplace(path, context.resources.textureRegister(Platform::ImageLoaderWin32::Load(path))).first;
                    p.texture = it->second;
                }
                pieces.push_back(p);
            }
            if (pieces.empty()) throw std::runtime_error("Svet: " + listPath + " neobsahuje zadny kus");
            if (!haveBounds) throw std::runtime_error("Svet: " + listPath + " nema radek bounds");
            Core::Log::info("Svet: %zu kusu, %zu textur ze slozky %s", pieces.size(), textures.size(), dataDir.c_str());

            // start nad stredem sveta (vyska pevne - obalku muze zkreslit
            // objekt daleko pod svetem), pohled sikmo dolu
            initial = ViewerState{};
            initial.position = Vec4((boundsMin.x + boundsMax.x) * 0.5f, kStartHeight, (boundsMin.z + boundsMax.z) * 0.5f, 1.0f);
            if (haveStart) {
                initial.position = start;
                initial.position.w = 1.0f;
                initial.yaw = startYaw;
                initial.pitch = -0.1f;
            }
        }

        // Jeden krok logiky: rozhlizeni mysi, pohyb s plynulym rozjezdem a
        // dojezdem, kolecko a + / - meni zakladni rychlost.
        void update(ViewerState& s, Host::LogicStep& step) const
        {
            const Core::Keyboard& keys = step.input.keyboard;
            const Core::Mouse& mouse = step.input.mouse;

            if (keys.wasPressed(Core::KeyMap::KEY_ESC)) step.requestQuit();

            constexpr float kRadiansPerCount = 0.0022f;
            if (mouse.isLocked()) {
                s.yaw += static_cast<float>(mouse.motionX()) * kRadiansPerCount;
                s.pitch -= static_cast<float>(mouse.motionY()) * kRadiansPerCount;
                s.pitch = std::clamp(s.pitch, -1.55f, 1.55f);
            }

            float speedFactor = std::pow(1.25f, mouse.wheel());
            bool speedKeyDown = false;
            for (const auto& [key, sign] : { std::pair{ Core::KeyMap::KEY_PLUS, 1.0f }, std::pair{ Core::KeyMap::KEY_MINUS, -1.0f } }) {
                if (keys.wasPressed(key)) {
                    speedFactor *= std::pow(1.25f, sign);                 // stisk: o krok
                    s.speedKeyHeld = 0.0f;
                }
                else if (keys.isDown(key) && s.speedKeyHeld >= kHoldDelay) {
                    speedFactor *= std::pow(2.0f, sign * step.dt);        // drzeni: plynule
                }
                speedKeyDown = speedKeyDown || keys.isDown(key);
            }
            s.speedKeyHeld = speedKeyDown ? s.speedKeyHeld + step.dt : 0.0f;
            s.baseSpeed = std::clamp(s.baseSpeed * speedFactor, 1.0f, 500.0f);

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
            out.clear(Render::Color(150, 180, 215));
            out.setShader(Render::FragmentShaderId::TexturedLit);
            // pevne slunce: vysoko, z jihozapadu
            out.setLight(Vec4(-0.35f, 0.85f, 0.4f, 0.0f), 0.45f);

            // kusy jsou ve scena.txt po texturach - textura se meni jen na hranici
            const Mtx4 world = Mtx4::Identity();
            Assets::TextureHandle bound = Assets::TEXTURE_HANDLE_INVALID;
            bool first = true;
            for (const Piece& p : pieces) {
                if (first || p.texture != bound) {
                    out.setTexture(p.texture);
                    bound = p.texture;
                    first = false;
                }
                out.drawMesh(world, p.instance);
            }
        }
    };

}

static int reportFatal(const char* what)
{
    std::cerr << "chyba: " << what << std::endl;

    // text vyjimky je UTF-8; neni-li, prevede se z ANSI (jako u Tater)
    auto widen = [what](UINT codePage, DWORD flags) {
        const int length = MultiByteToWideChar(codePage, flags, what, -1, nullptr, 0);
        std::wstring wide(length > 0 ? static_cast<size_t>(length) : 1, L'\0');
        if (length > 0) MultiByteToWideChar(codePage, flags, what, -1, wide.data(), length);
        wide.resize(wcslen(wide.c_str()));
        return wide;
    };
    std::wstring text = widen(CP_UTF8, MB_ERR_INVALID_CHARS);
    if (text.empty() && what[0] != '\0') text = widen(CP_ACP, 0);
    MessageBoxW(nullptr, text.c_str(), L"Svet - chyba", MB_OK | MB_ICONERROR);
    return 1;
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

        // --data <slozka>, --stats (trojuhelniky v titulku),
        // --telemetrie [soubor.csv] (telemetrie snimku a kroku logiky),
        // --bez-vsync (mereni), --backend auto|dib|cuda (verifier-gui -Backend)
        for (int i = 1; i < argc; ++i) {
            const std::string arg = args[i];
            if (arg == "--stats") { settings.render.triangleStats = true; continue; }
            if (arg == "--telemetrie") {
                settings.render.telemetry = true;
                if (i + 1 < argc && args[i + 1][0] != '-') settings.render.telemetryCsv = args[++i];
                continue;
            }
            if (arg == "--bez-vsync") { settings.render.vsync = false; settings.render.fpsLimit = 0; continue; }
            if ((arg == "--data" || arg == "--backend") && i + 1 >= argc)
                throw std::runtime_error("prepinac " + arg + " potrebuje hodnotu");
            if (arg == "--data") game.dataDir = args[++i];
            else if (arg == "--backend") {
                const auto parsed = Host::parseBackendRequest(args[++i]);
                if (!parsed) throw std::runtime_error(std::string("--backend: '") + args[i] + "' neni auto, dib ani cuda");
                backend = *parsed;
            }
            else throw std::runtime_error("neznamy prepinac: " + arg + " (znam --data, --stats, --telemetrie, --bez-vsync a --backend)");
        }

        game.dataDir = resolveDataDir(game.dataDir);

        settings.width = 1280;
        settings.height = 720;
        settings.title = "Svet";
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
