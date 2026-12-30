// Matematika: konvence projekci, hodnotovy sum, cistota Vec4::cross, interpolace pres ADL.
//
// Vsechna volani Lerp/Slerp jsou zamerne NEKVALIFIKOVANA - je to zaroven test
// konvence "skryty friend nalezeny pres ADL" (viz CLAUDE.md).

#include <cmath>
#include <algorithm>
#include <string>

#include "Vec4.h"
#include "Mtx4.h"
#include "Quaternion.h"
#include "Mathematics.h"
#include "ValueNoise.h"

#include "TestRunner.h"

namespace
{

    // NDC hloubka bodu, ktery lezi v pohledovem prostoru ve vzdalenosti dist
    // pred kamerou (kamera hledi po -Z, takze view z = -dist)
    float ndcDepthAt(const Mtx4& projection, float dist)
    {
        Vec4 clip = projection * Vec4(0.0f, 0.0f, -dist, 1.0f);
        clip.divideW();
        return clip.z;
    }

    bool nearlyEqualVec(const Vec4& a, const Vec4& b, float eps = 1e-4f)
    {
        using GLibppTests::nearlyEqual;
        return nearlyEqual(a.x, b.x, eps) && nearlyEqual(a.y, b.y, eps)
            && nearlyEqual(a.z, b.z, eps) && nearlyEqual(a.w, b.w, eps);
    }

    bool nearlyEqualMtx(const Mtx4& a, const Mtx4& b, float eps = 1e-4f)
    {
        for (int i = 0; i < 16; ++i)
        {
            if (!GLibppTests::nearlyEqual(a.getRawData()[i], b.getRawData()[i], eps))
            {
                return false;
            }
        }
        return true;
    }

    Vec4 projected(const Mtx4& projection, const Vec4& p)
    {
        Vec4 r = projection * p;
        r.divideW();
        return r;
    }

}

namespace GLibppTests
{

