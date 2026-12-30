// Rotujici krychle - druhe pouziti enginu vedle dema (backlog Engine-9).
//
// K cemu to je: engine dosud znal jedineho klienta, demo s autem, a rozhrani
// navrzene podle jedineho klienta se ohne podle nej. Krychle je nejmensi
// program, ktery engine pouziva stejnym zpusobem jako demo (vlakna hostitele,
// pevny krok logiky, interpolace mezi stavy), a ukazuje, co z toho engine nabizi
// hotove a co si klient musi napsat nebo obejit sam.
//
// Cely program je typ hry (CubeGame) a jedno volani Host::run. Okno, vlakna,
// smycku pevneho kroku, publikovani stavu a poradi ukonceni dela hostitel v
// enginu - od Engine-5; do te doby je krychle mela opsane z dema.
//
// ---------------------------------------------------------------------------
// CO SLO POUZIT TAK, JAK TO JE
// ---------------------------------------------------------------------------
//   - hostitel (Host::runWithBackend - vybere backend, pak Host::run<Backend,
//     Game, HostPlatformWin32>): okno a jeho udalosti, vyber
//     obrazovky, vlakna a jejich priority, smycka pevneho kroku,
//     publikovani stavu s casem kroku, vykreslovaci smycka s interpolaci,
//     poradi startu a ukonceni. Krychle k nemu doda typ hry a nastaveni okna
//   - stav klavesnice a mysi zmrazeny pro krok logiky (Input::InputState):
//     klavesy, poloha kurzoru v okne a jeji posun mezi kroky, tlacitka
//   - uloziste assetu (Assets::ResourceManager) a MeshFactory
//   - draw list (Render::DrawList)
//   - matematika (Mtx4, Vec4, Quaternion) a kamera (Geometry::Camera)
//   - titulek okna: Host::Settings::title zustava na zacatku radku se
//     statistikami (Engine-7)
//   - prepinace hostitele --backend a --present (Host::applyHostOption) a
//     argumenty v UTF-8 (Platform::commandLineArgumentsUtf8)
//   - prekladane jednotky enginu jednim importem GlibEngine.props (Build-11);
//     preklada se i ControllerDirectInput (volant), i kdyz ho krychle
//     nepouziva - HostPlatformWin32.h drzi ovladani vlakna ovladace
//   - nastaveni prekladu: projekt zadne vlastni nema (Directory.Build.props);
//     CUDA backend importem GlibCuda.props / .targets (Build-12)
//
// ---------------------------------------------------------------------------
// CO KRYCHLE MUSELA OBEJIT  (zadani pro dalsi polozky backlogu)
// ---------------------------------------------------------------------------
//   (nic - od Engine-7, Funkce-16 a Build-11)
//
// Ovladani: krychle se toci sama, dokud se poprve neklikne levym tlacitkem
// kamkoli do okna. Od te chvile ji otaci jen tazeni mysi s drzenym levym
// tlacitkem. ESC nebo zavreni okna ukonci program.
//
// Prepinace: --backend auto|dib|cuda|opengl|d3d12, --present auto|gdi|d3d11|d3d12

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstddef>
#include <exception>
#include <stdexcept>
#include <string>
#include <vector>

#include "HostBackends.h"
#include "CommandLineWin32.h"
#include "FatalErrorWin32.h"

#include "DrawCommand.h"
#include "DrawListSource.h"
#include "GameLogic.h"
#include "ResourceManager.h"
#include "MeshFactory.h"
#include "Camera.h"
#include "Mathematics.h"
#include "Mtx4.h"
#include "Vec4.h"
#include "Quaternion.h"
#include "Keymap.h"
#include "InputState.h"

namespace
{

    namespace Assets = GLibpp::Assets;
    namespace Core = GLibpp::Core;
    namespace Geometry = GLibpp::Geometry;
    namespace Host = GLibpp::Host;
    namespace Input = GLibpp::Input;
    namespace Platform = GLibpp::Platform;
    namespace Render = GLibpp::Render;

    // Stav sveta: natoceni krychle a to, jestli ji uz prevzala mys.
    // Kopiruje se pri kazdem publikovani i interpolaci, proto zadna halda.
    struct CubeState
    {
        Quaternion orientation;

        // false = krychle se toci sama; true = uzivatel uz do okna kliknul a
        // krychli otaci jen tazenim mysi
        bool grabbed = false;

        // Stav mezi dvema kroky logiky. Skryty friend nalezeny pres ADL -
        // konvence interpolace enginu (viz Vec4.h); vola ho vykreslovani.
        friend CubeState Slerp(const CubeState& a, const CubeState& b, float t)
        {
            CubeState result;
            result.orientation = Slerp(a.orientation, b.orientation, t);
            result.grabbed = b.grabbed;
            return result;
        }
    };

    // Hra: typ, ktery se preda hostiteli. Co musi mit, rikaji koncepty
    // Host::GameLogic (setup, update) a Render::DrawListSource (State,
    // drawListCapacity, buildDrawList).
    struct CubeGame
    {

        using State = CubeState;

        // snimek krychle ma 8 commandu
        size_t drawListCapacity() const
        {
            return 16;
        }

        // Co se kresli. Nastavi se v setup, tedy pred startem vykreslovani, a
        // pak uz se nemeni - proto nemusi cestovat ve stavu.
        Assets::MeshInstance cube;

