#include "Character.h"

#include "Contract.h"
#include "Log.h"
#include "Mathematics.h"
#include "SphereMotion.h"
#include "TriangleGeometry.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <optional>

// Jak to funguje: postava ma dve casti. Telo je kapsle, ktera zacina az ve vysce
// schodu; narazi do sten a vodorovne se od nich odsouva. Nohy jsou mala koule,
// ktera se shora spusti na zem a urci vysku. Schod tak telu neprekazi a nohy na
// nej postavu zvednou.

namespace GLibpp::Physics
{

    namespace
    {

        using namespace detail;

        constexpr float kSkin = 0.002f;          // mezera, kterou si telo od steny necha
        constexpr float kTolerance = 0.01f;      // o kolik smi telo ve stene na konci kroku zustat
        constexpr float kSameHeight = 0.01f;     // rozdil vysek, ktery se bere jako zadny
        constexpr int kPushes = 6;               // odsunuti od sten za sebou (kout, uzka chodba)
        constexpr int kSettles = 6;              // zkousek najit misto na zemi
        constexpr float kFeetPerRadius = 0.5f;   // nohy jsou uzsi nez telo, sten se nedotknou

        float horizontalLength(const Vec4& v) noexcept
        {
            return std::sqrt(v.x * v.x + v.z * v.z);
        }

        // Svisla usecka, osa tela postavy.
        struct Axis
        {
            float x;
            float z;
            float low;
            float high;

            Vec4 at(float y) const noexcept
            {
                return Vec4(x, y, z, 1.0f);
            }
        };

        // Vektor od nejblizsiho bodu trojuhelniku k ose; nula = osa jim prochazi.
        Vec4 separation(const Axis& axis, const CollisionTriangle& triangle, const Vec4& normal) noexcept
        {
            // osa protina plochu trojuhelniku
            if (std::fabs(normal.y) > kTiny)
            {
                const float distance = dot(normal, axis.at(0.0f) - triangle.a);
                const float y = -distance / normal.y;
                if (y >= axis.low && y <= axis.high)
                {
                    const Vec4 crossing = axis.at(y);
                    const Vec4 away = crossing - closestOnTriangle(crossing, triangle);
                    if (lengthOf(away) < roundingAt(crossing))
                    {
                        return Vec4(0.0f, 0.0f, 0.0f, 0.0f);
                    }
                }
            }

            // jinak je nejbliz konec osy, nebo nektera hrana
            Vec4 best = axis.at(axis.low) - closestOnTriangle(axis.at(axis.low), triangle);
            const auto keepCloser = [&best](const Vec4& candidate)
            {
                if (dot(candidate, candidate) < dot(best, best))
                {
                    best = candidate;
                }
            };
            keepCloser(axis.at(axis.high) - closestOnTriangle(axis.at(axis.high), triangle));

            const Vec4* const corners[] = { &triangle.a, &triangle.b, &triangle.c, &triangle.a };
            for (int i = 0; i < 3; ++i)
            {
                const Vec4& from = *corners[i];
                const Vec4 edge = *corners[i + 1] - from;
                // nejblizsi bod hrany ke svisle primce se hleda jen vodorovne
                const float flat = edge.x * edge.x + edge.z * edge.z;
                if (flat < kTiny * kTiny)
                {
                    // svisla hrana: libovolny bod ve vysce osy, nejblizsi ke konci osy uz je zkouseny
                    const float edgeLow = std::min(from.y, from.y + edge.y);
                    const float edgeHigh = std::max(from.y, from.y + edge.y);
                    const float y = std::clamp(axis.low, edgeLow, edgeHigh);
                    if (y <= axis.high)
                    {
                        keepCloser(axis.at(std::max(y, axis.low)) - Vec4(from.x, y, from.z, 1.0f));
                    }
                    continue;
                }
                const float along = ((axis.x - from.x) * edge.x + (axis.z - from.z) * edge.z) / flat;
                const Vec4 point = from + edge * std::clamp(along, 0.0f, 1.0f);
                if (point.y >= axis.low && point.y <= axis.high)
                {
                    keepCloser(axis.at(point.y) - point);
                }
            }
            best.w = 0.0f;
            return best;
        }