    void runMathTests()
    {
        section("Projekce - konvence clip-space Z");

        const float nearZ = 0.5f;
        const float farZ = 100.0f;

        // Na tomhle stoji depth buffer: kDepthFar = 1.0f a test "mensi vyhrava"
        const Mtx4 persp = Mtx4::Perspective(GLibpp::Math::deg2rad(60.0f), 16.0f / 9.0f, nearZ, farZ);
        check(nearlyEqual(ndcDepthAt(persp, nearZ), -1.0f), "Perspective: near rovina -> NDC z = -1");
        check(nearlyEqual(ndcDepthAt(persp, farZ), 1.0f), "Perspective: far rovina -> NDC z = +1");
        check(ndcDepthAt(persp, 1.0f) < ndcDepthAt(persp, 10.0f),
            "Perspective: hloubka roste se vzdalenosti (blizsi = mensi z)");

        // rozsah x a y: okraj zorneho uhlu padne na okraj obrazu
        const Mtx4 wide = Mtx4::Perspective(GLibpp::Math::deg2rad(90.0f), 2.0f, 1.0f, 10.0f);
        const Vec4 corner = projected(wide, Vec4(6.0f, 3.0f, -3.0f, 1.0f));
        check(nearlyEqual(corner.x, 1.0f) && nearlyEqual(corner.y, 1.0f),
            "Perspective: fov je svisly uhel a aspect sirka / vyska");

        section("Mtx4 - skladani, otoceni, determinant");

        const float quarter = GLibpp::Math::deg2rad(90.0f);
        const Vec4 point(1.0f, 1.0f, 1.0f, 1.0f);
        check(nearlyEqualVec((Mtx4::Translation(1.0f, 2.0f, 3.0f) * Mtx4::Scaling(2.0f)) * point, Vec4(3.0f, 4.0f, 5.0f, 1.0f)),
            "A * B: nejdriv se pouzije B, pak A");
        check(nearlyEqualVec(Mtx4::Identity().translate(1.0f, 2.0f, 3.0f).scale(2.0f) * point, Vec4(3.0f, 4.0f, 5.0f, 1.0f)),
            "retezeni translate().scale() nasobi zprava");
        check(nearlyEqualVec(Mtx4::Translation(1.0f, 2.0f, 3.0f) * Vec4(1.0f, 0.0f, 0.0f, 0.0f), Vec4(1.0f, 0.0f, 0.0f, 0.0f)),
            "smer (w = 0) se neposouva");
        check(nearlyEqualVec(Mtx4::RotationX(quarter) * Vec4(0.0f, 1.0f, 0.0f, 0.0f), Vec4(0.0f, 0.0f, 1.0f, 0.0f))
            && nearlyEqualVec(Mtx4::RotationY(quarter) * Vec4(0.0f, 0.0f, 1.0f, 0.0f), Vec4(1.0f, 0.0f, 0.0f, 0.0f))
            && nearlyEqualVec(Mtx4::RotationZ(quarter) * Vec4(1.0f, 0.0f, 0.0f, 0.0f), Vec4(0.0f, 1.0f, 0.0f, 0.0f)),
            "RotationX / Y / Z: pravidlo prave ruky (Y -> Z, Z -> X, X -> Y)");

        const Mtx4 general(
            2.0f, 1.0f, 0.5f, 3.0f,
            1.0f, 3.0f, -1.0f, -1.0f,
            0.5f, -1.0f, 2.0f, 1.5f,
            0.25f, 1.0f, 0.5f, 1.0f);   // bez nul: nulovy prvek by chybu ve svem clenu skryl
        check(nearlyEqual(Mtx4::Scaling(2.0f, 3.0f, 4.0f).determinant(), 24.0f)
            && nearlyEqual(general.determinant(), 11.5625f),
            "determinant: meritko da soucin, obecna matice rucne spocitanou hodnotu");

        // kamera v (5, 0, 0) hledi na pocatek: vpravo ma -Z, nahore +Y
        const Mtx4 view = Mtx4::LookAt(Vec4(5.0f, 0.0f, 0.0f, 1.0f), Vec4(0.0f, 0.0f, 0.0f, 1.0f), Vec4(0.0f, 1.0f, 0.0f, 0.0f));
        check(nearlyEqualVec(view * Vec4(0.0f, 0.0f, 0.0f, 1.0f), Vec4(0.0f, 0.0f, -5.0f, 1.0f)),
            "LookAt: cil lezi pred kamerou na -Z");
        check(nearlyEqualVec(view * Vec4(5.0f, 2.0f, -1.0f, 1.0f), Vec4(1.0f, 2.0f, 0.0f, 1.0f)),
            "LookAt: vpravo je +X, nahore +Y");

        section("Vec4 - cistota cross a interpolace pres ADL");

        // regrese: cross byval mutujici (Vec4&) a tise prepisoval prijemce
        Vec4 ex(1.0f, 0.0f, 0.0f, 0.0f);
        const Vec4 ey(0.0f, 1.0f, 0.0f, 0.0f);
        const Vec4 crossResult = ex.cross(ey);

        check(nearlyEqual(ex.x, 1.0f) && nearlyEqual(ex.y, 0.0f) && nearlyEqual(ex.z, 0.0f),
            "Vec4::cross nemodifikuje prijemce");
        check(nearlyEqual(crossResult.z, 1.0f), "cross(x, y) miri po +z");

        const Vec4 mid = Lerp(Vec4(0.0f, 0.0f, 0.0f, 1.0f), Vec4(10.0f, 20.0f, 30.0f, 1.0f), 0.5f);
        check(nearlyEqual(mid.x, 5.0f) && nearlyEqual(mid.y, 10.0f) && nearlyEqual(mid.z, 15.0f),
            "Lerp(Vec4) nalezena pres ADL a interpoluje po slozkach");

        section("Quaternion - Slerp");

        const Quaternion qa = Quaternion::RotationY(0.0f);
        const Quaternion qb = Quaternion::RotationY(GLibpp::Math::deg2rad(90.0f));

        const Vec4 probe(0.0f, 0.0f, 1.0f, 0.0f);
        const Vec4 v0 = qa * probe;
        const Vec4 v1 = qb * probe;
        const Vec4 vm = Slerp(qa, qb, 0.5f) * probe;

        auto angleBetween = [](const Vec4& a, const Vec4& b)
        {
            return std::acos(std::clamp(Vec4::dot(a, b), -1.0f, 1.0f));
        };

        // definicni vlastnost slerpu: konstantni uhlova rychlost
        check(nearlyEqual(angleBetween(v0, vm), angleBetween(v0, v1) * 0.5f, 1e-3f),
            "Slerp(Quaternion) je v t=0.5 presne v pulce uhlu");
        check(nearlyEqual(Slerp(qa, qb, 0.5f).length(), 1.0f),
            "Slerp(Quaternion) vraci jednotkovy quaternion");

        // q a -q je totez otoceni: interpolace jde nejkratsi cestou
        const Quaternion negated(-qb.x, -qb.y, -qb.z, -qb.w);
        check(nearlyEqualVec(Slerp(qa, negated, 0.5f) * probe, vm, 1e-3f),
            "Slerp(Quaternion) jde nejkratsi cestou i k opacnemu zapisu");
        const Quaternion close = Slerp(qa, Quaternion::RotationY(0.02f), 0.5f);
        check(nearlyEqual(close.length(), 1.0f, 1e-6f) && nearlyEqualVec(close * probe, Quaternion::RotationY(0.01f) * probe, 1e-5f),
            "Slerp(Quaternion) blizkych orientaci je v pulce a jednotkovy");

        section("Quaternion - shoda s maticemi");

        const Quaternion qx = Quaternion::RotationX(0.4f), qy = Quaternion::RotationY(0.9f), qz = Quaternion::RotationZ(-0.6f);
        const Mtx4 mx = Mtx4::RotationX(0.4f), my = Mtx4::RotationY(0.9f), mz = Mtx4::RotationZ(-0.6f);
        check(nearlyEqualMtx(qx.toMatrix(), mx) && nearlyEqualMtx(qy.toMatrix(), my) && nearlyEqualMtx(qz.toMatrix(), mz),
            "toMatrix da tutez matici jako Mtx4::RotationX / Y / Z");
        // vsechny tri dvojice os: jedna sama nevyuzije vsechny cleny soucinu
        check(nearlyEqualMtx((qx * qy).toMatrix(), mx * my) && nearlyEqualMtx((qy * qz).toMatrix(), my * mz)
            && nearlyEqualMtx((qz * qx).toMatrix(), mz * mx), "a * b: nejdriv b, pak a (jako u matic)");
        const Vec4 v(1.0f, -2.0f, 0.5f, 1.0f);
        const Quaternion q = qz * qy * qx;
        check(nearlyEqualVec(q * v, q.toMatrix() * v), "q * v == toMatrix() * v");
        check(nearlyEqualMtx(Quaternion::FromEuler(-0.6f, 0.9f, 0.4f).toMatrix(), mz * my * mx),
            "FromEuler(yaw, pitch, roll) = RotationZ * RotationY * RotationX");
        Quaternion turned = qx;
        turned.rotateY(0.9f);
        check(nearlyEqualMtx(turned.toMatrix(), my * mx), "rotateY prida otoceni ve svetovych osach (zleva)");

        section("Hodnotovy sum (ValueNoise)");

        using GLibpp::Math::latticeHash;
        using GLibpp::Math::valueNoise;

        bool nodes = true, range = true, periodic = true;
        for (uint32_t y = 0; y < 4; ++y)
        {
            for (uint32_t x = 0; x < 4; ++x)
            {
                nodes = nodes && valueNoise(float(x), float(y), 7u) == latticeHash(x, y, 7u);
                const float px = float(x) + 0.25f, py = float(y) + 0.625f;
                const float n = valueNoise(px, py, 7u, 4u);
                range = range && n >= 0.0f && n < 1.0f;
                periodic = periodic && valueNoise(px + 4.0f, py, 7u, 4u) == n && valueNoise(px, py + 4.0f, 7u, 4u) == n;
            }
        }
        check(nodes, "sum: v uzlu mrizky ma jeho nahodnou hodnotu");
        check(range, "sum: hodnoty lezi v [0, 1)");
        check(periodic, "sum: s periodou 4 se po ctyrech uzlech opakuje v obou osach (bezesva dlazdice)");
        check(valueNoise(4.25f, 0.5f, 7u) != valueNoise(0.25f, 0.5f, 7u) && valueNoise(0.25f, 0.5f, 8u) != valueNoise(0.25f, 0.5f, 7u),
            "sum: bez periody se neopakuje a jiny seed da jiny sum");
        check(nearlyEqual(valueNoise(1.5f, 2.0f, 7u), 0.5f * (latticeHash(1u, 2u, 7u) + latticeHash(2u, 2u, 7u)), 1e-6f)
            && nearlyEqual(valueNoise(1.0f, 2.5f, 7u), 0.5f * (latticeHash(1u, 2u, 7u) + latticeHash(1u, 3u, 7u)), 1e-6f),
            "sum: uprostred hrany mrizky je prumer obou uzlu");
    }

}
