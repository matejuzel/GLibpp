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
    // sousedni bunce; co se posune behem pruchodu, dozene ten dalsi. Nad
    // mrizkou (vyletle kulicky) plati posledni patro.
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

    int cellX(const Ball& ball)
    {
        return cellAlong(ball.position.x + kHalfBox, kCellsWide);
    }

    int cellY(const Ball& ball)
    {
        return cellAlong(ball.position.y, kCellsHigh);
    }

    int cellZ(const Ball& ball)
    {
        return cellAlong(ball.position.z + kHalfBox, kCellsWide);
    }

    int cellOf(const Ball& ball)
    {
        return cellIndex(cellX(ball), cellY(ball), cellZ(ball));
    }

    void sortIntoCells(BallWorld& world)
    {
        constexpr size_t kCellCount = static_cast<size_t>(kCellsWide) * kCellsWide * kCellsHigh;
        world.cellStart.assign(kCellCount + 1, 0u);
        world.sorted.resize(world.balls.size());
        // kolik kulicek je v kazde bunce, pak kde konci jeji usek
        for (const Ball& ball : world.balls)
        {
            ++world.cellStart[cellOf(ball)];
        }
        uint32_t end = 0;
        for (uint32_t& start : world.cellStart)
        {
            end += start;
            start = end;
        }
        // odzadu: z konce kazde bunky se stane jeji zacatek
        for (uint32_t i = static_cast<uint32_t>(world.balls.size()); i-- > 0;)
        {
            uint32_t& start = world.cellStart[cellOf(world.balls[i])];
            --start;
            world.sorted[start] = i;
        }
    }

    // rychlost ve smeru normaly po narazu, kdyz pred nim byla speed < 0
    float bounced(float speed)
    {
        const bool fastEnough = -speed > kRestSpeed;
        return fastEnough ? -speed * kBounce : 0.0f;
    }

    // Jedna slozka polohy a rychlosti: niz nez lowest kulicka nesmi.
    void collideWithLowerWall(float& position, float& velocity, float lowest)
    {
        if (position >= lowest)
        {
            return;
        }
        position = lowest;
        if (velocity < 0.0f)
        {
            velocity = bounced(velocity);
        }
    }

    void collideWithUpperWall(float& position, float& velocity, float highest)
    {
        if (position <= highest)
        {
            return;
        }
        position = highest;
        if (velocity > 0.0f)
        {
            velocity = -bounced(-velocity);
        }
    }

    void collideWithBox(Ball& ball)
    {
        constexpr float kWall = kHalfBox - kRadius;
        collideWithLowerWall(ball.position.y, ball.velocity.y, kRadius);   // dno; shora je krabice otevrena
        collideWithLowerWall(ball.position.x, ball.velocity.x, -kWall);
        collideWithUpperWall(ball.position.x, ball.velocity.x, kWall);
        collideWithLowerWall(ball.position.z, ball.velocity.z, -kWall);
        collideWithUpperWall(ball.position.z, ball.velocity.z, kWall);
    }

    float dot(const Vec4& a, const Vec4& b)
    {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }

    // Dve stejne tezke kulicky: rozestoupi se a vymeni si rychlost ve smeru spojnice.
    void collidePair(Ball& a, Ball& b)
    {
        constexpr float kTouching = 2.0f * kRadius;
        const Vec4 offset = b.position - a.position;
        const float distanceSquared = dot(offset, offset);
        if (distanceSquared >= kTouching * kTouching || distanceSquared < 1e-12f)
        {
            return;   // nedotykaji se, nebo jsou na stejnem miste a smer spojnice neni
        }
        const float distance = std::sqrt(distanceSquared);
        const Vec4 normal(offset.x / distance, offset.y / distance, offset.z / distance, 0.0f);   // od a k b

        const Vec4 push = normal * (0.5f * (kTouching - distance));
        a.position = a.position - push;
        b.position = b.position + push;

        const float approachSpeed = dot(b.velocity - a.velocity, normal);
        if (approachSpeed >= 0.0f)
        {
            return;   // uz se vzdaluji
        }
        const Vec4 change = normal * (0.5f * (bounced(approachSpeed) - approachSpeed));
        a.velocity = a.velocity - change;
        b.velocity = b.velocity + change;
    }

    // Narazy jedne kulicky s kulickami jedne bunky; kazda dvojice jen jednou.
    void collideWithCell(BallWorld& world, uint32_t ballIndex, int cell)
    {
        const uint32_t end = world.cellStart[cell + 1];
        for (uint32_t i = world.cellStart[cell]; i < end; ++i)
        {
            const uint32_t otherIndex = world.sorted[i];
            if (otherIndex > ballIndex)
            {
                collidePair(world.balls[ballIndex], world.balls[otherIndex]);
            }
        }
    }

    void collideBalls(BallWorld& world)
    {
        for (uint32_t i = 0; i < world.balls.size(); ++i)
        {
            const Ball& ball = world.balls[i];
            // bunka kulicky a vsechny kolem ni
            const int cellColumn = cellX(ball);
            const int cellLayer = cellY(ball);
            const int cellRow = cellZ(ball);
            const int lastX = std::min(cellColumn + 1, kCellsWide - 1);
            const int lastY = std::min(cellLayer + 1, kCellsHigh - 1);
            const int lastZ = std::min(cellRow + 1, kCellsWide - 1);
            for (int y = std::max(cellLayer - 1, 0); y <= lastY; ++y)
            {
                for (int z = std::max(cellRow - 1, 0); z <= lastZ; ++z)
                {
                    for (int x = std::max(cellColumn - 1, 0); x <= lastX; ++x)
                    {
                        collideWithCell(world, i, cellIndex(x, y, z));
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
            const Assets::MaterialHandle lines = context.resources.materialRegister({ .wireframe = true });
            const Assets::MaterialHandle smooth = context.resources.materialRegister({
                .shader = Assets::FragmentShaderId::SmoothLambert,
            });
            // kulicka ma jen 80 trojuhelniku; obla vypada diky normalam vrcholu
            Geometry::MeshData sphere = Geometry::MeshFactory::CreateIcosphere(kRadius, 1);
            Geometry::MeshModifier::SmoothNormals(sphere);
            ball = Assets::MeshInstance{
                .mesh = context.resources.meshRegister(std::move(sphere)),
                .material = smooth,
            };
            ground = Assets::MeshInstance{
                .mesh = context.resources.meshRegister(Geometry::MeshFactory::CreateQuad(2.0f * kHalfBox)),
                .localTransform = Mtx4::RotationX(-GLibpp::Math::deg2rad(90.0f)),
                .color = Core::Color(60, 80, 70),
            };
            box = Assets::MeshInstance{
                .mesh = context.resources.meshRegister(Geometry::MeshFactory::CreateCube(2.0f * kHalfBox)),
                .localTransform = Mtx4::Translation(0.0f, kHalfBox, 0.0f),
                .color = Core::Color(120, 130, 150),
                .material = lines,
            };

            // po patrech nad dnem, s drobnou odchylkou, at se hromada rozpadne
            constexpr float kSpacing = 2.2f * kRadius;
            constexpr float kFirst = -kHalfBox + 1.5f * kRadius;   // stred prvni kulicky v rade
            constexpr int kPerRow = static_cast<int>((2.0f * kHalfBox - 2.0f * kRadius) / kSpacing);
            world.balls.reserve(count);
            for (int i = 0; i < count; ++i)
            {
                const int column = i % kPerRow;
                const int row = i / kPerRow % kPerRow;
                const int layer = i / (kPerRow * kPerRow);
                const float x = kFirst + static_cast<float>(column) * kSpacing + 0.1f * nextRandom(world.random);
                const float z = kFirst + static_cast<float>(row) * kSpacing + 0.1f * nextRandom(world.random);
                const float y = 2.0f + static_cast<float>(layer) * kSpacing;
                world.balls.push_back(Ball{
                    .position = Vec4(x, y, z, 1.0f),
                    .velocity = Vec4(0.0f, 0.0f, 0.0f, 0.0f),
                });
            }
        }

        void update(BallWorld& world, Host::LogicStep& step) const
        {
            const Input::Keyboard& keyboard = step.input.keyboard;
            if (keyboard.wasPressed(Input::KeyMap::KEY_ESC))
            {
                step.requestQuit();
            }

            if (keyboard.wasPressed(Input::KeyMap::KEY_SPACE))
            {
                for (Ball& thrown : world.balls)
                {
                    thrown.velocity.x += 6.0f * nextRandom(world.random) - 3.0f;
                    thrown.velocity.y += 5.0f + 6.0f * nextRandom(world.random);
                    thrown.velocity.z += 6.0f * nextRandom(world.random) - 3.0f;
                }
            }

            const auto held = [&](Input::KeyMap key) { return keyboard.isDown(key) ? kTilt : 0.0f; };
            const float pullX = held(Input::KeyMap::KEY_RIGHT) - held(Input::KeyMap::KEY_LEFT);
            const float pullZ = held(Input::KeyMap::KEY_DOWN) - held(Input::KeyMap::KEY_UP);

            const float dt = step.dt / kSubsteps;
            for (int part = 0; part < kSubsteps; ++part)
            {
                for (Ball& moving : world.balls)
                {
                    moving.velocity.x += pullX * dt;
                    moving.velocity.y -= kGravity * dt;
                    moving.velocity.z += pullZ * dt;
                    moving.position.x += moving.velocity.x * dt;
                    moving.position.y += moving.velocity.y * dt;
                    moving.position.z += moving.velocity.z * dt;
                }
                for (int pass = 0; pass < kPasses; ++pass)
                {
                    sortIntoCells(world);   // znovu: predchozi pruchod kulicky posunul
                    collideBalls(world);
                    for (Ball& moved : world.balls)
                    {
                        collideWithBox(moved);   // posledni, at zadna neskonci za stenou
                    }
                }
            }
        }

        // Obraz simulace: poloha a barva spocitana z rychlosti. V out je stary
        // obraz, proto clear; pamet pole zustane, takze se za behu nealokuje.
        void publishState(const BallWorld& world, BallsState& out) const
        {
            out.balls.clear();
            for (const Ball& simulated : world.balls)
            {
                const float speed = std::sqrt(dot(simulated.velocity, simulated.velocity));
                out.balls.push_back(VisibleBall{
                    .position = simulated.position,
                    .color = speedColor(speed),
                });
            }
        }

        // stojici kulicka je modra, rychla oranzova
        static Core::Color speedColor(float speed)
        {
            const float heat = std::min(speed / kFastSpeed, 1.0f);
            const auto mix = [heat](float slow, float fast)
            {
                return static_cast<uint8_t>(slow + (fast - slow) * heat);
            };
            const uint8_t red = mix(60.0f, 255.0f);
            const uint8_t green = mix(110.0f, 150.0f);
            const uint8_t blue = mix(200.0f, 50.0f);
            return Core::Color(red, green, blue);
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
            const float aspectRatio = frame.viewport.computeAspectRatio();
            out.setProjection(Mtx4::Perspective(camera.fovRad, aspectRatio, camera.nearZ, camera.farZ));
            out.setViewport(frame.viewport);
            out.clear(Core::Color(24, 28, 40));

            // barva je v kazde kulicce, mesh a material spolecne - jedna davka
            out.drawMesh(Mtx4::Identity(), ground);
            Assets::MeshInstance instance = ball;
            for (const VisibleBall& visible : state.balls)
            {
                const Vec4& position = visible.position;
                instance.color = visible.color;
                out.drawMesh(Mtx4::Translation(position.x, position.y, position.z), instance);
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
                throw std::runtime_error("neznamy prepinac: " + name
                    + " (znam " + std::string(Host::kHostOptionsHelp) + " a --pocet)");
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
                const bool isNumber = result.ec == std::errc() && result.ptr == end;
                const bool inRange = game.count >= kMinCount && game.count <= kMaxCount;
                if (!isNumber || !inRange)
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
