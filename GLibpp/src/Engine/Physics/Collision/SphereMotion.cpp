#include "SphereMotion.h"

#include "Contract.h"
#include "Log.h"
#include "TriangleGeometry.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <optional>

namespace GLibpp::Physics
{

    namespace
    {

        using namespace detail;

        constexpr float kSkin = 0.001f;       // mezera od steny v nasobcich polomeru
        constexpr float kTolerance = 0.02f;   // o kolik smi koule ve stene zustat, v nasobcich polomeru
        constexpr int kPushes = 12;           // odsunuti za sebou, nez se vzda (ostry kout)

        struct Contact
        {
            Vec4 away{ 0.0f, 0.0f, 0.0f, 0.0f };   // jednotkovy smer od plochy
            float depth = 0.0f;                     // o kolik je v ni koule, 0 = nedotyka se
        };

        class SphereMover
        {
        public:

            SphereMover(const CollisionWorld& world, float radius) noexcept
                : m_world(world)
                , m_radius(radius)
            {
            }

            // Posun kratsi nez polomer; kdyz neni kam, stred zustane.
            Vec4 step(const Vec4& center, const Vec4& move) const noexcept
            {
                const float depthBefore = std::max(deepestContact(center, center).depth, kTolerance * m_radius);
                const Vec4 noMove(0.0f, 0.0f, 0.0f, 0.0f);
                for (const Vec4& tried : { move, noMove })
                {
                    const Vec4 moved = pushedOut(center + tried, center);
                    if (deepestContact(moved, center).depth <= depthBefore && !sweepSphere(m_world, 0.0f, center, moved - center))
                    {
                        return moved;
                    }
                }
                return center;
            }

        private:

            // before = odkud koule jde: na tu stranu se vytlaci, kdyz stred lezi primo v plose
            Contact deepestContact(const Vec4& center, const Vec4& before) const noexcept
            {
                const CollisionBox around{
                    .min = Vec4(center.x - m_radius, center.y - m_radius, center.z - m_radius, 1.0f),
                    .max = Vec4(center.x + m_radius, center.y + m_radius, center.z + m_radius, 1.0f),
                };
                Contact deepest;
                m_world.visitNear(around, [&](const CollisionTriangle& triangle)
                {
                    const Vec4 away = center - closestOnTriangle(center, triangle);
                    const float distance = lengthOf(away);
                    const float depth = m_radius - distance;
                    if (depth <= deepest.depth)
                    {
                        return;
                    }
                    if (distance > roundingAt(center))
                    {
                        deepest = { away * (1.0f / distance), depth };
                        return;
                    }
                    const Vec4 normal = normalOf(triangle);
                    const bool fromBack = dot(normal, before - triangle.a) < 0.0f;
                    deepest = { fromBack ? normal * -1.0f : normal, depth };
                });
                return deepest;
            }

            Vec4 pushedOut(Vec4 center, const Vec4& before) const noexcept
            {
                for (int i = 0; i < kPushes; ++i)
                {
                    const Contact contact = deepestContact(center, before);
                    if (contact.depth <= 0.0f)
                    {
                        break;
                    }
                    center = center + contact.away * (contact.depth + kSkin * m_radius);
                }
                return center;
            }

            const CollisionWorld& m_world;
            float m_radius;
        };

        // Prvni naraz koule na jeden trojuhelnik.
        class TriangleSweep
        {
        public:

            TriangleSweep(float radius, const Vec4& from, const Vec4& displacement) noexcept
                : m_radius(radius)
                , m_from(from)
                , m_displacement(displacement)
            {
            }

            const std::optional<SweepHit>& nearest() const noexcept
            {
                return m_nearest;
            }

