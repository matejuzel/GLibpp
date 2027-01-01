// Pevny svet a pohyb v nem (backlog Funkce-62, Funkce-67): CollisionWorld,
// moveCharacter, moveSphere a sweepSphere z Engine/Physics/Collision, a
// Geometry::nearPlaneFor.
//
// Testy vychazeji ze smlouvy u deklaraci: co dotaz najde se porovnava s
// prohledanim vsech trojuhelniku, pohyb s vypoctem z rozmeru postavy a sveta
// (volny pad, vzdalenost od steny, vyska svahu).

#include "TestRunner.h"
#include "HeapOps.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "Character.h"
#include "CollisionWorld.h"
#include "Contract.h"
#include "Mathematics.h"
#include "MeshData.h"
#include "Camera.h"
#include "SphereMotion.h"
#include "TaskSystem.h"
#include "TriangleGeometry.h"
#include "Mtx4.h"
#include "Vec4.h"

using GLibppTests::check;
using GLibppTests::nearlyEqual;
using GLibpp::Physics::CharacterShape;
using GLibpp::Physics::CharacterState;
using GLibpp::Physics::CollisionBox;
using GLibpp::Physics::CollisionTriangle;
using GLibpp::Physics::CollisionWorld;
using GLibpp::Physics::distanceToNearest;
using GLibpp::Physics::moveCharacter;
using GLibpp::Physics::moveSphere;
using GLibpp::Physics::SweepHit;
using GLibpp::Physics::sweepSphere;

namespace
{

    using Triangles = std::vector<CollisionTriangle>;

    constexpr float kStep = 1.0f / 60.0f;
    constexpr float kFar = 50.0f;   // polovina podlahy

    // stale stejna nahodna cisla
    class Random
    {
    public:

        float between(float low, float high)
        {
            m_state = m_state * 1664525u + 1013904223u;
            return low + (high - low) * (float(m_state >> 8) / 16777216.0f);
        }

    private:

        uint32_t m_state = 1;
    };

    void addQuad(Triangles& out, const Vec4& a, const Vec4& b, const Vec4& c, const Vec4& d)
    {
        out.push_back({ a, b, c });
        out.push_back({ a, c, d });
    }

    void addFloor(Triangles& out, float y)
    {
        addQuad(out, Vec4(-kFar, y, -kFar), Vec4(-kFar, y, kFar), Vec4(kFar, y, kFar), Vec4(kFar, y, -kFar));
    }

    void addBox(Triangles& out, const Vec4& min, const Vec4& max)
    {
        const auto corner = [&](int i)
        {
            return Vec4((i & 1) ? max.x : min.x, (i & 2) ? max.y : min.y, (i & 4) ? max.z : min.z);
        };
        const int sides[6][4] = {
            { 0, 1, 3, 2 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 3, 7, 5 },
        };
        for (const auto& side : sides)
        {
            addQuad(out, corner(side[0]), corner(side[1]), corner(side[2]), corner(side[3]));
        }
    }

    // tenka stena v rovine x
    void addWall(Triangles& out, float x, float low, float high)
    {
        addQuad(out, Vec4(x, low, -kFar), Vec4(x, high, -kFar), Vec4(x, high, kFar), Vec4(x, low, kFar));
    }

    // svah stoupajici podel +X od x = 0, vyska 0
    void addSlope(Triangles& out, float degrees, float length)
    {
        const float rise = length * std::tan(GLibpp::Math::deg2rad(degrees));
        addQuad(out, Vec4(0.0f, 0.0f, -kFar), Vec4(0.0f, 0.0f, kFar),
            Vec4(length, rise, kFar), Vec4(length, rise, -kFar));
    }

    // totez jako addSlope s podlahou, ale z ctvercu o strane cell
    CollisionWorld gridSlope(float degrees, float cell)
    {
        Triangles triangles;
        addFloor(triangles, 0.0f);
        const float rise = std::tan(GLibpp::Math::deg2rad(degrees));
        const int columns = int(10.0f / cell);
        const int rows = int(20.0f / cell);
        for (int column = 0; column < columns; ++column)
        {
            for (int row = 0; row < rows; ++row)
            {
                const float x = float(column) * cell;
                const float z = float(row) * cell - 5.0f;
                addQuad(triangles, Vec4(x, x * rise, z), Vec4(x, x * rise, z + cell),
                    Vec4(x + cell, (x + cell) * rise, z + cell), Vec4(x + cell, (x + cell) * rise, z));
            }
        }
        return CollisionWorld(triangles);
    }

    CharacterState standingAt(float x, float y, float z = 0.0f)
    {
        CharacterState state;
        state.feet = Vec4(x, y, z, 1.0f);
        state.grounded = true;
        return state;
    }

    CharacterState walk(const CollisionWorld& world, const CharacterShape& shape, CharacterState state,
        const Vec4& velocity, float seconds)
    {
        const int steps = int(std::lround(seconds / kStep));
        for (int i = 0; i < steps; ++i)
        {
            state = moveCharacter(world, shape, state, velocity, kStep);
        }
        return state;
    }

    bool sameState(const CharacterState& a, const CharacterState& b)
    {
        return a.feet.x == b.feet.x && a.feet.y == b.feet.y && a.feet.z == b.feet.z
            && a.fallSpeed == b.fallSpeed && a.grounded == b.grounded;
    }

    std::string at(const CharacterState& state)
    {
        return " (" + std::to_string(state.feet.x) + ", " + std::to_string(state.feet.y) + ", "
            + std::to_string(state.feet.z) + ")";
    }

    // ---- svet ----

