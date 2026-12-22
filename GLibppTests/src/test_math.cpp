// Matematika: konvence projekci, cistota Vec4::cross, interpolace pres ADL.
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

#include "TestRunner.h"

namespace {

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
            if (!GLibppTests::nearlyEqual(a.getRawData()[i], b.getRawData()[i], eps)) return false;
        return true;
    }

    Vec4 projected(const Mtx4& projection, const Vec4& p)
    {
        Vec4 r = projection * p;
        r.divideW();
        return r;
    }

    bool hasNonFinite(const Mtx4& m)
    {
        const float* d = m.getRawData();
        for (int i = 0; i < 16; ++i)
            if (!std::isfinite(d[i])) return true;
        return false;
    }

}

namespace GLibppTests {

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

        // Orthographic musi mit STEJNOU konvenci jako Perspective, jinak se pri
        // prepnuti projekce obrati depth test (chyba 8 z docs/analyzy/2026-08-07-codebase.md)
        const Mtx4 ortho = Mtx4::Orthographic(-10.0f, 10.0f, -10.0f, 10.0f, nearZ, farZ);
        check(nearlyEqual(ndcDepthAt(ortho, nearZ), -1.0f), "Orthographic: near rovina -> NDC z = -1");
        check(nearlyEqual(ndcDepthAt(ortho, farZ), 1.0f), "Orthographic: far rovina -> NDC z = +1");
        check(ndcDepthAt(ortho, 1.0f) < ndcDepthAt(ortho, 10.0f),
            "Orthographic: hloubka roste se vzdalenosti (stejny smysl jako Perspective)");

        // rozsah x a y: okraj zorneho uhlu padne na okraj obrazu
        const Mtx4 wide = Mtx4::Perspective(GLibpp::Math::deg2rad(90.0f), 2.0f, 1.0f, 10.0f);
        const Vec4 corner = projected(wide, Vec4(6.0f, 3.0f, -3.0f, 1.0f));
        check(nearlyEqual(corner.x, 1.0f) && nearlyEqual(corner.y, 1.0f),
            "Perspective: fov je svisly uhel a aspect sirka / vyska");
        const Mtx4 box = Mtx4::Orthographic(2.0f, 6.0f, -1.0f, 3.0f, 1.0f, 5.0f);
        check(nearlyEqualVec(box * Vec4(2.0f, -1.0f, -1.0f, 1.0f), Vec4(-1.0f, -1.0f, -1.0f, 1.0f))
            && nearlyEqualVec(box * Vec4(6.0f, 3.0f, -5.0f, 1.0f), Vec4(1.0f, 1.0f, 1.0f, 1.0f)),
            "Orthographic: nesoumerny kvadr se mapuje na [-1, 1] ve vsech osach");

        section("Mtx4 - skladani, otoceni, inverze");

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
        check(nearlyEqualMtx(general * general.inverted(), Mtx4::Identity())
            && nearlyEqualMtx(general.inverted() * general, Mtx4::Identity()),
            "inverse: M * M^-1 = M^-1 * M = I (obecna matice)");
        const Mtx4 affine = Mtx4::Translation(3.0f, -2.0f, 5.0f) * Mtx4::RotationY(0.7f) * Mtx4::RotationX(0.3f) * Mtx4::Scaling(2.0f, 3.0f, 0.5f);
        check(nearlyEqualMtx(affine * affine.invertedAffine(), Mtx4::Identity())
            && nearlyEqualMtx(affine.invertedAffine(), affine.inverted()),
            "inverseAffine: M * M^-1 = I a shoda s obecnou inverzi");
        check(nearlyEqual(Mtx4::Scaling(2.0f, 3.0f, 4.0f).determinant(), 24.0f)
            && nearlyEqual(general.determinant(), 11.5625f),
            "determinant: meritko da soucin, obecna matice rucne spocitanou hodnotu");

        Mtx4 squared = general;
        squared *= squared;
        check(nearlyEqualMtx(squared, general * general), "M *= M dava M * M (operand smi byt tentyz objekt)");
        check(general.transposed().at(0, 3) == general.at(3, 0) && general.transposed().at(2, 1) == general.at(1, 2)
            && nearlyEqualMtx(general.transposed().transposed(), general), "transpose prohodi radky a sloupce");

        // kamera v (5, 0, 0) hledi na pocatek: vpravo ma -Z, nahore +Y
        const Mtx4 view = Mtx4::LookAt(Vec4(5.0f, 0.0f, 0.0f, 1.0f), Vec4(0.0f, 0.0f, 0.0f, 1.0f), Vec4(0.0f, 1.0f, 0.0f, 0.0f));
        check(nearlyEqualVec(view * Vec4(0.0f, 0.0f, 0.0f, 1.0f), Vec4(0.0f, 0.0f, -5.0f, 1.0f)),
            "LookAt: cil lezi pred kamerou na -Z");
        check(nearlyEqualVec(view * Vec4(5.0f, 2.0f, -1.0f, 1.0f), Vec4(1.0f, 2.0f, 0.0f, 1.0f)),
            "LookAt: vpravo je +X, nahore +Y");

        section("Mtx4 - inverze singularni matice");

        // Skalovani nulou ma singularni 3x3 blok - nesmi z toho vypadnout inf/NaN
        const Mtx4 singular = Mtx4::Scaling(0.0f);
        check(!hasNonFinite(singular.invertedAffine()),
            "inverseAffine na singularni matici nevyrobi inf/NaN");
        check(!hasNonFinite(singular.inverted()),
            "inverse na singularni matici nevyrobi inf/NaN");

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

        auto angleBetween = [](const Vec4& a, const Vec4& b) {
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
        check(nearlyEqualVec(q.invert() * (q * v), v), "invert otaci zpet");
        check(nearlyEqualMtx(Quaternion::FromEuler(-0.6f, 0.9f, 0.4f).toMatrix(), mz * my * mx),
            "FromEuler(yaw, pitch, roll) = RotationZ * RotationY * RotationX");
        Quaternion turned = qx;
        turned.rotateY(0.9f);
        check(nearlyEqualMtx(turned.toMatrix(), my * mx), "rotateY prida otoceni ve svetovych osach (zleva)");

        section("Mtx4 - Slerp baze");

        // regrese: Mtx4::Slerp vracel nesmysl, dokud byl Vec4::cross mutujici
        const Mtx4 mSlerp = Slerp(Mtx4::Identity(), Mtx4::RotationY(GLibpp::Math::deg2rad(90.0f)), 0.5f);

        auto columnLength = [&](int col) {
            const Vec4 c(mSlerp.at(0, col), mSlerp.at(1, col), mSlerp.at(2, col), 0.0f);
            return c.length();
            };

        check(nearlyEqual(columnLength(0), 1.0f, 1e-3f)
            && nearlyEqual(columnLength(1), 1.0f, 1e-3f)
            && nearlyEqual(columnLength(2), 1.0f, 1e-3f),
            "Slerp(Mtx4) vraci ortonormalni bazi (jednotkove sloupce)");
    }

}