            void test(const CollisionTriangle& triangle) noexcept
            {
                const Vec4 normal = normalOf(triangle);
                const Vec4 away = m_from - closestOnTriangle(m_from, triangle);
                const float distance = lengthOf(away);
                if (distance <= roundingAt(m_from))
                {
                    if (m_radius > 0.0f)
                    {
                        const bool along = dot(normal, m_displacement) > 0.0f;
                        keep(0.0f, along ? normal * -1.0f : normal);
                    }
                    return;
                }
                const bool approaches = dot(away, m_displacement) < 0.0f;
                if (distance <= m_radius)
                {
                    // trojuhelnik je vypukly: kdo se nepriblizuje ted, nepriblizi se ani pozdeji
                    if (approaches)
                    {
                        keep(0.0f, away * (1.0f / distance));
                    }
                    return;
                }
                if (testFace(triangle, normal) || m_radius == 0.0f)
                {
                    return;
                }
                testEdge(triangle.a, triangle.b);
                testEdge(triangle.b, triangle.c);
                testEdge(triangle.c, triangle.a);
                testCorner(triangle.a);
                testCorner(triangle.b);
                testCorner(triangle.c);
            }

        private:

            void keep(float fraction, const Vec4& normal) noexcept
            {
                if (!m_nearest || fraction < m_nearest->fraction)
                {
                    m_nearest = SweepHit{ fraction, normal };
                }
            }

            Vec4 centerAt(float fraction) const noexcept
            {
                return m_from + m_displacement * fraction;
            }

            // Naraz do vnitrku plochy; kdyz nastane, na jeji hrany uz nedojde.
            bool testFace(const CollisionTriangle& triangle, const Vec4& triangleNormal) noexcept
            {
                const float side = dot(triangleNormal, m_from - triangle.a);
                const Vec4 normal = side < 0.0f ? triangleNormal * -1.0f : triangleNormal;
                const float height = std::fabs(side);
                const float approach = -dot(normal, m_displacement);
                if (height < m_radius || approach <= 0.0f || height - m_radius > approach)
                {
                    return false;
                }
                const float fraction = (height - m_radius) / approach;
                const Vec4 touch = centerAt(fraction) - normal * m_radius;
                const float outside = lengthOf(touch - closestOnTriangle(touch, triangle));
                if (outside > std::max(kOnSurface, roundingAt(touch)))
                {
                    return false;
                }
                keep(fraction, normal);
                return true;
            }

            // Nejdrivejsi f, kdy |start + move * f| = polomer; prazdne = v posunu nenastane.
            std::optional<float> firstTouch(const Vec4& start, const Vec4& move) const noexcept
            {
                const float quadratic = dot(move, move);
                const float halfLinear = dot(start, move);
                const float constant = dot(start, start) - m_radius * m_radius;
                const float discriminant = halfLinear * halfLinear - quadratic * constant;
                if (halfLinear >= 0.0f || discriminant < 0.0f)
                {
                    return std::nullopt;
                }
                const float fraction = (-halfLinear - std::sqrt(discriminant)) / quadratic;
                if (fraction < 0.0f || fraction > 1.0f)
                {
                    return std::nullopt;
                }
                return fraction;
            }

            void keepContact(float fraction, const Vec4& contact) noexcept
            {
                const Vec4 away = centerAt(fraction) - contact;
                keep(fraction, Vec4(away.x, away.y, away.z, 0.0f) * (1.0f / lengthOf(away)));
            }

            void testEdge(const Vec4& start, const Vec4& end) noexcept
            {
                // kolmo na hranu je z ni bod a z koule kruh
                const Vec4 edge = end - start;
                const float edge2 = dot(edge, edge);
                const Vec4 relative = m_from - start;
                const Vec4 acrossStart = relative - edge * (dot(relative, edge) / edge2);
                const Vec4 acrossMove = m_displacement - edge * (dot(m_displacement, edge) / edge2);
                const std::optional<float> fraction = firstTouch(acrossStart, acrossMove);
                if (!fraction)
                {
                    return;
                }
                const float along = dot(centerAt(*fraction) - start, edge) / edge2;
                if (along >= 0.0f && along <= 1.0f)
                {
                    keepContact(*fraction, start + edge * along);
                }
            }