    void testWorldQuery()
    {
        Random random;
        Triangles triangles;
        for (int i = 0; i < 2000; ++i)
        {
            const Vec4 center(random.between(-50, 50), random.between(-5, 5), random.between(-50, 50));
            const auto corner = [&]()
            {
                const float x = center.x + random.between(-3, 3);
                const float y = center.y + random.between(-3, 3);
                const float z = center.z + random.between(-3, 3);
                return Vec4(x, y, z);
            };
            const Vec4 a = corner();
            const Vec4 b = corner();
            const Vec4 c = corner();
            triangles.push_back({ a, b, c });
        }
        const CollisionWorld world(triangles);
        check(world.triangleCount() == triangles.size(), "svet: ma vsechny trojuhelniky");

        bool same = true;
        size_t foundTotal = 0;
        for (int i = 0; i < 300; ++i)
        {
            const Vec4 low(random.between(-55, 50), random.between(-8, 5), random.between(-55, 50));
            const CollisionBox box{
                .min = low,
                .max = low + Vec4(random.between(0, 9), random.between(0, 9), random.between(0, 9)),
            };
            // trojuhelnik poznava soucet jeho x, nahodne se neopakuje
            std::vector<float> expected;
            for (const CollisionTriangle& t : triangles)
            {
                const bool touches = std::min({ t.a.x, t.b.x, t.c.x }) <= box.max.x
                    && std::max({ t.a.x, t.b.x, t.c.x }) >= box.min.x
                    && std::min({ t.a.y, t.b.y, t.c.y }) <= box.max.y
                    && std::max({ t.a.y, t.b.y, t.c.y }) >= box.min.y
                    && std::min({ t.a.z, t.b.z, t.c.z }) <= box.max.z
                    && std::max({ t.a.z, t.b.z, t.c.z }) >= box.min.z;
                if (touches)
                {
                    expected.push_back(t.a.x + t.b.x + t.c.x);
                }
            }
            std::vector<float> found;
            world.visitNear(box, [&](const CollisionTriangle& t) { found.push_back(t.a.x + t.b.x + t.c.x); });
            std::sort(expected.begin(), expected.end());
            std::sort(found.begin(), found.end());
            same = same && found == expected;
            foundTotal += found.size();
        }
        check(same, "svet: dotaz najde prave ty trojuhelniky, jejichz obalka se kvadru dotyka, kazdy jednou");
        check(foundTotal > 300, "svet: dotazy neco nasly");
    }

    // stavba na vice vlaknech da tentyz strom: stejne dotazy vrati totez ve stejnem poradi
    void testWorldOnThreads()
    {
        for (const size_t count : { size_t(1), size_t(4), size_t(5), size_t(9), size_t(37), size_t(1000), size_t(50000) })
        {
            std::mt19937 random(7);
            std::uniform_real_distribution<float> place(-100.0f, 100.0f);
            Triangles triangles;
            for (size_t i = 0; i < count; ++i)
            {
                const Vec4 a(place(random), place(random), place(random));
                triangles.push_back({ a, a + Vec4(1.0f, 0.0f, 0.0f, 0.0f), a + Vec4(0.0f, 1.0f, 0.5f, 0.0f) });
            }
            const auto visitsOf = [](const CollisionWorld& world, float reach)
            {
                std::vector<float> order;
                const CollisionBox box{ .min = Vec4(-reach, -reach, -reach), .max = Vec4(reach, reach, reach) };
                world.visitNear(box, [&](const CollisionTriangle& t) { order.insert(order.end(), { t.a.x, t.a.y, t.a.z }); });
                return order;
            };
            const CollisionWorld alone(triangles);
            bool same = visitsOf(alone, 200.0f).size() == count * 3;
            for (const uint32_t threads : { 1u, 3u, 8u })
            {
                GLibpp::Core::TaskSystem tasks(threads);
                const CollisionWorld shared(triangles, tasks);
                same = same && visitsOf(shared, 200.0f) == visitsOf(alone, 200.0f) && visitsOf(shared, 30.0f) == visitsOf(alone, 30.0f);
            }
            check(same, "svet: postaveny na vice vlaknech je stejny, trojuhelniku " + std::to_string(count));
        }
    }

    void testWorldInput()
    {
        const CollisionBox everything{ .min = Vec4(-1e6f, -1e6f, -1e6f), .max = Vec4(1e6f, 1e6f, 1e6f) };
        int visited = 0;
        const auto count = [&](const CollisionTriangle&) { ++visited; };
        CollisionWorld().visitNear(everything, count);
        CollisionWorld(Triangles{}).visitNear(everything, count);
        check(visited == 0, "svet: prazdny je platny a nic v nem neni");

        const float infinity = std::numeric_limits<float>::infinity();
        const float notNumber = std::numeric_limits<float>::quiet_NaN();
        const Triangles strange = {
            { Vec4(0, 0, 0), Vec4(1, 0, 0), Vec4(2, 0, 0) },
            { Vec4(1, 1, 1), Vec4(1, 1, 1), Vec4(1, 1, 1) },
            { Vec4(0, 0, 0), Vec4(infinity, 0.0f, 0.0f), Vec4(0, 0, 1) },
            { Vec4(0.0f, notNumber, 0.0f), Vec4(1, 0, 0), Vec4(0, 0, 1) },
            { Vec4(0, 0, 0), Vec4(1, 0, 0), Vec4(0, 0, 1) },
        };
        check(CollisionWorld(strange).triangleCount() == 1, "svet: vynecha trojuhelniky bez plochy a nekonecne");

        GLibpp::Geometry::MeshData mesh;
        mesh.positions = { Vec4(0, 0, 0), Vec4(1, 0, 0), Vec4(0, 1, 0), Vec4(0, 0, 1) };
        mesh.indices = { 0, 1, 2, 0, 3, 1 };
        Triangles placed;
        appendTriangles(placed, mesh, Mtx4::Identity().translate(10.0f, 20.0f, 30.0f));
        appendTriangles(placed, mesh, Mtx4::Identity());
        const bool right = placed.size() == 4 && placed[0].b.x == 11.0f && placed[0].b.y == 20.0f
            && placed[1].b.z == 31.0f && placed[2].b.x == 1.0f;
        check(right, "svet: appendTriangles prida mesh umisteny matici");

        // tisice malych kusu: pole roste po nasobcich, ne s kazdym kusem
        Triangles many;
        int moves = 0;
        for (int i = 0; i < 2000; ++i)
        {
            const CollisionTriangle* const before = many.data();
            appendTriangles(many, mesh, Mtx4::Identity());
            moves += many.data() != before ? 1 : 0;
        }
        check(many.size() == 4000 && moves < 100, "svet: skladat ho z tisicu kusu se nekopiruje pokazde cely");

        GLibpp::Core::ScopedContractAssertsOff releaseBehaviour;
        mesh.indices.push_back(99);
        appendTriangles(placed, mesh, Mtx4::Identity());
        check(placed.size() == 4, "svet: neplatny mesh neprida nic");
    }