        // Jednou pred startem vykreslovani: registrace assetu. Po navratu se
        // uloziste zmrazi a dalsi registraci neprijima.
        void setup(Host::SetupContext& context, CubeState& /*initial*/)
        {
            const Assets::MeshHandle mesh = context.resources.meshRegister(Geometry::MeshFactory::CreateCube(2.0f));
            // bez materialu = vychozi: plny povrch osvetleny Lambertem
            cube = Assets::MeshInstance{
                .mesh = mesh,
                .color = Core::Color(200, 120, 40),
            };
        }

        // Jeden krok logiky (pevny krok step.dt sekund).
        // Dokud do okna nikdo nekliknul, toci se sama: dve ruzne rychlosti
        // kolem dvou os sveta, aby se prevalovala a ukazala vsechny steny.
        // Prvnim stiskem leveho tlacitka ji prevezme mys a otaci ji uz jen
        // tazeni: posun kurzoru doprava ji toci kolem svisle osy, posun dolu
        // kolem vodorovne - jako by se chytila za predni stenu.
        // Bezi soubezne s buildDrawList, proto je const: meni jen stav.
        void update(CubeState& state, Host::LogicStep& step) const
        {
            if (step.input.keyboard.wasPressed(Input::KeyMap::KEY_ESC))
            {
                step.requestQuit();
            }

            const Input::Mouse& mouse = step.input.mouse;
            const bool pressedNow = mouse.wasPressed(Input::MouseButton::Left);
            if (pressedNow)
            {
                state.grabbed = true;
            }

            if (!state.grabbed)
            {
                constexpr float kSpinY = 0.9f; // rad/s
                constexpr float kSpinX = 0.5f; // rad/s

                state.orientation.rotateY(kSpinY * step.dt);
                state.orientation.rotateX(kSpinX * step.dt);
            }
            else if (mouse.isDown(Input::MouseButton::Left) && !pressedNow)
            {
                // V kroku, kdy tlacitko teprve stisklo, se posun nepocita:
                // obsahuje i pohyb z doby pred stiskem. Tazeni tak na zacatku
                // i na konci ztrati nejvys jeden krok pohybu (16 ms).
                constexpr float kRadiansPerPixel = 0.01f; // ~180 stupnu na 314 px

                // rotateX/rotateY otaceji kolem os SVETA; kamera se diva skoro
                // podel -Z, takze osy sveta X a Y jsou (priblizne) osy obrazovky
                state.orientation.rotateY(static_cast<float>(mouse.deltaX()) * kRadiansPerPixel);
                state.orientation.rotateX(static_cast<float>(mouse.deltaY()) * kRadiansPerPixel);
            }

            // skladani po krocich pomalu ztraci jednotkovou delku
            state.orientation.normalize();
        }

        // Jeden snimek: stav -> seznam commandu. Vola se na render vlakne;
        // cte jen svuj parametr a cube, ktere se po startu vlakna nemeni.
        void buildDrawList(Render::DrawList& out, const CubeState& state,
                           const Render::FrameInfo& frame) const
        {
            // kamera stoji, takze neni soucasti stavu
            const Geometry::Camera camera(
                Vec4(0.0f, 1.8f, 6.0f, 1.0f),   // odkud
                Vec4(0.0f, 0.0f, 0.0f, 1.0f),   // kam
                Vec4(0.0f, 1.0f, 0.0f, 0.0f),   // nahoru
                GLibpp::Math::deg2rad(45.0f),   // zorny uhel
                0.1f,                           // nejblizsi videna vzdalenost
                50.0f);                        // nejvzdalenejsi

            out.setFramebuffer(frame.framebuffer);
            out.setDepthbuffer(frame.depthbuffer);
            out.setView(camera.calculateViewMatrix());
            const float aspectRatio = frame.viewport.computeAspectRatio();
            out.setProjection(Mtx4::Perspective(camera.fovRad, aspectRatio, camera.nearZ, camera.farZ));
            out.setViewport(frame.viewport);
            out.clear(Core::Color(24, 28, 40));

            const Mtx4 world = state.orientation.toMatrix();

            out.drawMesh(world, cube);

            // osy vlastniho prostoru krychle, o kus delsi nez pul hrany, aby
            // vycnivaly ze sten; cary hloubku neresi, kresli se pres krychli
            out.drawAxis(Mtx4(world).scale(1.6f));
        }
    };

}

int main()
{
    try
    {
        CubeGame game;

        // okno 800 x 600 na nejmensi obrazovce (vychozi volba), logika 60 Hz
        Host::Settings settings;
        settings.width = 800;
        settings.height = 600;
        settings.title = "Krychle";

        // backend vybere engine (auto: s CUDA toolkitem CUDA, jinak DIB),
        // prepinace prikazove radky ho prebiji
        Host::BackendRequest backend = Host::BackendRequest::Auto;
        const std::vector<std::string> args = Platform::commandLineArgumentsUtf8();   // prvni je program
        for (size_t i = 1; i < args.size(); ++i)
        {
            const std::string name = args[i];
            if (name != "--backend" && name != "--present")
            {
                throw std::runtime_error("neznamy prepinac: " + name
                    + " (znam " + std::string(Host::kHostOptionsHelp) + ")");
            }
            if (++i == args.size())
            {
                throw std::runtime_error("prepinac " + name + " potrebuje hodnotu");
            }
            Host::applyHostOption(name, args[i], backend, settings.presenter);
        }

        Host::runWithBackend(game, settings, backend);
    }
    catch (const std::exception& error)
    {
        return Platform::reportFatalError(error.what(), "Krychle");
    }
    catch (...)
    {
        return Platform::reportFatalError("neznama chyba (vyjimka, ktera neni std::exception)", "Krychle");
    }

    return 0;
}
