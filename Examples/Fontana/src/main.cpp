// Fontana - kostky tryskaji ze zeme, padaji a mizi. Priklad hry, ve ktere se
// pocet objektu za behu meni (backlog Engine-18): stav je ma ve std::vector.
// Pamet zvetsuje jen vlakno logiky, vykreslovani se pri tom nezastavi.
// Rychlosti, pocitadla a generator nahody zustavaji v simulaci; vykreslovani
// dostane jen to, co je videt (backlog Engine-19).
//
// Ovladani: sipka nahoru / dolu = vic / min kostek, ESC nebo zavreni okna konec.
// Prepinace: --backend auto|dib|cuda|opengl|d3d12, --present auto|gdi|d3d11|d3d12, --rate <kostek za sekundu>
//
// CO KLIENT MUSEL OBEJIT (zadani pro dalsi polozky backlogu)
//   (nic)

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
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

    constexpr float kMinRate = 10.0f;      // kostek za sekundu
    constexpr float kMaxRate = 3000.0f;
    constexpr float kGravity = 9.81f;

    // Jedna letici kostka. id se nikdy neopakuje a s poradim v poli roste.
    struct Cube
    {
        uint32_t id;
        Vec4 position;
        Vec4 velocity;
        float angle;       // natoceni kolem svisle osy, rad
        float spin;        // rad/s
        Core::Color color;
    };

    // Simulace: vsechno, co si logika pamatuje. Zustava na jejim vlakne a
    // nikam se nekopiruje.
    struct Fountain
    {
        std::vector<Cube> cubes;
        float rate = 200.0f;
        float pending = 0.0f;       // kolik kostek uz melo vzniknout (zlomek)
        uint32_t nextId = 1;
        uint32_t random = 12345;
    };

    // Kostka, jak ji potrebuje vykreslovani.
    struct VisibleCube
    {
        uint32_t id;       // parovani mezi dvema kroky
        Vec4 position;
        float angle;
        Core::Color color;
    };

    // Rostouci stav: kostek pribyva a ubyva, proto std::vector. Vsechno ostatni
    // je stejne jako u pevneho stavu.
    struct FountainState
    {
        std::vector<VisibleCube> cubes;

        // Stav mezi dvema kroky. out uz je kopii b, staci prepsat, co se
        // hybe. Kostky se paruji podle id: na zacatku i uprostred pole
        // mezitim nektere zmizely, takze index nestaci. Nova kostka zustane
        // tam, kde vznikla.
        friend void SlerpInto(FountainState& out, const FountainState& a, const FountainState& b, float t)
        {
            size_t fromIndex = 0;
            for (size_t i = 0; i < b.cubes.size(); ++i)
            {
                const VisibleCube& to = b.cubes[i];
                while (fromIndex < a.cubes.size() && a.cubes[fromIndex].id < to.id)
                {
                    ++fromIndex;
                }
                if (fromIndex == a.cubes.size())
                {
                    break;
                }
                const VisibleCube& from = a.cubes[fromIndex];
                if (from.id != to.id)
                {
                    continue;
                }
                out.cubes[i].position = Lerp(from.position, to.position, t);
                out.cubes[i].angle = from.angle + (to.angle - from.angle) * t;
            }
        }
    };

    // nahodne cislo <0, 1) (xorshift); stav generatoru patri do simulace
    float nextRandom(uint32_t& state)
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return static_cast<float>(state >> 8) / 16777216.0f;
    }

    struct Game
    {

        using Simulation = Fountain;   // meni ji update
        using State = FountainState;   // plni ho publishState, kresli buildDrawList

        float startRate = 200.0f;
        Assets::MeshInstance cube;
        Assets::MeshInstance ground;

        // Zavisi na stavu: nastaveni snimku a zem (s rezervou 16) a kostky.
        // Vola se na vlakne logiky pri kazdem kroku.
        size_t drawListCapacity(const FountainState& state) const
        {
            return 16 + state.cubes.size();
        }

        void setup(Host::SetupContext& context, Fountain& initial)
        {
            cube = Assets::MeshInstance{
                .mesh = context.resources.meshRegister(Geometry::MeshFactory::CreateCube(0.3f)),
            };
            ground = Assets::MeshInstance{
                .mesh = context.resources.meshRegister(Geometry::MeshFactory::CreateQuad(24.0f)),
                .localTransform = Mtx4::RotationX(-GLibpp::Math::deg2rad(90.0f)),
                .color = Core::Color(60, 80, 70),
            };
            initial.rate = startRate;
        }

        void update(Fountain& state, Host::LogicStep& step) const
        {
            const Input::Keyboard& keyboard = step.input.keyboard;
            if (keyboard.wasPressed(Input::KeyMap::KEY_ESC))
            {
                step.requestQuit();
            }
            if (keyboard.isDown(Input::KeyMap::KEY_UP))
            {
                state.rate *= 1.0f + step.dt;
            }
            if (keyboard.isDown(Input::KeyMap::KEY_DOWN))
            {
                state.rate /= 1.0f + step.dt;
            }
            state.rate = std::clamp(state.rate, kMinRate, kMaxRate);

            for (Cube& flying : state.cubes)
            {
                flying.velocity.y -= kGravity * step.dt;
                flying.position.x += flying.velocity.x * step.dt;
                flying.position.y += flying.velocity.y * step.dt;
                flying.position.z += flying.velocity.z * step.dt;
                flying.angle += flying.spin * step.dt;
            }
            // co dopadlo, zmizi; poradi podle id zustane
            std::erase_if(state.cubes, [](const Cube& flying) { return flying.position.y < 0.0f; });

            state.pending += state.rate * step.dt;
            while (state.pending >= 1.0f)
            {
                state.pending -= 1.0f;
                state.cubes.push_back(newCube(state));
            }
        }

        // kostka tryskajici z pocatku nahodnym smerem
        static Cube newCube(Fountain& state)
        {
            constexpr float kTwoPi = static_cast<float>(2.0 * GLibpp::Math::pi);
            const float direction = kTwoPi * nextRandom(state.random);
            const float outwardSpeed = 0.5f + 2.5f * nextRandom(state.random);
            const float upSpeed = 9.0f + 4.0f * nextRandom(state.random);
            const float spin = 6.0f * nextRandom(state.random) - 3.0f;
            const uint8_t blue = static_cast<uint8_t>(90 + 160 * nextRandom(state.random));
            const uint8_t red = static_cast<uint8_t>(blue / 3);
            const uint8_t green = static_cast<uint8_t>(blue * 3 / 4);
            const uint32_t id = state.nextId;
            ++state.nextId;
            return Cube{
                .id = id,
                .position = Vec4(0.0f, 0.0f, 0.0f, 1.0f),
                .velocity = Vec4(outwardSpeed * std::cos(direction), upSpeed, outwardSpeed * std::sin(direction), 0.0f),
                .angle = direction,
                .spin = spin,
                .color = Core::Color(red, green, blue),
            };
        }

        // Obraz simulace pro vykreslovani. V out je stary obraz, proto clear;
        // pamet pole zustane, takze se alokuje jen pri rustu.
        void publishState(const Fountain& fountain, FountainState& out) const
        {
            out.cubes.clear();
            for (const Cube& flying : fountain.cubes)
            {
                out.cubes.push_back(VisibleCube{
                    .id = flying.id,
                    .position = flying.position,
                    .angle = flying.angle,
                    .color = flying.color,
                });
            }
        }

        void buildDrawList(Render::DrawList& out, const FountainState& state, const Render::FrameInfo& frame) const
        {
            const Geometry::Camera camera(
                Vec4(0.0f, 7.0f, 19.0f, 1.0f),
                Vec4(0.0f, 4.0f, 0.0f, 1.0f),
                Vec4(0.0f, 1.0f, 0.0f, 0.0f),
                GLibpp::Math::deg2rad(45.0f), 0.1f, 100.0f);

            out.setFramebuffer(frame.framebuffer);
            out.setDepthbuffer(frame.depthbuffer);
            out.setView(camera.calculateViewMatrix());
            const float aspectRatio = frame.viewport.computeAspectRatio();
            out.setProjection(Mtx4::Perspective(camera.fovRad, aspectRatio, camera.nearZ, camera.farZ));
            out.setViewport(frame.viewport);
            out.clear(Core::Color(24, 28, 40));

            out.drawMesh(Mtx4::Identity(), ground);

            // barva je v kazde kostce, mesh a material spolecne - engine je
            // nakresli jednou davkou
            Assets::MeshInstance instance = cube;
            for (const VisibleCube& visible : state.cubes)
            {
                const Vec4& position = visible.position;
                const Mtx4 translation = Mtx4::Translation(position.x, position.y, position.z);
                const Mtx4 place = translation * Mtx4::RotationY(visible.angle);
                instance.color = visible.color;
                out.drawMesh(place, instance);
            }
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
        settings.title = "Fontana";

        // auto = CUDA, kdyz je v exe a na stroji odpovi, jinak DIB
        Host::BackendRequest backend = Host::BackendRequest::Auto;

        const std::vector<std::string> args = Platform::commandLineArgumentsUtf8();   // prvni je program
        for (size_t i = 1; i < args.size(); ++i)
        {
            const std::string name = args[i];
            if (name != "--backend" && name != "--present" && name != "--rate")
            {
                throw std::runtime_error("neznamy prepinac: " + name
                    + " (znam " + std::string(Host::kHostOptionsHelp) + " a --rate)");
            }
            if (++i == args.size())
            {
                throw std::runtime_error("prepinac " + name + " potrebuje hodnotu");
            }
            if (Host::applyHostOption(name, args[i], backend, settings.presenter))
            {
                continue;
            }
            if (name == "--rate")
            {
                const char* const end = args[i].data() + args[i].size();
                const auto result = std::from_chars(args[i].data(), end, game.startRate);
                const bool isNumber = result.ec == std::errc() && result.ptr == end;
                const bool inRange = game.startRate >= kMinRate && game.startRate <= kMaxRate;
                if (!isNumber || !inRange)
                {
                    throw std::runtime_error("--rate: '" + args[i] + "' neni cislo od 10 do 3000");
                }
                continue;
            }
        }

        Host::runWithBackend(game, settings, backend);
    }
    catch (const std::exception& error)
    {
        return Platform::reportFatalError(error.what(), "Fontana");
    }
    catch (...)
    {
        return Platform::reportFatalError("neznama chyba (vyjimka, ktera neni std::exception)", "Fontana");
    }

    return 0;
}