    // ---- koule a kamera ----

    float distanceTo(const Triangles& triangles, const Vec4& point)
    {
        float nearest = std::numeric_limits<float>::max();
        for (const CollisionTriangle& triangle : triangles)
        {
            const Vec4 closest = GLibpp::Physics::detail::closestOnTriangle(point, triangle);
            nearest = std::min(nearest, GLibpp::Physics::detail::lengthOf(point - closest));
        }
        return nearest;
    }

    Triangles randomTriangles(Random& random, int count)
    {
        Triangles triangles;
        for (int i = 0; i < count; ++i)
        {
            const auto direction = [&]()
            {
                return Vec4(random.between(-3, 3), random.between(-3, 3), random.between(-3, 3), 0.0f);
            };
            const Vec4 a = Vec4(0.0f, 0.0f, 0.0f, 1.0f) + direction() * 3.0f;
            const Vec4 b = a + direction();
            const Vec4 c = a + direction();
            triangles.push_back({ a, b, c });
        }
        return triangles;
    }

    // Naraz se pozna podle vzdalenosti: na ceste nikde bliz nez polomer, v miste narazu presne polomer.
    void testSweep()
    {
        Random random;
        const Triangles triangles = randomTriangles(random, 60);
        const CollisionWorld world(triangles);
        bool pathIsFree = true;
        bool touches = true;
        bool normalPointsAway = true;
        int hits = 0;
        int misses = 0;
        for (int i = 0; i < 400; ++i)
        {
            const float radius = random.between(0.05f, 0.8f);
            const Vec4 from(random.between(-12, 12), random.between(-12, 12), random.between(-12, 12), 1.0f);
            const Vec4 move(random.between(-15, 15), random.between(-15, 15), random.between(-15, 15), 0.0f);
            if (distanceTo(triangles, from) < radius)
            {
                continue;
            }
            const std::optional<SweepHit> hit = sweepSphere(world, radius, from, move);
            const float reached = hit ? hit->fraction : 1.0f;
            for (int k = 0; k <= 60; ++k)
            {
                const Vec4 center = from + move * (reached * float(k) / 60.0f);
                pathIsFree = pathIsFree && distanceTo(triangles, center) > radius - 0.002f;
            }
            if (!hit)
            {
                ++misses;
                continue;
            }
            ++hits;
            const Vec4 center = from + move * hit->fraction;
            touches = touches && nearlyEqual(distanceTo(triangles, center), radius, 0.002f);
            const float contactDistance = distanceTo(triangles, center - hit->normal * radius);
            normalPointsAway = normalPointsAway && contactDistance < 0.003f
                && nearlyEqual(GLibpp::Physics::detail::lengthOf(hit->normal), 1.0f, 0.001f);
        }
        check(hits > 50 && misses > 50, "draha koule: zkouska ma narazy i volne cesty");
        check(pathIsFree, "draha koule: az do narazu je volno");
        check(touches, "draha koule: v miste narazu se prekazky prave dotyka");
        check(normalPointsAway, "draha koule: normala miri od mista dotyku ke stredu");

        // paprsek a zacatek primo u prekazky
        Triangles wall;
        addWall(wall, 2.0f, -5.0f, 5.0f);
        const CollisionWorld single(wall);
        const Vec4 origin(0.0f, 0.5f, 0.25f, 1.0f);
        const std::optional<SweepHit> ray = sweepSphere(single, 0.0f, origin, Vec4(4.0f, 0.0f, 0.0f, 0.0f));
        check(ray && nearlyEqual(ray->fraction, 0.5f) && nearlyEqual(ray->normal.x, -1.0f),
            "draha koule: polomer 0 je paprsek");
        const Vec4 far(-900.0f, 0.5f, 0.25f, 1.0f);
        const std::optional<SweepHit> longRay = sweepSphere(single, 0.0f, far, Vec4(1804.0f, 0.0f, 0.0f, 0.0f));
        check(longRay && nearlyEqual(longRay->fraction, 0.5f, 1e-3f),
            "draha koule: dlouhy paprsek tenkou stenu nemine");
        check(!sweepSphere(single, 0.0f, origin, Vec4(1.9f, 0.0f, 0.0f, 0.0f)),
            "draha koule: kratky paprsek nedosahne");
        const Vec4 onWall(2.0f, 0.5f, 0.25f, 1.0f);
        check(!sweepSphere(single, 0.0f, onWall, Vec4(-1.0f, 0.0f, 0.0f, 0.0f))
            && !sweepSphere(single, 0.0f, onWall, Vec4(1.0f, 0.0f, 0.0f, 0.0f)),
            "draha koule: plocha, na ktere paprsek zacina, se nepocita");
        const Vec4 close(1.9f, 0.5f, 0.25f, 1.0f);
        const std::optional<SweepHit> into = sweepSphere(single, 0.5f, close, Vec4(1.0f, 0.0f, 0.0f, 0.0f));
        check(into && into->fraction == 0.0f, "draha koule: kdo se dotyka a miri dovnitr, narazi hned");
        check(!sweepSphere(single, 0.5f, close, Vec4(-1.0f, 0.0f, 0.0f, 0.0f)), "draha koule: ven smi");

        GLibpp::Core::ScopedContractAssertsOff releaseBehaviour;
        const float notNumber = std::numeric_limits<float>::quiet_NaN();
        const std::optional<SweepHit> negative = sweepSphere(single, -1.0f, origin, Vec4(0.0f, 1.0f, 0.0f, 0.0f));
        const std::optional<SweepHit> invalid = sweepSphere(single, 0.5f, origin, Vec4(notNumber, 0.0f, 0.0f, 0.0f));
        check(negative && negative->fraction == 0.0f && invalid && invalid->fraction == 0.0f,
            "draha koule: neplatny vstup plati za zavrenou cestu");
    }

