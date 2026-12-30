// Kulicky - stovky kuli padaji do krabice a srazeji se. Priklad hry s vlastni
// simulaci (backlog Engine-19): rychlosti a mrizka sousedu zustavaji na vlakne
// logiky, vykreslovani dostane jen polohy a barvy. Simulace se nekopiruje -
// tady dokonce kopirovat nejde.
//
// Ovladani: mezernik kulicky vyhodi, sipky naklani krabici (smer tize),
// ESC nebo zavreni okna konec.
// Prepinace: --backend auto|dib|cuda|opengl|d3d12, --present auto|gdi|d3d11|d3d12, --pocet <10 az 600 kulicek>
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
#include <utility>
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
#include "MeshModifier.h"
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

    constexpr float kRadius = 0.4f;
    constexpr float kHalfBox = 4.0f;       // krabice: x, z v <-4, 4>, dno v y = 0; steny vedou i nad nakreslenou krabici
    constexpr float kGravity = 9.81f;
    constexpr float kTilt = 6.0f;          // vodorovna tize pri drzene sipce, m/s^2
    constexpr float kBounce = 0.45f;       // kolik rychlosti zustane po narazu
    constexpr float kRestSpeed = 0.6f;     // pomalejsi naraz se neodrazi, at se hromada uklidni
    constexpr float kFastSpeed = 8.0f;     // od teto rychlosti je kulicka cela oranzova
    constexpr int kSubsteps = 2;           // casti jednoho kroku logiky
    constexpr int kPasses = 6;             // kolikrat se v kazde projdou narazy: tlak hromady se siri po vrstvach
    constexpr int kMinCount = 10;
    constexpr int kMaxCount = 600;         // v Debugu se s vic kulickami krok nevejde do taktu logiky

    struct Ball
    {
        Vec4 position;
        Vec4 velocity;
    };

    // Simulace: vsechno, co si logika pamatuje. Vykreslovani ji nikdy nevidi a
    // engine ji nekopiruje - drzi jedinou, na vlakne logiky.
    struct BallWorld
    {
        std::vector<Ball> balls;
        uint32_t random = 12345;

        // Mrizka sousedu, prepocita se pred kazdym pruchodem narazu: kulicky bunky c
        // jsou sorted[cellStart[c]] az sorted[cellStart[c + 1] - 1].
        std::vector<uint32_t> cellStart;
        std::vector<uint32_t> sorted;

        BallWorld() = default;
        BallWorld(const BallWorld&) = delete;
        BallWorld& operator=(const BallWorld&) = delete;
    };

    struct VisibleBall
    {
        Vec4 position;
        Core::Color color;
    };

    // Obraz simulace pro vykreslovani. Kulicek je porad stejne a ve stejnem
    // poradi, takze se paruji podle indexu.
    struct BallsState
    {
        std::vector<VisibleBall> balls;

        friend void SlerpInto(BallsState& out, const BallsState& a, const BallsState& b, float t)
        {
            const size_t count = std::min(a.balls.size(), b.balls.size());
            for (size_t i = 0; i < count; ++i)
            {
                out.balls[i].position = Lerp(a.balls[i].position, b.balls[i].position, t);
            }
        }
    };

    // nahodne cislo <0, 1) (xorshift)
    float nextRandom(uint32_t& state)
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return static_cast<float>(state >> 8) / 16777216.0f;
    }

    // ---- fyzika ----

    // Bunka je o malo vetsi nez kulicka, takze po serazeni je kazdy dotyk v
    // sousedni bunce; co se posune behem pruchodu, dozene ten dalsi. Nad mrizkou (vyletle kulicky) plati posledni patro.
    constexpr float kCell = 2.0f * kRadius * 1.01f;
    constexpr int kCellsWide = static_cast<int>(2.0f * kHalfBox / kCell) + 1;
    constexpr int kCellsHigh = 32;

    int cellIndex(int x, int y, int z)
    {
        return (y * kCellsWide + z) * kCellsWide + x;
    }

    int cellAlong(float distance, int cells)
    {
        return std::clamp(static_cast<int>(distance / kCell), 0, cells - 1);
    }

    int cellX(const Ball& b)
    {
        return cellAlong(b.position.x + kHalfBox, kCellsWide);
    }

    int cellY(const Ball& b)
    {
        return cellAlong(b.position.y, kCellsHigh);
    }

    int cellZ(const Ball& b)
    {
        return cellAlong(b.position.z + kHalfBox, kCellsWide);
    }

    void sortIntoCells(BallWorld& world)
    {
        world.cellStart.assign(static_cast<size_t>(kCellsWide) * kCellsWide * kCellsHigh + 1, 0u);
        world.sorted.resize(world.balls.size());
        for (const Ball& b : world.balls)
        {
            ++world.cellStart[cellIndex(cellX(b), cellY(b), cellZ(b))];
        }
        uint32_t end = 0;
        for (uint32_t& start : world.cellStart)
        {
            end += start;
            start = end;
        }
        // odzadu: z konce kazde bunky se stane jeji zacatek
        for (uint32_t i = static_cast<uint32_t>(world.balls.size()); i-- > 0; )
        {
            const Ball& b = world.balls[i];
            world.sorted[--world.cellStart[cellIndex(cellX(b), cellY(b), cellZ(b))]] = i;
        }
    }

    // rychlost ve smeru normaly po narazu, kdyz pred nim byla speed < 0
    float bounced(float speed)
    {
        return -speed > kRestSpeed ? -speed * kBounce : 0.0f;
    }

    void collideWithBox(Ball& b)
    {
        constexpr float kWall = kHalfBox - kRadius;
        if (b.position.y < kRadius)
        {
            b.position.y = kRadius;
            if (b.velocity.y < 0.0f)
            {
                b.velocity.y = bounced(b.velocity.y);
            }
        }
        if (b.position.x < -kWall)
        {
            b.position.x = -kWall;
            if (b.velocity.x < 0.0f)
            {
                b.velocity.x = bounced(b.velocity.x);
            }
        }
        if (b.position.x > kWall)
        {
            b.position.x = kWall;
            if (b.velocity.x > 0.0f)
            {
                b.velocity.x = -bounced(-b.velocity.x);
            }
        }
        if (b.position.z < -kWall)
        {
            b.position.z = -kWall;
            if (b.velocity.z < 0.0f)
            {
                b.velocity.z = bounced(b.velocity.z);
            }
        }
        if (b.position.z > kWall)
        {
            b.position.z = kWall;
            if (b.velocity.z > 0.0f)
            {
                b.velocity.z = -bounced(-b.velocity.z);
            }
        }
    }

    // Dve stejne tezke kulicky: rozestoupi se a vymeni si rychlost ve smeru spojnice.
    void collidePair(Ball& a, Ball& b)
    {
        float nx = b.position.x - a.position.x, ny = b.position.y - a.position.y, nz = b.position.z - a.position.z;
        const float squared = nx * nx + ny * ny + nz * nz;
        if (squared >= 4.0f * kRadius * kRadius || squared < 1e-12f)
        {
            return;
        }
        const float distance = std::sqrt(squared);
        nx /= distance;
        ny /= distance;
        nz /= distance;

        const float push = 0.5f * (2.0f * kRadius - distance);
        a.position.x -= nx * push;
        a.position.y -= ny * push;
        a.position.z -= nz * push;
        b.position.x += nx * push;
        b.position.y += ny * push;
        b.position.z += nz * push;

        const float speed = (b.velocity.x - a.velocity.x) * nx + (b.velocity.y - a.velocity.y) * ny + (b.velocity.z - a.velocity.z) * nz;
        if (speed >= 0.0f)
        {
            return;   // uz se vzdaluji
        }
        const float change = 0.5f * (bounced(speed) - speed);
        a.velocity.x -= nx * change;
        a.velocity.y -= ny * change;
        a.velocity.z -= nz * change;
        b.velocity.x += nx * change;
        b.velocity.y += ny * change;
        b.velocity.z += nz * change;
    }

    void collideBalls(BallWorld& world)
    {
        for (uint32_t i = 0; i < world.balls.size(); ++i)
        {
            Ball& a = world.balls[i];
            const int cx = cellX(a), cy = cellY(a), cz = cellZ(a);
            for (int y = std::max(cy - 1, 0); y <= std::min(cy + 1, kCellsHigh - 1); ++y)
            {
                for (int z = std::max(cz - 1, 0); z <= std::min(cz + 1, kCellsWide - 1); ++z)
                {
                    for (int x = std::max(cx - 1, 0); x <= std::min(cx + 1, kCellsWide - 1); ++x)
                    {
                        const int cell = cellIndex(x, y, z);
                        for (uint32_t k = world.cellStart[cell]; k < world.cellStart[cell + 1]; ++k)
                        {
                            if (world.sorted[k] > i)
                            {
                                collidePair(a, world.balls[world.sorted[k]]);   // kazda dvojice jednou
                            }
                        }
                    }
                }
            }
        }
    }

    struct Game
    {

        using Simulation = BallWorld;   // meni ji update
        using State = BallsState;       // plni ho publishState, kresli buildDrawList

        int count = 400;

        Assets::MeshInstance ball;
        Assets::MeshInstance ground;
        Assets::MeshInstance box;

        // nastaveni snimku, zem a krabice (s rezervou 16) a kulicky
        size_t drawListCapacity(const BallsState& state) const
        {
            return 16 + state.balls.size();
        }

        void setup(Host::SetupContext& context, BallWorld& world)
        {
            const Assets::MaterialHandle lines = context.resources.materialRegister(Assets::Material{ .wireframe = true });
            // kulicka ma jen 80 trojuhelniku; obla vypada diky normalam vrcholu
            Geometry::MeshData sphere = Geometry::MeshFactory::CreateIcosphere(kRadius, 1);
            Geometry::MeshModifier::SmoothNormals(sphere);
            ball = Assets::MeshInstance{
                .mesh = context.resources.meshRegister(std::move(sphere)),
                .material = context.resources.materialRegister({ .shader = Assets::FragmentShaderId::SmoothLambert }) };
            ground = Assets::MeshInstance{
                .mesh = context.resources.meshRegister(Geometry::MeshFactory::CreateQuad(2.0f * kHalfBox)),
                .localTransform = Mtx4::RotationX(-GLibpp::Math::deg2rad(90.0f)),
                .color = Core::Color(60, 80, 70) };
            box = Assets::MeshInstance{
                .mesh = context.resources.meshRegister(Geometry::MeshFactory::CreateCube(2.0f * kHalfBox)),
                .localTransform = Mtx4::Translation(0.0f, kHalfBox, 0.0f),
                .color = Core::Color(120, 130, 150),
                .material = lines };

            // po patrech nad dnem, s drobnou odchylkou, at se hromada rozpadne
            constexpr float kSpacing = 2.2f * kRadius;
            constexpr int kPerRow = static_cast<int>((2.0f * kHalfBox - 2.0f * kRadius) / kSpacing);
            world.balls.reserve(count);
            for (int i = 0; i < count; ++i)
            {
                const auto place = [&](int index)
                {
                    return -kHalfBox + 1.5f * kRadius + static_cast<float>(index) * kSpacing + 0.1f * nextRandom(world.random);
                };
                const float x = place(i % kPerRow), z = place(i / kPerRow % kPerRow);
                const float y = 2.0f + static_cast<float>(i / (kPerRow * kPerRow)) * kSpacing;
                world.balls.push_back(Ball{ .position = Vec4(x, y, z, 1.0f), .velocity = Vec4(0.0f, 0.0f, 0.0f, 0.0f) });
            }
        }

        void update(BallWorld& world, Host::LogicStep& step) const
        {
            const auto& keyboard = step.input.keyboard;
            if (keyboard.wasPressed(Input::KeyMap::KEY_ESC))
            {
                step.requestQuit();
            }

            if (keyboard.wasPressed(Input::KeyMap::KEY_SPACE))
            {
                for (Ball& b : world.balls)
                {
                    b.velocity.x += 6.0f * nextRandom(world.random) - 3.0f;
                    b.velocity.y += 5.0f + 6.0f * nextRandom(world.random);
                    b.velocity.z += 6.0f * nextRandom(world.random) - 3.0f;
                }
            }

            const auto held = [&](Input::KeyMap key) { return keyboard.isDown(key) ? kTilt : 0.0f; };
            const float pullX = held(Input::KeyMap::KEY_RIGHT) - held(Input::KeyMap::KEY_LEFT);
            const float pullZ = held(Input::KeyMap::KEY_DOWN) - held(Input::KeyMap::KEY_UP);

            const float dt = step.dt / kSubsteps;
            for (int part = 0; part < kSubsteps; ++part)
            {
                for (Ball& b : world.balls)
                {
                    b.velocity.x += pullX * dt;
                    b.velocity.y -= kGravity * dt;
                    b.velocity.z += pullZ * dt;
                    b.position.x += b.velocity.x * dt;
                    b.position.y += b.velocity.y * dt;
                    b.position.z += b.velocity.z * dt;
                }
                for (int pass = 0; pass < kPasses; ++pass)
                {
                    sortIntoCells(world);   // znovu: predchozi pruchod kulicky posunul
                    collideBalls(world);
                    for (Ball& b : world.balls)
                    {
                        collideWithBox(b);   // posledni, at zadna neskonci za stenou
                    }
                }
            }
        }

        // Obraz simulace: poloha a barva spocitana z rychlosti. V out je stary
        // obraz, proto clear; pamet pole zustane, takze se za behu nealokuje.
        void publishState(const BallWorld& world, BallsState& out) const
        {
            out.balls.clear();
            for (const Ball& b : world.balls)
            {
                const float speed = std::sqrt(b.velocity.x * b.velocity.x + b.velocity.y * b.velocity.y + b.velocity.z * b.velocity.z);
                const float heat = std::min(speed / kFastSpeed, 1.0f);
                const auto mix = [heat](float slow, float fast) { return static_cast<uint8_t>(slow + (fast - slow) * heat); };
                out.balls.push_back(VisibleBall{ .position = b.position, .color = Core::Color(mix(60, 255), mix(110, 150), mix(200, 50)) });
            }
        }

        void buildDrawList(Render::DrawList& out, const BallsState& state, const Render::FrameInfo& frame) const
        {
            const Geometry::Camera camera(
                Vec4(3.0f, 9.0f, 15.0f, 1.0f),
                Vec4(0.0f, 2.5f, 0.0f, 1.0f),
                Vec4(0.0f, 1.0f, 0.0f, 0.0f),
                GLibpp::Math::deg2rad(45.0f), 0.1f, 100.0f);

            out.setFramebuffer(frame.framebuffer);
            out.setDepthbuffer(frame.depthbuffer);
            out.setView(camera.calculateViewMatrix());
            out.setProjection(Mtx4::Perspective(camera.fovRad, frame.viewport.computeAspectRatio(), camera.nearZ, camera.farZ));
            out.setViewport(frame.viewport);
            out.clear(Core::Color(24, 28, 40));

            // barva je v kazde kulicce, mesh a material spolecne - jedna davka
            out.drawMesh(Mtx4::Identity(), ground);
            Assets::MeshInstance instance = ball;
            for (const VisibleBall& b : state.balls)
            {
                instance.color = b.color;
                out.drawMesh(Mtx4::Translation(b.position.x, b.position.y, b.position.z), instance);
            }
            out.drawMesh(Mtx4::Identity(), box);   // cary neresi hloubku, proto posledni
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
        settings.title = "Kulicky";

        // auto = CUDA, kdyz je v exe a na stroji odpovi, jinak DIB
        Host::BackendRequest backend = Host::BackendRequest::Auto;

        const std::vector<std::string> args = Platform::commandLineArgumentsUtf8();   // prvni je program
        for (size_t i = 1; i < args.size(); ++i)
        {
            const std::string name = args[i];
            if (name != "--backend" && name != "--present" && name != "--pocet")
            {
                throw std::runtime_error("neznamy prepinac: " + name + " (znam " + std::string(Host::kHostOptionsHelp) + " a --pocet)");
            }
            if (++i == args.size())
            {
                throw std::runtime_error("prepinac " + name + " potrebuje hodnotu");
            }
            if (Host::applyHostOption(name, args[i], backend, settings.presenter))
            {
                continue;
            }
            if (name == "--pocet")
            {
                const char* const end = args[i].data() + args[i].size();
                const auto result = std::from_chars(args[i].data(), end, game.count);
                if (result.ec != std::errc() || result.ptr != end || game.count < kMinCount || game.count > kMaxCount)
                {
                    throw std::runtime_error("--pocet: '" + args[i] + "' neni cele cislo od 10 do 600");
                }
                continue;
            }
        }

        Host::runWithBackend(game, settings, backend);
    }
    catch (const std::exception& error)
    {
        return Platform::reportFatalError(error.what(), "Kulicky");
    }
    catch (...)
    {
        return Platform::reportFatalError("neznama chyba (vyjimka, ktera neni std::exception)", "Kulicky");
    }

    return 0;
}
