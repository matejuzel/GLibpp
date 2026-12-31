#pragma once

#include "CollisionWorld.h"
#include "Vec4.h"

#include <algorithm>
#include <cmath>

namespace GLibpp::Physics
{

    // Vnitrni pomucky pohybu v pevnem svete (Character.cpp, SphereMotion.cpp).
    // Hra je nepouziva.
    namespace detail
    {

        // Kratsi delka se bere jako nulova.
        inline constexpr float kTiny = 1e-6f;

        // Jak daleko od sebe smi zaokrouhlovani posunout dva body, ktere jsou v
        // miste p tentyz.
        inline float roundingAt(const Vec4& p) noexcept
        {
            return 5e-7f * std::max({ 1.0f, std::fabs(p.x), std::fabs(p.y), std::fabs(p.z) });
        }

        // Skalarni soucin bez slozky w.
        inline float dot(const Vec4& a, const Vec4& b) noexcept
        {
            return a.x * b.x + a.y * b.y + a.z * b.z;
        }

        inline float lengthOf(const Vec4& v) noexcept
        {
            return std::sqrt(dot(v, v));
        }

        inline bool isFinite(const Vec4& v) noexcept
        {
            return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
        }

        // Jednotkova normala; trojuhelniky bez plochy svet nema.
        inline Vec4 normalOf(const CollisionTriangle& triangle) noexcept
        {
            const Vec4 normal = Vec4::cross(triangle.b - triangle.a, triangle.c - triangle.a);
            const Vec4 direction(normal.x, normal.y, normal.z, 0.0f);
            return direction * (1.0f / lengthOf(direction));
        }

        // Nejblizsi bod trojuhelniku k bodu p (Ericson, Real-Time Collision Detection, 5.1.5).
        inline Vec4 closestOnTriangle(const Vec4& p, const CollisionTriangle& t) noexcept
        {
            const Vec4 ab = t.b - t.a;
            const Vec4 ac = t.c - t.a;
            const Vec4 ap = p - t.a;
            const float d1 = dot(ab, ap);
            const float d2 = dot(ac, ap);
            if (d1 <= 0.0f && d2 <= 0.0f)
            {
                return t.a;
            }
            const Vec4 bp = p - t.b;
            const float d3 = dot(ab, bp);
            const float d4 = dot(ac, bp);
            if (d3 >= 0.0f && d4 <= d3)
            {
                return t.b;
            }
            const float vc = d1 * d4 - d3 * d2;
            if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f)
            {
                return t.a + ab * (d1 / (d1 - d3));
            }
            const Vec4 cp = p - t.c;
            const float d5 = dot(ab, cp);
            const float d6 = dot(ac, cp);
            if (d6 >= 0.0f && d5 <= d6)
            {
                return t.c;
            }
            const float vb = d5 * d2 - d1 * d6;
            if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f)
            {
                return t.a + ac * (d2 / (d2 - d6));
            }
            const float va = d3 * d6 - d5 * d4;
            if (va <= 0.0f && d4 >= d3 && d5 >= d6)
            {
                return t.b + (t.c - t.b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
            }
            const float scale = 1.0f / (va + vb + vc);
            return t.a + ab * (vb * scale) + ac * (vc * scale);
        }

        // Pohyb rozdeleny na kousky: count krat cast part z celku.
        struct MotionSteps
        {
            int count = 1;
            float part = 1.0f;
        };

        // Kousky delky nejvys longest; co se do kMaxMotionSteps nevejde, se zahodi.
        inline MotionSteps splitMotion(float distance, float longest) noexcept
        {
            const float wanted = std::max(std::ceil(distance / longest), 1.0f);
            if (wanted > float(kMaxMotionSteps))
            {
                return { kMaxMotionSteps, longest / distance };
            }
            return { int(wanted), 1.0f / wanted };
        }

    }

}