    void testSphere()
    {
        Triangles triangles;
        addFloor(triangles, 0.0f);
        addWall(triangles, 2.0f, 0.0f, 5.0f);
        const CollisionWorld world(triangles);
        const float radius = 0.35f;
        const Vec4 start(0.0f, 2.0f, 0.0f, 1.0f);

        const Vec4 free = moveSphere(world, radius, start, Vec4(1.0f, 0.5f, -1.0f, 0.0f));
        check(nearlyEqual(free.x, 1.0f) && nearlyEqual(free.y, 2.5f) && nearlyEqual(free.z, -1.0f) && free.w == 1.0f,
            "koule: volnym prostorem se posune presne");
        const Vec4 slid = moveSphere(world, radius, start, Vec4(5.0f, 0.0f, 3.0f, 0.0f));
        check(nearlyEqual(slid.x, 2.0f - radius, 0.01f) && nearlyEqual(slid.z, 3.0f, 0.02f)
            && nearlyEqual(slid.y, 2.0f, 0.01f), "koule: o stenu se zastavi a klouze podel ni");
        const Vec4 down = moveSphere(world, radius, start, Vec4(0.0f, -20.0f, 0.0f, 0.0f));
        check(nearlyEqual(down.y, radius, 0.01f), "koule: tenkou podlahou neproleti ani dlouhym posunem");
        const Vec4 embedded = moveSphere(world, radius, Vec4(1.9f, 2.0f, 0.0f, 1.0f), Vec4(0.0f, 0.0f, 0.0f, 0.0f));
        check(nearlyEqual(embedded.x, 2.0f - radius, 0.01f),
            "koule: od prilis blizke steny je odsunuta na svou stranu");

        Triangles closed;
        addBox(closed, Vec4(-1.0f, -1.0f, -1.0f), Vec4(1.0f, 1.0f, 1.0f));
        const Vec4 locked = moveSphere(CollisionWorld(closed), radius, Vec4(0.0f, 0.0f, 0.0f, 1.0f),
            Vec4(9.0f, 5.0f, 2.0f, 0.0f));
        check(std::fabs(locked.x) < 1.0f && std::fabs(locked.y) < 1.0f && std::fabs(locked.z) < 1.0f,
            "koule: z uzavreneho telesa se nedostane");

        check(nearlyEqual(distanceToNearest(world, Vec4(1.5f, 2.0f, 0.0f, 1.0f), 5.0f), 0.5f)
            && nearlyEqual(distanceToNearest(world, Vec4(-9.0f, 3.0f, 0.0f, 1.0f), 5.0f), 3.0f),
            "vzdalenost: k nejblizsi plose");
        check(distanceToNearest(world, Vec4(-9.0f, 3.0f, 0.0f, 1.0f), 2.0f) == 2.0f
            && distanceToNearest(CollisionWorld(), start, 2.0f) == 2.0f, "vzdalenost: dal nez maxDistance se nehleda");

        const Vec4 cut = moveSphere(CollisionWorld(), radius, start, Vec4(1000.0f, 0.0f, 0.0f, 0.0f));
        check(nearlyEqual(cut.x, 0.4f * radius * GLibpp::Physics::kMaxMotionSteps, 0.1f),
            "koule: zbytek prilis dlouheho posunu se zahodi");

        GLibpp::Core::ScopedContractAssertsOff releaseBehaviour;
        const float infinity = std::numeric_limits<float>::infinity();
        const Vec4 kept = moveSphere(world, 0.0f, start, Vec4(1.0f, 0.0f, 0.0f, 0.0f));
        const Vec4 keptToo = moveSphere(world, radius, start, Vec4(infinity, 0.0f, 0.0f, 0.0f));
        check(distanceToNearest(world, start, -1.0f) == 0.0f, "vzdalenost: neplatny vstup da 0");
        check(kept.x == start.x && keptToo.x == start.x, "koule: neplatny vstup ji nepohne");
    }

    // Mezi nahodnymi trojuhelniky v uzavrene mistnosti: neprojde zadnym z nich a drzi odstup.
    void testSphereInRoom()
    {
        Random random;
        Triangles triangles = randomTriangles(random, 40);
        addBox(triangles, Vec4(-10.0f, -10.0f, -10.0f), Vec4(10.0f, 10.0f, 10.0f));
        const CollisionWorld world(triangles);
        const float radius = 0.35f;
        bool neverCrossed = true;
        bool keptDistance = true;
        Vec4 center;
        for (int flight = 0; flight < 40; ++flight)
        {
            do
            {
                center = Vec4(random.between(-9, 9), random.between(-9, 9), random.between(-9, 9), 1.0f);
            }
            while (distanceTo(triangles, center) < radius);
            for (int i = 0; i < 60; ++i)
            {
                const Vec4 move(random.between(-1, 1), random.between(-1, 1), random.between(-1, 1), 0.0f);
                const Vec4 next = moveSphere(world, radius, center, move);
                // kratky posun bez klouzani je usecka: nesmi protinat plochu
                const bool straight = GLibpp::Physics::detail::lengthOf(next - (center + move)) < 1e-4f;
                neverCrossed = neverCrossed && (!straight || !sweepSphere(world, 0.0f, center, next - center));
                keptDistance = keptDistance && distanceTo(triangles, next) > radius * 0.97f
                    && std::fabs(next.x) < 10.0f && std::fabs(next.y) < 10.0f && std::fabs(next.z) < 10.0f;
                center = next;
            }
        }
        check(neverCrossed, "koule: neprojde zadnou plochou");
        check(keptDistance, "koule: od vsech ploch drzi odstup polomeru a z mistnosti se nedostane");

        const GLibppTests::HeapOpsScope heap;
        for (int i = 0; i < 100; ++i)
        {
            center = moveSphere(world, radius, center, Vec4(0.3f, 0.1f, 0.2f, 0.0f));
            sweepSphere(world, radius, center, Vec4(5.0f, 0.0f, 0.0f, 0.0f));
        }
        const long heapOperations = heap.ops();
        check(heapOperations == 0, "koule: pohyb ani draha nesahaji na haldu");
    }