        // Kde nohy narazi na trojuhelnik, kdyz se kolem svisle osy spousti dolu.
        struct Support
        {
            float height;   // nejnizsi bod nohou pri dotyku
            Vec4 normal;    // od dotyku ke stredu nohou, y >= 0
        };

        // Nohy = koule o polomeru radius nad bodem (x, z). Prazdne = minou ho.
        std::optional<Support> supportOn(const CollisionTriangle& triangle, const Vec4& triangleNormal,
                                         float x, float z, float radius) noexcept
        {
            std::optional<Support> best;
            const auto keepHigher = [&](float centerY, const Vec4& contact)
            {
                const float height = centerY - radius;
                if (!best || height > best->height)
                {
                    const Vec4 away = Vec4(x, centerY, z, 1.0f) - contact;
                    best = Support{ height, Vec4(away.x, away.y, away.z, 0.0f) * (1.0f / radius) };
                }
            };

            // plocha
            const Vec4 up = triangleNormal.y < 0.0f ? triangleNormal * -1.0f : triangleNormal;
            if (up.y > kTiny)
            {
                const float centerY = triangle.a.y
                    + (radius - up.x * (x - triangle.a.x) - up.z * (z - triangle.a.z)) / up.y;
                const Vec4 contact = Vec4(x, centerY, z, 1.0f) - up * radius;
                const Vec4 closest = closestOnTriangle(contact, triangle);
                if (lengthOf(contact - closest) < std::max(1e-4f, roundingAt(contact)))
                {
                    keepHigher(centerY, contact);
                    return best;   // koule nad vnitrkem plochy se hran nedotkne driv
                }
            }

            // hrany a rohy
            const Vec4* const corners[] = { &triangle.a, &triangle.b, &triangle.c, &triangle.a };
            for (int i = 0; i < 3; ++i)
            {
                const Vec4& from = *corners[i];
                const float fromX = x - from.x;
                const float fromZ = z - from.z;
                const float cornerDistance2 = fromX * fromX + fromZ * fromZ;
                if (cornerDistance2 <= radius * radius)
                {
                    keepHigher(from.y + std::sqrt(radius * radius - cornerDistance2), from);
                }

                // svisla primka proti valci kolem hrany
                const Vec4 edge = *corners[i + 1] - from;
                const float edge2 = dot(edge, edge);
                const float quadratic = 1.0f - edge.y * edge.y / edge2;
                if (quadratic < kTiny)
                {
                    continue;   // svisla hrana, staci rohy
                }
                const float alongFlat = fromX * edge.x + fromZ * edge.z;
                const float halfLinear = -alongFlat * edge.y / edge2;
                const float constant = cornerDistance2 - alongFlat * alongFlat / edge2 - radius * radius;
                const float discriminant = halfLinear * halfLinear - quadratic * constant;
                if (discriminant < 0.0f)
                {
                    continue;
                }
                const float aboveCorner = (std::sqrt(discriminant) - halfLinear) / quadratic;
                const float along = (alongFlat + aboveCorner * edge.y) / edge2;
                if (along > 0.0f && along < 1.0f)
                {
                    keepHigher(from.y + aboveCorner, from + edge * along);
                }
            }
            return best;
        }

        // Co je pod nohama: nejvyssi misto, kde se da stat, a nejvyssi prudky svah.
        // O tom, na cem nohy lezi, rozhoduje vyssi z nich.
        struct Ground
        {
            std::optional<float> standing;
            std::optional<Support> steep;
        };

        class Mover
        {
        public:

            Mover(const CollisionWorld& world, const CharacterShape& shape) noexcept
                : m_world(world)
                , m_shape(shape)
                , m_feetRadius(shape.radius * kFeetPerRadius)
                , m_standingUp(std::cos(Math::deg2rad(shape.maxSlope)) - 1e-4f)
            {
            }

