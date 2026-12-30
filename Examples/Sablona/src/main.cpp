// [sablona]
// SABLONA NOVEHO KLIENTA (backlog Engine-17). Tenhle projekt neupravuj a
// nekopiruj rucne - noveho klienta zalozi skript:
//
//     powershell -NoProfile -ExecutionPolicy Bypass -File Examples\novy_klient.ps1 -Jmeno MujKlient
//
// Udela kopii v Examples\MujKlient, da ji vlastni GUID, prepise jmeno a zapise
// projekt do GLibpp.sln. Radky mezi [sablona] a [/sablona] do kopie neprejdou.
//
// [/sablona]
// Sablona - klient enginu GLibpp.
//
// Cely program je typ hry (Game) a jedno volani Host::runWithBackend. Okno,
// vlakna, pevny krok logiky, vykreslovaci smycku a poradi ukonceni dela
// hostitel v enginu. Zatim ukazuje jen osy sveta v pocatku.
//
// Ovladani: ESC nebo zavreni okna ukonci program.
// Prepinace: --backend auto|dib|cuda|opengl|d3d12, --present auto|gdi|d3d11|d3d12
//
// CO KLIENT MUSEL OBEJIT (zadani pro dalsi polozky backlogu)
//   (nic)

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
#include "MeshInstance.h"
#include "MeshFactory.h"
#include "Camera.h"
#include "Mathematics.h"
#include "Mtx4.h"
#include "Vec4.h"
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

    // Stav sveta: vsechno, co se v case meni (polohy, natoceni, rychlosti...).
    // Musi byt trivialne kopirovatelny - zadny std::vector ani std::string.
    struct GameState
    {

        // Stav mezi dvema kroky logiky (t 0..1) - z nej se kresli snimek. Co
        // se plynule pohybuje, interpoluj: Lerp / Slerp(a.x, b.x, t); prepinace
        // a pocitadla ber z b. Zapomenute pole se v obraze trha.
        friend GameState Slerp(const GameState& /*a*/, const GameState& b, float /*t*/)
        {
            return b;
        }
    };

    struct Game
    {

        using State = GameState;

        // Assety a objekty, ktere se nemeni, patri sem: nastavi je setup. Co
        // za behu pribyva, mizi nebo meni barvu, patri do stavu.
        //   Assets::MeshInstance cube;   // mesh + material + odstin

        // Nejvys tolik commandu ma jeden snimek (dnes 7; kazdy drawMesh je
        // jeden). Vola se jednou, po setup.
        size_t drawListCapacity() const
        {
            return 64;
        }

        // Jednou pred startem vykreslovani: registrace assetu a pocatecni stav.
        // Po navratu se uloziste zmrazi. Chyba = vyjimka (std::runtime_error).
        //   const Assets::MeshHandle mesh = context.resources.meshRegister(Geometry::MeshFactory::CreateCube(1.0f));
        //   cube = Assets::MeshInstance{ .mesh = mesh, .color = Core::Color(200, 120, 40) };
        // Ze souboru: context.assets.setRoot(slozka, soubor v ni), pak
        // context.assets.mesh("x.obj") a context.assets.texture("x.jpg").
        // Shader a texturu urcuje material (MeshInstance::material):
        // context.resources.materialRegister.
        void setup(Host::SetupContext& /*context*/, GameState& /*initial*/)
        {
        }

        // Jeden krok logiky, 60x za sekundu; krok trva step.dt sekund. Bezi
        // soubezne s buildDrawList, proto je const: meni jen stav.
        void update(GameState& /*state*/, Host::LogicStep& step) const
        {
            if (step.input.keyboard.wasPressed(Input::KeyMap::KEY_ESC))
            {
                step.requestQuit();
            }
        }

        // Jeden snimek: stav -> seznam commandu. Bezi na render vlakne; jen
        // cte svuj parametr a cleny nastavene v setup.
        void buildDrawList(Render::DrawList& out, const GameState& /*state*/, const Render::FrameInfo& frame) const
        {
            // pohybliva kamera patri do stavu
            const Geometry::Camera camera(
                Vec4(3.0f, 2.5f, 5.0f, 1.0f),   // odkud
                Vec4(0.0f, 0.0f, 0.0f, 1.0f),   // kam
                Vec4(0.0f, 1.0f, 0.0f, 0.0f),   // nahoru
                GLibpp::Math::deg2rad(45.0f),   // zorny uhel
                0.1f,                           // nejblizsi videna vzdalenost
                100.0f);                        // nejvzdalenejsi

            out.setFramebuffer(frame.framebuffer);
            out.setDepthbuffer(frame.depthbuffer);
            out.setView(camera.calculateViewMatrix());
            const float aspectRatio = frame.viewport.computeAspectRatio();
            out.setProjection(Mtx4::Perspective(camera.fovRad, aspectRatio, camera.nearZ, camera.farZ));
            out.setViewport(frame.viewport);
            out.clear(Core::Color(24, 28, 40));

            // sem kresleni:  out.drawMesh(Mtx4::Identity(), cube);

            // osy sveta, at je videt, ze to zije: X cervena, Y zelena, Z modra
            out.drawAxis(Mtx4::Identity());
        }
    };

}

int main()
{
    try
    {
        Game game;

        // okno na nejmensi obrazovce, logika 60 Hz; dalsi volby u Host::Settings
        Host::Settings settings;
        settings.width = 800;
        settings.height = 600;
        settings.title = "Sablona";

        // auto = CUDA, kdyz je v exe a na stroji odpovi, jinak DIB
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
        return Platform::reportFatalError(error.what(), "Sablona");
    }
    catch (...)
    {
        return Platform::reportFatalError("neznama chyba (vyjimka, ktera neni std::exception)", "Sablona");
    }

    return 0;
}