    // Roh blizke roviny promitnuty zpatky do sveta lezi presne v odstupu.
    void testNearPlane()
    {
        bool cornerAtClearance = true;
        for (const float aspect : { 0.5f, 1.0f, 16.0f / 9.0f, 32.0f / 9.0f })
        {
            const float fov = GLibpp::Math::deg2rad(70.0f);
            const float nearZ = GLibpp::Geometry::nearPlaneFor(0.35f, fov, aspect);
            const Mtx4 projection = Mtx4::Perspective(fov, aspect, nearZ, 100.0f);
            const float cornerX = nearZ / projection.at(0, 0);
            const float cornerY = nearZ / projection.at(1, 1);
            const float corner = std::sqrt(cornerX * cornerX + cornerY * cornerY + nearZ * nearZ);
            cornerAtClearance = cornerAtClearance && nearlyEqual(corner, 0.35f, 1e-4f);
        }
        check(cornerAtClearance, "kamera: rohy blizke roviny lezi presne v zadanem odstupu");
    }

    // ---- postava ----

    void testFall()
    {
        const CharacterShape shape;
        const Vec4 still(0.0f, 0.0f, 0.0f, 0.0f);
        CharacterState high;
        high.feet = Vec4(0.0f, 10.0f, 0.0f, 1.0f);

        Triangles triangles;
        addFloor(triangles, 0.0f);
        const CollisionWorld floor(triangles);

        const CharacterState falling = walk(floor, shape, high, still, 1.0f);
        check(nearlyEqual(falling.fallSpeed, shape.gravity, 0.01f) && !falling.grounded,
            "postava: bez zeme zrychluje tihou");
        check(nearlyEqual(falling.feet.y, 10.0f - 0.5f * shape.gravity, 0.1f), "postava: za sekundu spadne o g / 2");

        const CharacterState landed = walk(floor, shape, high, still, 3.0f);
        check(landed.grounded && landed.fallSpeed == 0.0f && nearlyEqual(landed.feet.y, 0.0f, 0.001f),
            "postava: dopadne na zem a stoji" + at(landed));

        const CharacterState endless = walk(CollisionWorld(), shape, high, still, 10.0f);
        check(endless.fallSpeed == shape.maxFallSpeed, "postava: rychlost padu ma strop");

        const CharacterState drifting = walk(floor, shape, high, Vec4(2.0f, 0.0f, 0.0f, 0.0f), 1.0f);
        check(nearlyEqual(drifting.feet.x, 2.0f, 0.001f), "postava: ridit jde i ve vzduchu");

        CharacterState fast = high;
        fast.fallSpeed = shape.maxFallSpeed;
        const CharacterState caught = moveCharacter(floor, shape, fast, still, 0.5f);
        check(caught.grounded && nearlyEqual(caught.feet.y, 0.0f, 0.001f),
            "postava: tenkou podlahou nepropadne ani nejrychlejsi pad v dlouhem kroku" + at(caught));
    }

    void testWalls()
    {
        const CharacterShape shape;
        Triangles triangles;
        addFloor(triangles, 0.0f);
        addWall(triangles, 2.0f, 0.0f, 5.0f);
        const CollisionWorld world(triangles);

        const CharacterState free = walk(world, shape, standingAt(0.0f, 0.0f), Vec4(1.0f, 5.0f, 0.0f, 0.0f), 1.0f);
        check(nearlyEqual(free.feet.x, 1.0f, 0.001f) && nearlyEqual(free.feet.y, 0.0f, 0.001f) && free.grounded,
            "postava: po rovine jde zadanou rychlosti, slozka y rychlosti se nebere" + at(free));

        const CharacterState stopped = walk(world, shape, standingAt(0.0f, 0.0f), Vec4(3.0f, 0.0f, 0.0f, 0.0f), 3.0f);
        check(nearlyEqual(stopped.feet.x, 2.0f - shape.radius, 0.02f),
            "postava: u steny zustane na polomer" + at(stopped));

        const CharacterState slid = walk(world, shape, standingAt(0.0f, 0.0f), Vec4(3.0f, 0.0f, 3.0f, 0.0f), 3.0f);
        check(nearlyEqual(slid.feet.x, 2.0f - shape.radius, 0.02f) && nearlyEqual(slid.feet.z, 9.0f, 0.1f),
            "postava: podel steny klouze" + at(slid));

        const Vec4 veryFast(60.0f, 0.0f, 0.0f, 0.0f);
        const CharacterState fast = moveCharacter(world, shape, standingAt(0.0f, 0.0f), veryFast, 0.5f);
        check(fast.feet.x < 2.0f, "postava: tenkou stenou neproleti ani v dlouhem kroku" + at(fast));

        const CharacterState behind = walk(world, shape, standingAt(5.0f, 0.0f), Vec4(-3.0f, 0.0f, 0.0f, 0.0f), 3.0f);
        check(nearlyEqual(behind.feet.x, 2.0f + shape.radius, 0.02f), "postava: stena zadrzi i z rubu" + at(behind));

        const CharacterState inside = moveCharacter(world, shape, standingAt(1.9f, 0.0f), Vec4(0, 0, 0, 0), kStep);
        check(nearlyEqual(inside.feet.x, 2.0f - shape.radius, 0.02f), "postava: ze steny je vytlacena" + at(inside));

        // stred postavy skonci presne ve stene: vytlaci ji tam, odkud prisla
        for (const float side : { -1.0f, 1.0f })
        {
            const CharacterState start = standingAt(2.0f + side * 0.125f, 0.0f);
            const CharacterState pushed = moveCharacter(world, shape, start, Vec4(-side, 0.0f, 0.0f, 0.0f), 0.125f);
            check(nearlyEqual(pushed.feet.x, 2.0f + side * shape.radius, 0.02f),
                "postava: ze steny je vytlacena na stranu, odkud prisla" + at(pushed));
        }

        // kout: dve steny naraz
        triangles.clear();
        addFloor(triangles, 0.0f);
        addWall(triangles, 2.0f, 0.0f, 5.0f);
        addQuad(triangles, Vec4(-kFar, 0.0f, 3.0f), Vec4(-kFar, 5.0f, 3.0f),
            Vec4(kFar, 5.0f, 3.0f), Vec4(kFar, 0.0f, 3.0f));
        const CharacterState corner = walk(CollisionWorld(triangles), shape, standingAt(0.0f, 0.0f),
            Vec4(3.0f, 0.0f, 4.0f, 0.0f), 4.0f);
        check(nearlyEqual(corner.feet.x, 2.0f - shape.radius, 0.03f)
            && nearlyEqual(corner.feet.z, 3.0f - shape.radius, 0.03f), "postava: v koute se zastavi" + at(corner));
    }