            // Kousek pohybu: walk = vodorovny posun, fall = o kolik klesne postava ve vzduchu.
            void step(CharacterState& state, const Vec4& walk, float fall) noexcept
            {
                const float depthBefore = std::max(deepestContact(state.feet, state.feet).depth, kTolerance);
                const Vec4 straightDown(0.0f, 0.0f, 0.0f, 0.0f);
                for (const Vec4& move : { walk, straightDown })
                {
                    CharacterState moved = state;
                    if (settle(moved, move, fall) && deepestContact(moved.feet, moved.feet).depth <= depthBefore)
                    {
                        // zaklinena postava nema zem pod nohama, ale spadnout nemuze: stoji
                        const bool lostGround = state.grounded && !moved.grounded;
                        moved.grounded = moved.grounded || (lostGround && !canFall(moved));
                        state = moved;
                        return;
                    }
                }
                // neni kam: zustane, kde byla
                state.fallSpeed = 0.0f;
                state.grounded = true;
            }

            bool slid() const noexcept
            {
                return m_slideSteepness > 0.0f;
            }

            // jakou cast tihy svah pri sjizdeni necha pusobit dolu
            float slideShare() const noexcept
            {
                return m_slideSteepness * m_slideSteepness;
            }

        private:

            // Pohnula by se postava ve vzduchu aspon kousek dolu?
            bool canFall(CharacterState state) noexcept
            {
                const float depthBefore = std::max(deepestContact(state.feet, state.feet).depth, kTolerance);
                const float slideBefore = m_slideSteepness;
                const Vec4 straightDown(0.0f, 0.0f, 0.0f, 0.0f);
                const bool fits = settle(state, straightDown, 3.0f * kSameHeight);
                m_slideSteepness = slideBefore;   // byla to jen zkouska
                return fits && deepestContact(state.feet, state.feet).depth <= depthBefore;
            }

            struct Contact
            {
                Vec4 away{ 0.0f, 0.0f, 0.0f, 0.0f };   // jednotkovy smer od steny
                float depth = 0.0f;                     // o kolik je v ni telo, 0 = nedotyka se
            };

            // Nejhlubsi dotyk tela. before = kde postava byla: kdyz osa stenou
            // prochazi, vytlaci se na tu stranu, odkud prisla.
            Contact deepestContact(const Vec4& feet, const Vec4& before) const noexcept
            {
                const float radius = m_shape.radius;
                const Axis axis{
                    .x = feet.x,
                    .z = feet.z,
                    .low = feet.y + m_shape.stepHeight + radius,
                    .high = feet.y + m_shape.height - radius,
                };
                const CollisionBox around{
                    .min = Vec4(feet.x - radius, axis.low - radius, feet.z - radius, 1.0f),
                    .max = Vec4(feet.x + radius, axis.high + radius, feet.z + radius, 1.0f),
                };
                Contact deepest;
                m_world.visitNear(around, [&](const CollisionTriangle& triangle)
                {
                    const Vec4 normal = normalOf(triangle);
                    Vec4 away = separation(axis, triangle, normal);
                    const float distance = lengthOf(away);
                    const float depth = radius - distance;
                    if (depth <= deepest.depth)
                    {
                        return;
                    }
                    if (distance > roundingAt(feet))
                    {
                        away = away * (1.0f / distance);
                    }
                    else
                    {
                        const Vec4 middle(before.x, before.y + 0.5f * m_shape.height, before.z, 1.0f);
                        away = dot(normal, middle - triangle.a) < 0.0f ? normal * -1.0f : normal;
                    }
                    deepest = { away, depth };
                });
                return deepest;
            }

            // Odsune telo vodorovne od sten.
            Vec4 pushedOut(Vec4 feet, const Vec4& before) const noexcept
            {
                for (int i = 0; i < kPushes; ++i)
                {
                    const Contact contact = deepestContact(feet, before);
                    const float flat = horizontalLength(contact.away);
                    // od skoro vodorovneho stropu se do strany uhnout neda
                    if (contact.depth <= 0.0f || flat < 0.2f)
                    {
                        break;
                    }
                    const float distance = std::min((contact.depth + kSkin) / flat, m_shape.radius);
                    feet.x += contact.away.x / flat * distance;
                    feet.z += contact.away.z / flat * distance;
                }
                return feet;
            }