            void testCorner(const Vec4& corner) noexcept
            {
                const std::optional<float> fraction = firstTouch(m_from - corner, m_displacement);
                if (fraction)
                {
                    keepContact(*fraction, corner);
                }
            }

            static constexpr float kOnSurface = 1e-4f;   // o kolik smi bod dotyku lezet vedle plochy

            float m_radius;
            Vec4 m_from;
            Vec4 m_displacement;
            std::optional<SweepHit> m_nearest;
        };

    }

    std::optional<SweepHit> sweepSphere(const CollisionWorld& world, float radius, const Vec4& from,
                                        const Vec4& displacement) noexcept
    {
        const bool validRadius = std::isfinite(radius) && radius >= 0.0f;
        if (!validRadius || !isFinite(from) || !isFinite(displacement))
        {
            static std::atomic<bool> reported{ false };
            if (!reported.exchange(true))
            {
                Core::Log::error("kolize: neplatny polomer, poloha nebo posun koule, cesta plati za zavrenou");
            }
            GLIBPP_CONTRACT_ASSERT(false, "sweepSphere: neplatny vstup");
            return SweepHit{};
        }

        const Vec4 start(from.x, from.y, from.z, 1.0f);
        const Vec4 move(displacement.x, displacement.y, displacement.z, 0.0f);
        TriangleSweep sweep(radius, start, move);
        // Dlouha sikma cesta ma obrovskou obalku; po useccich se projde jen jeji okoli.
        constexpr float kPieceLength = 4.0f;   // v jednotkach sveta, radove velikost trojuhelniku
        constexpr float kMostPieces = 64.0f;
        const int pieces = int(std::clamp(std::ceil(lengthOf(move) / kPieceLength), 1.0f, kMostPieces));
        for (int i = 0; i < pieces; ++i)
        {
            const float reached = float(i + 1) / float(pieces);
            const Vec4 pieceStart = start + move * (float(i) / float(pieces));
            const Vec4 pieceEnd = start + move * reached;
            const CollisionBox around{
                .min = Vec4(std::min(pieceStart.x, pieceEnd.x) - radius, std::min(pieceStart.y, pieceEnd.y) - radius,
                            std::min(pieceStart.z, pieceEnd.z) - radius, 1.0f),
                .max = Vec4(std::max(pieceStart.x, pieceEnd.x) + radius, std::max(pieceStart.y, pieceEnd.y) + radius,
                            std::max(pieceStart.z, pieceEnd.z) + radius, 1.0f),
            };
            world.visitNear(around, [&sweep](const CollisionTriangle& triangle) { sweep.test(triangle); });
            if (sweep.nearest() && sweep.nearest()->fraction <= reached)
            {
                break;
            }
        }
        return sweep.nearest();
    }

    Vec4 moveSphere(const CollisionWorld& world, float radius, const Vec4& position, const Vec4& displacement) noexcept
    {
        const bool validRadius = std::isfinite(radius) && radius > 0.0f;
        if (!validRadius || !isFinite(position) || !isFinite(displacement))
        {
            static std::atomic<bool> reported{ false };   // vola se kazdy krok logiky
            if (!reported.exchange(true))
            {
                Core::Log::error("kolize: neplatny polomer, poloha nebo posun koule, koule stoji");
            }
            GLIBPP_CONTRACT_ASSERT(false, "moveSphere: neplatny vstup");
            return position;
        }

        const Vec4 move(displacement.x, displacement.y, displacement.z, 0.0f);
        const MotionSteps steps = splitMotion(lengthOf(move), 0.4f * radius);
        const SphereMover mover(world, radius);
        Vec4 center(position.x, position.y, position.z, 1.0f);
        for (int i = 0; i < steps.count; ++i)
        {
            center = mover.step(center, move * steps.part);
        }
        return center;
    }

}