    // Kam dojde za tri sekundy, kdyz pred ni od x = 1 stoji kvadr vysoky height.
    CharacterState walkOntoBox(const CharacterShape& shape, float height)
    {
        Triangles triangles;
        addFloor(triangles, 0.0f);
        addBox(triangles, Vec4(1.0f, 0.0f, -5.0f), Vec4(20.0f, height, 5.0f));
        return walk(CollisionWorld(triangles), shape, standingAt(0.0f, 0.0f), Vec4(2.0f, 0.0f, 0.0f, 0.0f), 3.0f);
    }

    void testSteps()
    {
        const CharacterShape shape;
        const CharacterState up = walkOntoBox(shape, 0.38f);
        check(nearlyEqual(up.feet.x, 6.0f, 0.1f) && nearlyEqual(up.feet.y, 0.38f, 0.001f) && up.grounded,
            "postava: vyjde schod do stepHeight" + at(up));
        const CharacterState blocked = walkOntoBox(shape, 0.5f);
        check(blocked.feet.x < 1.0f && nearlyEqual(blocked.feet.y, 0.0f, 0.001f),
            "postava: vyssi schod nevyjde" + at(blocked));
        CharacterShape climber = shape;
        climber.stepHeight = 0.6f;
        check(nearlyEqual(walkOntoBox(climber, 0.5f).feet.y, 0.5f, 0.001f), "postava: vyska schodu je nastaveni");

        // zaoblena hrana pusti nejvys o 0,14 polomeru vys
        check(walkOntoBox(shape, shape.stepHeight + 0.05f * shape.radius).feet.x > 5.0f,
            "postava: schod ve vysce stepHeight vyjde i s malou rezervou");
        check(walkOntoBox(shape, shape.stepHeight + 0.15f * shape.radius).feet.x < 1.0f,
            "postava: o malo vyssi schod nez stepHeight nevyjde");

        // schod bez horni plochy a se zkosenym celem, at je jakkoli prudke
        Triangles fence;
        addFloor(fence, 0.0f);
        addWall(fence, 2.0f, 0.0f, 0.3f);
        const Vec4 forward(2.0f, 0.0f, 0.0f, 0.0f);
        const CharacterState over = walk(CollisionWorld(fence), shape, standingAt(0.0f, 0.0f), forward, 3.0f);
        check(nearlyEqual(over.feet.x, 6.0f, 0.1f) && nearlyEqual(over.feet.y, 0.0f, 0.001f),
            "postava: nizkou stenu bez vrsku prekroci" + at(over));
        for (const float degrees : { 30.0f, 50.0f, 60.0f, 70.0f, 80.0f })
        {
            for (const float height : { 0.2f, 0.38f })
            {
                const float width = height / std::tan(GLibpp::Math::deg2rad(degrees));
                Triangles curb;
                addFloor(curb, 0.0f);
                addSlope(curb, degrees, width);
                addQuad(curb, Vec4(width, height, -kFar), Vec4(width, height, kFar),
                    Vec4(kFar, height, kFar), Vec4(kFar, height, -kFar));
                const CharacterState top = walk(CollisionWorld(curb), shape, standingAt(-1.0f, 0.0f), forward, 3.0f);
                check(nearlyEqual(top.feet.x, 5.0f, 0.1f) && nearlyEqual(top.feet.y, height, 0.001f),
                    "postava: vyjde schod se zkosenim " + std::to_string(int(degrees)) + " stupnu" + at(top));
            }
        }

        // dolu: z nizkeho schodu bez padu, z vysokeho spadne
        const auto leavesGround = [&](float height)
        {
            Triangles triangles;
            addFloor(triangles, 0.0f);
            addBox(triangles, Vec4(-5.0f, 0.0f, -5.0f), Vec4(1.0f, height, 5.0f));
            const CollisionWorld world(triangles);
            CharacterState state = standingAt(0.0f, height);
            bool left = false;
            for (int i = 0; i < 120; ++i)
            {
                state = moveCharacter(world, shape, state, Vec4(2.0f, 0.0f, 0.0f, 0.0f), kStep);
                left = left || !state.grounded;
            }
            check(state.grounded && nearlyEqual(state.feet.y, 0.0f, 0.001f),
                "postava: ze schodu sejde na zem" + at(state));
            return left;
        };
        check(!leavesGround(0.35f), "postava: z nizkeho schodu sejde bez padu");
        check(leavesGround(1.0f), "postava: z vysokeho schodu pada");
    }