            // Zem mezi vyskami lowest a highest pod bodem (x, z).
            Ground groundAt(float x, float z, float lowest, float highest) const noexcept
            {
                const float radius = m_feetRadius;
                const CollisionBox under{
                    .min = Vec4(x - radius, lowest - kSameHeight, z - radius, 1.0f),
                    .max = Vec4(x + radius, highest + 2.0f * radius, z + radius, 1.0f),
                };
                Ground ground;
                std::optional<float> edge;   // nejvyssi hrana prudkeho trojuhelniku, na ktere by nohy staly shora
                m_world.visitNear(under, [&](const CollisionTriangle& triangle)
                {
                    const Vec4 normal = normalOf(triangle);
                    const std::optional<Support> support = supportOn(triangle, normal, x, z, radius);
                    if (!support || support->height < lowest || support->height > highest)
                    {
                        return;
                    }
                    // rovna plocha: stoji se i na jeji hrane, ktere se nohy dotykaji zboku (schod)
                    if (std::fabs(normal.y) >= m_standingUp)
                    {
                        ground.standing = std::max(ground.standing.value_or(support->height), support->height);
                    }
                    else if (support->normal.y >= m_standingUp)
                    {
                        edge = std::max(edge.value_or(support->height), support->height);
                    }
                    else if (!ground.steep || support->height > ground.steep->height)
                    {
                        ground.steep = support;
                    }
                });
                // Hrana uvnitr prudkeho svahu lezi pod mistem, kde se nohy dotykaji jeho
                // plochy: na te nestoji. Vrchol zdi nebo hreben je nejvys sam.
                const float rounding = roundingAt(under.max);
                if (edge && (!ground.steep || ground.steep->height <= *edge + rounding))
                {
                    ground.standing = std::max(ground.standing.value_or(*edge), *edge);
                }
                return ground;
            }

            // Je za prudkou prekazkou ve smeru chuze misto, kde se da stat, nejvys o
            // schod jinde nez feet? Pak je to schod (zkoseny obrubnik, nizka stena),
            // jinak zacatek prudkeho svahu.
            bool leadsToStep(const Vec4& feet, const Vec4& walk) const noexcept
            {
                const float walkLength = horizontalLength(walk);
                if (walkLength < kTiny)
                {
                    return false;
                }
                // hned za nohama, a za nejsirsim zkosenim, ktere je jeste prudke
                const float behindFeet = 2.2f * m_feetRadius;
                const float steepest = m_standingUp / std::sqrt(1.0f - m_standingUp * m_standingUp);
                const float slopeWidth = m_shape.stepHeight * steepest;
                const float behindSlope = behindFeet + std::min(slopeWidth, 2.0f * m_shape.radius);
                const Vec4 liftedFoot = feet + Vec4(0.0f, m_shape.stepHeight + kSameHeight + m_feetRadius, 0.0f, 0.0f);
                for (const float distance : { behindFeet, behindSlope })
                {
                    // noha zvednuta o schod se tam musi dostat a pak ma na co slapnout
                    const Vec4 stride = walk * (distance / walkLength);
                    if (sweepSphere(m_world, m_feetRadius, liftedFoot, stride))
                    {
                        return false;
                    }
                    const float x = feet.x + stride.x;
                    const float z = feet.z + stride.z;
                    const Ground ground = groundAt(x, z, feet.y - m_shape.stepHeight, feet.y + m_shape.stepHeight);
                    if (ground.standing && (!ground.steep || ground.steep->height <= *ground.standing + kSameHeight))
                    {
                        return true;
                    }
                }
                return false;
            }