    void testSlopes()
    {
        const CharacterShape shape;
        const Vec4 forward(2.0f, 0.0f, 0.0f, 0.0f);
        const auto slopeWorld = [](float degrees)
        {
            Triangles triangles;
            addFloor(triangles, 0.0f);
            addSlope(triangles, degrees, 20.0f);
            return CollisionWorld(triangles);
        };

        const CollisionWorld gentle = slopeWorld(40.0f);
        const CharacterState up = walk(gentle, shape, standingAt(-1.0f, 0.0f), forward, 3.0f);
        const float slopeHeight = up.feet.x * std::tan(GLibpp::Math::deg2rad(40.0f));
        check(nearlyEqual(up.feet.x, 5.0f, 0.1f) && up.grounded, "postava: na mirny svah vyjde" + at(up));
        check(up.feet.y >= slopeHeight - 0.001f && up.feet.y < slopeHeight + 0.1f,
            "postava: na svahu jsou nohy na povrchu" + at(up));
        const CharacterState still = walk(gentle, shape, up, Vec4(0, 0, 0, 0), 2.0f);
        check(nearlyEqual(still.feet.x, up.feet.x, 0.001f) && still.grounded,
            "postava: na mirnem svahu stoji" + at(still));

        bool stayed = true;
        CharacterState down = up;
        for (int i = 0; i < 60; ++i)
        {
            down = moveCharacter(gentle, shape, down, Vec4(-4.0f, 0.0f, 0.0f, 0.0f), kStep);
            stayed = stayed && down.grounded;
        }
        check(stayed, "postava: dolu ze svahu jde bez poskakovani");

        for (const float degrees : { 50.0f, 60.0f, 75.0f })
        {
            const CollisionWorld steep = slopeWorld(degrees);
            const std::string name = std::to_string(int(degrees)) + " stupnu";
            const CharacterState foot = walk(steep, shape, standingAt(-1.0f, 0.0f), forward, 4.0f);
            check(foot.feet.y < 0.05f && foot.feet.x < 0.5f, "postava: na svah " + name + " nevyjde" + at(foot));

            CharacterState above;
            above.feet = Vec4(5.0f, 5.0f * std::tan(GLibpp::Math::deg2rad(degrees)) + 1.0f, 0.0f, 1.0f);
            const CharacterState slid = walk(steep, shape, above, Vec4(0, 0, 0, 0), 6.0f);
            check(slid.grounded && nearlyEqual(slid.feet.y, 0.0f, 0.01f),
                "postava: ze svahu " + name + " sjede" + at(slid));
        }

        // tyz svah z mrizky trojuhelniku, jako skutecny teren: ani sikmo, ani pri spusteni na nej se neudrzi
        for (const float degrees : { 48.0f, 50.0f, 52.0f, 60.0f })
        {
            for (const float cell : { 0.25f, 0.5f })
            {
                const CollisionWorld grid = gridSlope(degrees, cell);
                const std::string name = std::to_string(int(degrees)) + " stupnu z mrizky";
                const Vec4 sideways(3.0f, 0.0f, 1.0f, 0.0f);
                const CharacterState foot = walk(grid, shape, standingAt(-1.0f, 0.0f), sideways, 4.0f);
                check(foot.feet.y < 0.05f, "postava: na svah " + name + " nevyleze ani sikmo" + at(foot));
                CharacterState dropped;
                dropped.feet = Vec4(4.0f, 4.0f * std::tan(GLibpp::Math::deg2rad(degrees)) + 0.5f, 0.1f, 1.0f);
                dropped = walk(grid, shape, dropped, Vec4(0.0f, 0.0f, 0.0f, 0.0f), 6.0f);
                check(nearlyEqual(dropped.feet.y, 0.0f, 0.01f), "postava: ze svahu " + name + " sjede" + at(dropped));
            }
        }
        const CharacterState gridUp = walk(gridSlope(40.0f, 0.25f), shape, standingAt(-1.0f, 0.0f), forward, 3.0f);
        check(nearlyEqual(gridUp.feet.x, 5.0f, 0.1f) && gridUp.grounded,
            "postava: na mirny svah z mrizky vyjde" + at(gridUp));

        // po svahu 60 stupnu zrychluje jen cast tihy: sin^2 60 = 0,75
        const float tan60 = std::tan(GLibpp::Math::deg2rad(60.0f));
        CharacterState sliding;
        sliding.feet = Vec4(8.0f, 8.0f * tan60 + 0.175f, 0.0f, 1.0f);
        sliding = walk(slopeWorld(60.0f), shape, sliding, Vec4(0.0f, 0.0f, 0.0f, 0.0f), 0.5f);
        check(nearlyEqual(sliding.fallSpeed, 0.75f * shape.gravity * 0.5f, 0.2f),
            "postava: po prudkem svahu klouze pomaleji, nez pada");

        // zlab ze dvou prudkych svahu: zaklini se a stoji, neblika
        Triangles groove;
        for (const float side : { -1.0f, 1.0f })
        {
            addQuad(groove, Vec4(0.0f, 0.0f, -kFar), Vec4(0.0f, 0.0f, kFar),
                Vec4(side * 5.0f, 5.0f * tan60, kFar), Vec4(side * 5.0f, 5.0f * tan60, -kFar));
        }
        CharacterState wedged;
        wedged.feet = Vec4(0.0f, 2.0f, 0.0f, 1.0f);
        const CollisionWorld grooveWorld(groove);
        wedged = walk(grooveWorld, shape, wedged, Vec4(0.0f, 0.0f, 0.0f, 0.0f), 2.0f);
        bool steady = wedged.grounded;
        const float wedgedHeight = wedged.feet.y;
        for (int i = 0; i < 30; ++i)
        {
            wedged = moveCharacter(grooveWorld, shape, wedged, Vec4(0.0f, 0.0f, 0.0f, 0.0f), kStep);
            steady = steady && wedged.grounded && nearlyEqual(wedged.feet.y, wedgedHeight, 0.001f);
        }
        check(steady, "postava: zaklinena stoji a neblika" + at(wedged));

        CharacterShape careful = shape;
        careful.maxSlope = 30.0f;
        const CharacterState refused = walk(gentle, careful, standingAt(-1.0f, 0.0f), forward, 3.0f);
        check(refused.feet.y < 0.05f, "postava: nejprudsi svah je nastaveni" + at(refused));
    }

    void testCeiling()
    {
        const CharacterShape shape;
        const auto passage = [&](float height)
        {
            Triangles triangles;
            addFloor(triangles, 0.0f);
            addBox(triangles, Vec4(1.0f, height, -5.0f), Vec4(20.0f, 6.0f, 5.0f));
            return walk(CollisionWorld(triangles), shape, standingAt(0.0f, 0.0f), Vec4(2.0f, 0.0f, 0.0f, 0.0f), 3.0f);
        };
        const CharacterState low = passage(1.6f);
        check(low.feet.x < 1.0f, "postava: do prostoru nizsiho nez ona nevejde" + at(low));
        // skoro vodorovny strop, ktery se svazuje proti ni: do strany od nej uhnout nejde
        Triangles attic;
        addFloor(attic, 0.0f);
        addQuad(attic, Vec4(0.0f, 2.0f, -5.0f), Vec4(0.0f, 2.0f, 5.0f),
            Vec4(10.0f, 1.5f, 5.0f), Vec4(10.0f, 1.5f, -5.0f));
        const CharacterState under = walk(CollisionWorld(attic), shape, standingAt(0.0f, 0.0f),
            Vec4(2.0f, 0.0f, 0.0f, 0.0f), 5.0f);
        check(under.feet.x > 3.0f && 2.0f - 0.05f * under.feet.x > shape.height - 0.02f,
            "postava: pod svazujicim se stropem se zastavi, kdyz je nizky" + at(under));

        const CharacterState enough = passage(1.85f);
        check(nearlyEqual(enough.feet.x, 6.0f, 0.1f), "postava: vyssim projde" + at(enough));
    }

    // Uzavrena mistnost plna prekazek: kudykoli a jakkoli rychle, ven se nedostane.
    void testRoom()
    {
        Random random;
        Triangles triangles;
        addBox(triangles, Vec4(-10.0f, 0.0f, -10.0f), Vec4(10.0f, 6.0f, 10.0f));
        for (int i = 0; i < 40; ++i)
        {
            const Vec4 low(random.between(-9, 8), 0.0f, random.between(-9, 8));
            const Vec4 size(random.between(0.2f, 3), random.between(0.1f, 3), random.between(0.2f, 3));
            addBox(triangles, low, low + size);
        }
        for (int i = 0; i < 40; ++i)
        {
            const Vec4 middle(random.between(-8, 8), random.between(0, 2), random.between(-8, 8));
            const Vec4 b(random.between(-2, 2), random.between(-1, 1), random.between(-2, 2), 0.0f);
            const Vec4 c(random.between(-2, 2), random.between(-1, 1), random.between(-2, 2), 0.0f);
            triangles.push_back({ middle, middle + b, middle + c });
        }
        const CollisionWorld world(triangles);
        const CharacterShape shape;

        bool stayedInside = true;
        bool finite = true;
        CharacterState state;
        for (int walkIndex = 0; walkIndex < 60; ++walkIndex)
        {
            state = CharacterState{};
            state.feet = Vec4(random.between(-9, 9), 3.5f, random.between(-9, 9), 1.0f);
            for (int turn = 0; turn < 15; ++turn)
            {
                const Vec4 velocity(random.between(-12, 12), 0.0f, random.between(-12, 12), 0.0f);
                for (int i = 0; i < 20; ++i)
                {
                    state = moveCharacter(world, shape, state, velocity, kStep);
                    finite = finite && std::isfinite(state.feet.x + state.feet.y + state.feet.z + state.fallSpeed);
                    stayedInside = stayedInside && std::fabs(state.feet.x) < 10.0f && std::fabs(state.feet.z) < 10.0f
                        && state.feet.y > -0.01f && state.feet.y < 6.0f;
                }
            }
        }
        check(finite, "postava: v mistnosti s prekazkami je poloha porad cislo");
        check(stayedInside, "postava: z uzavrene mistnosti se nedostane");

        const GLibppTests::HeapOpsScope heap;
        for (int i = 0; i < 100; ++i)
        {
            state = moveCharacter(world, shape, state, Vec4(5.0f, 0.0f, 3.0f, 0.0f), kStep);
        }
        const long heapOperations = heap.ops();
        check(heapOperations == 0, "postava: pohyb nesaha na haldu");
    }

    void testInput()
    {
        Triangles triangles;
        addFloor(triangles, 0.0f);
        const CollisionWorld world(triangles);
        const CharacterShape shape;
        const CharacterState start = standingAt(1.0f, 0.0f);
        const Vec4 velocity(1.0f, 0.0f, 0.0f, 0.0f);

        check(shape.isValid(), "postava: vychozi tvar je platny");
        const auto invalid = [&](auto change)
        {
            CharacterShape changed = shape;
            change(changed);
            return !changed.isValid();
        };
        const float notNumber = std::numeric_limits<float>::quiet_NaN();
        const bool refused = invalid([](CharacterShape& s) { s.radius = 0.0f; })
            && invalid([](CharacterShape& s) { s.stepHeight = 0.0f; })
            && invalid([](CharacterShape& s) { s.height = 1.0f; })
            && invalid([](CharacterShape& s) { s.maxSlope = 90.0f; })
            && invalid([](CharacterShape& s) { s.maxSlope = 80.0f; })
            && invalid([](CharacterShape& s) { s.gravity = 0.0f; })
            && invalid([](CharacterShape& s) { s.maxFallSpeed = -1.0f; })
            && invalid([&](CharacterShape& s) { s.radius = notNumber; });
        check(refused, "postava: tvar mimo meze neni platny");

        check(sameState(moveCharacter(world, shape, start, velocity, 0.0f), start),
            "postava: za nulovy cas se nepohne");

        // velmi dlouhy krok se zahodi, ne protahne
        const CharacterState cut = moveCharacter(world, shape, start, Vec4(1000.0f, 0.0f, 0.0f, 0.0f), 1000.0f);
        const float reach = 1.01f * GLibpp::Physics::kMaxMotionSteps * 0.4f * shape.radius;
        check(cut.feet.x > start.feet.x + 0.9f * reach && cut.feet.x < start.feet.x + reach,
            "postava: zbytek prilis dlouheho kroku se zahodi" + at(cut));

        GLibpp::Core::ScopedContractAssertsOff releaseBehaviour;
        CharacterShape broken = shape;
        broken.radius = -1.0f;
        CharacterState rising = start;
        rising.fallSpeed = -1.0f;
        check(sameState(moveCharacter(world, shape, rising, velocity, kStep), rising)
            && sameState(moveCharacter(world, broken, start, velocity, kStep), start)
            && sameState(moveCharacter(world, shape, start, velocity, -1.0f), start)
            && sameState(moveCharacter(world, shape, start, Vec4(notNumber, 0.0f, 0.0f, 0.0f), kStep), start),
            "postava: neplatny vstup stav nezmeni");
    }

}

namespace GLibppTests
{

    void runCollisionTests()
    {
        section("Kolize: pevny svet");
        testWorldQuery();
        testWorldInput();
        testWorldOnThreads();

        section("Kolize: koule a kamera");
        testSweep();
        testSphere();
        testSphereInRoom();
        testNearPlane();

        section("Kolize: pohyb postavy");
        testFall();
        testWalls();
        testSteps();
        testSlopes();
        testCeiling();
        testRoom();
        testInput();
    }

}