            // Posune postavu a najde ji misto. false = nevesla se.
            bool settle(CharacterState& state, const Vec4& walk, float fall) noexcept
            {
                const Vec4 before = state.feet;
                Vec4 feet = before + walk;
                feet.y = state.grounded ? before.y : before.y - fall;
                feet.w = 1.0f;
                const float highest = feet.y + m_shape.stepHeight;
                // ze zeme se jde i na nizsi schod, ve vzduchu se dopadne az na to, co je v ceste
                const float lowest = state.grounded ? feet.y - m_shape.stepHeight : feet.y;

                for (int i = 0; i < kSettles; ++i)
                {
                    feet = pushedOut(feet, before);
                    const Ground ground = groundAt(feet.x, feet.z, lowest, highest);
                    const float wanted = ground.standing.value_or(feet.y);
                    if (!ground.steep || ground.steep->height <= wanted + kSameHeight)
                    {
                        state.feet = Vec4(feet.x, wanted, feet.z, 1.0f);
                        state.grounded = ground.standing.has_value();
                        if (state.grounded)
                        {
                            state.fallSpeed = 0.0f;
                        }
                        return true;
                    }

                    // nizka prekazka: nohy po ni prejdou
                    if (state.grounded && leadsToStep(Vec4(feet.x, before.y, feet.z, 1.0f), walk))
                    {
                        state.feet = Vec4(feet.x, ground.steep->height, feet.z, 1.0f);
                        return true;
                    }

                    // prudky svah: uhnout po spadnici tam, kde je dost nizko
                    const Vec4& normal = ground.steep->normal;
                    const float flat = horizontalLength(normal);
                    if (flat < kTiny)
                    {
                        return false;
                    }
                    const float back = (ground.steep->height - wanted) * normal.y / flat;
                    const float distance = std::min(back + kSkin, m_shape.radius);
                    feet.x += normal.x / flat * distance;
                    feet.z += normal.z / flat * distance;
                    if (!state.grounded)
                    {
                        m_slideSteepness = flat;
                    }
                }
                return false;
            }

            const CollisionWorld& m_world;
            const CharacterShape& m_shape;
            float m_feetRadius;
            float m_standingUp;             // y normaly nejprudsiho svahu, na kterem se stoji
            float m_slideSteepness = 0.0f;  // vodorovna cast normaly svahu, po kterem se sjizdi
        };

    }

    bool CharacterShape::isValid() const noexcept
    {
        const bool sizes = std::isfinite(height) && radius > 0.0f && stepHeight > 0.0f
            && height >= stepHeight + 2.0f * radius;
        const bool slope = maxSlope >= 0.0f && maxSlope <= 89.0f
            && (stepHeight + radius) * std::cos(Math::deg2rad(maxSlope)) >= radius;
        const bool fall = std::isfinite(gravity) && gravity > 0.0f
            && std::isfinite(maxFallSpeed) && maxFallSpeed > 0.0f;
        return sizes && slope && fall;
    }

    CharacterState moveCharacter(const CollisionWorld& world, const CharacterShape& shape, const CharacterState& state,
                                 const Vec4& walkVelocity, float dt) noexcept
    {
        const bool finiteMove = std::isfinite(walkVelocity.x) && std::isfinite(walkVelocity.z) && std::isfinite(dt);
        const bool finiteState = std::isfinite(state.feet.x) && std::isfinite(state.feet.y)
            && std::isfinite(state.feet.z) && std::isfinite(state.fallSpeed);
        if (!shape.isValid() || !finiteMove || !finiteState || dt < 0.0f || state.fallSpeed < 0.0f)
        {
            static std::atomic<bool> reported{ false };   // vola se kazdy krok logiky
            if (!reported.exchange(true))
            {
                Core::Log::error("kolize: neplatny tvar, stav, rychlost nebo krok postavy, postava stoji");
            }
            GLIBPP_CONTRACT_ASSERT(false, "moveCharacter: neplatny vstup");
            return state;
        }

        CharacterState result = state;
        const float fallSpeedBefore = state.fallSpeed;
        if (!result.grounded)
        {
            result.fallSpeed = std::min(fallSpeedBefore + shape.gravity * dt, shape.maxFallSpeed);
        }

        // Kousek pohybu musi byt kratsi nez polomer (jinak by osa prosla stenou)
        // i nez schod (jinak by se nohy dostaly pod prudky svah).
        const Vec4 walk(walkVelocity.x * dt, 0.0f, walkVelocity.z * dt, 0.0f);
        const float longest = 0.4f * std::min(shape.radius, shape.stepHeight);
        const float distance = std::max(horizontalLength(walk), result.fallSpeed * dt);
        const MotionSteps steps = splitMotion(distance, longest);

        Mover mover(world, shape);
        for (int i = 0; i < steps.count; ++i)
        {
            mover.step(result, walk * steps.part, result.fallSpeed * dt * steps.part);
        }
        if (mover.slid() && !result.grounded)
        {
            result.fallSpeed = std::min(fallSpeedBefore + shape.gravity * mover.slideShare() * dt, shape.maxFallSpeed);
        }
        return result;
    }

}
