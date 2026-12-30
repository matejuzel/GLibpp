#pragma once

#include "Vec4.h"
#include "Mtx4.h"

// Orientace (otoceni) jako kvaternion (x, y, z | w): vektorova cast x, y, z,
// skalarni w. Otoceni o uhel a kolem jednotkove osy n je
// (n * sin(a/2) | cos(a/2)). Uhly v radianech, pravidlo prave ruky - stejny
// smysl jako Mtx4::RotationX/Y/Z (toMatrix z nich da tutez matici).
//
// Otaceni (operator* s Vec4, toMatrix) i Slerp predpokladaji JEDNOTKOVY
// kvaternion; nejednotkovy vektor zaroven otoci i natahne. Po mnoha
// skladanich se delka rozjede - obcas normalize().
//
// Globalni typ (ne v GLibpp::Math) zamerne. Obycejna hodnota, nic nehazi
// ani nealokuje; smi se pouzivat z libovolneho vlakna.
struct Quaternion
{
    float x;
    float y;
    float z;
    float w;

    // jednotkovy kvaternion = zadne otoceni
    Quaternion() : x(0), y(0), z(0), w(1) {}

    // slozky primo, bez normalizace
    Quaternion(float x, float y, float z, float w)
        : x(x), y(y), z(z), w(w)
    {
    }

    static Quaternion Identity()
    {
        return Quaternion(0, 0, 0, 1);
    }

    // Otoceni o angle kolem osy axis (pouzije se jen xyz). Osa se
    // NENORMALIZUJE - musi byt jednotkova, jinak vysledek jednotkovy neni.
    static Quaternion FromAxisAngle(const Vec4& axis, float angle)
    {
        float half = angle * 0.5f;
        float s = sin(half);
        float c = cos(half);
        return Quaternion(axis.x * s, axis.y * s, axis.z * s, c);
    }

    // Eulerovy uhly v letecke konvenci Z-Y-X: yaw kolem osy Z, pitch kolem
    // Y, roll kolem X; vysledek = RotationZ(yaw) * RotationY(pitch) *
    // RotationX(roll), tedy nejdriv roll. POZOR: svet enginu ma nahoru +Y
    // (Camera, kola auta), takze "yaw" tady NENI otoceni kolem svisle osy
    // a neodpovida Camera::yaw. Engine ho nevola (jen ladici blok v App.h);
    // kolem svisle osy otaci RotationY nebo FromAxisAngle(Vec4(0, 1, 0, 0), a).
    static Quaternion FromEuler(float yaw, float pitch, float roll) noexcept
    {
        const float cosYaw = cosf(yaw * 0.5f);
        const float sinYaw = sinf(yaw * 0.5f);
        const float cosPitch = cosf(pitch * 0.5f);
        const float sinPitch = sinf(pitch * 0.5f);
        const float cosRoll = cosf(roll * 0.5f);
        const float sinRoll = sinf(roll * 0.5f);

        Quaternion q;
        q.w = cosRoll * cosPitch * cosYaw + sinRoll * sinPitch * sinYaw;
        q.x = sinRoll * cosPitch * cosYaw - cosRoll * sinPitch * sinYaw;
        q.y = cosRoll * sinPitch * cosYaw + sinRoll * cosPitch * sinYaw;
        q.z = cosRoll * cosPitch * sinYaw - sinRoll * sinPitch * cosYaw;
        return q;
    }

    // Normalizace na delku 1. Nulovy kvaternion se nahradi jednotkovym
    // (zadne otoceni) - normalize() na miste, normalized() jako kopie.
    void normalize()
    {
        float len = length();
        if (len == 0.0f)
        {
            x = 0;
            y = 0;
            z = 0;
            w = 1;
            return;
        }
        float inv = 1.0f / len;
        x *= inv;
        y *= inv;
        z *= inv;
        w *= inv;
    }

    Quaternion normalized() const
    {
        float len = length();
        if (len == 0.0f)
        {
            return Quaternion(0, 0, 0, 1);
        }
        float inv = 1.0f / len;
        return Quaternion(x * inv, y * inv, z * inv, w * inv);
    }

    // Skladani (Hamiltonuv soucin): (a * b) * v = a * (b * v) - nejdriv b,
    // pak a; stejne poradi jako u Mtx4. Nekomutuje.
    Quaternion operator*(const Quaternion& q) const
    {
        return Quaternion(
            w * q.x + x * q.w + y * q.z - z * q.y,
            w * q.y - x * q.z + y * q.w + z * q.x,
            w * q.z + x * q.y - y * q.x + z * q.w,
            w * q.w - x * q.x - y * q.y - z * q.z
        );
    }

    // Otoci xyz vektoru v (kolem pocatku), w vektoru zustane - bod i smer
    // se otaci stejne. Predpoklada jednotkovy kvaternion.
    Vec4 operator*(const Vec4& v) const noexcept
    {
        // q = vektorova cast kvaternionu, p = otaceny vektor:
        // t = 2 * cross(q, p);  vysledek = p + w * t + cross(q, t)
        const Vec4 vectorPart(x, y, z, 0.0f);
        const Vec4 original(v.x, v.y, v.z, 0.0f);

        const Vec4 doubled = cross(vectorPart, original) * 2.0f;
        const Vec4 rotated = original + doubled * w + cross(vectorPart, doubled);

        return Vec4(rotated.x, rotated.y, rotated.z, v.w); // w se nemění
    }


    float length() const noexcept
    {
        return sqrtf(x * x + y * y + z * z + w * w);
    }

    // skryty friend nalezeny pres ADL - viz konvence interpolace ve Vec4.h
    // Sfericka interpolace orientaci nejkratsi cestou (q a -q jsou totez
    // otoceni, b se pripadne otoci). Vstupy musi byt jednotkove, vysledek
    // pak taky je. Skoro stejne orientace se interpoluji linearne s
    // normalizaci (deleni malym sinem by ztratilo presnost).
    friend Quaternion Slerp(const Quaternion& a, const Quaternion& b, float t) noexcept
    {
        // dot product
        float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;

        // pokud je dot < 0 -> invertujeme b, aby interpolace šla nejkratší cestou
        Quaternion end = b;
        if (dot < 0.0f)
        {
            dot = -dot;
            end.x = -end.x;
            end.y = -end.y;
            end.z = -end.z;
            end.w = -end.w;
        }

        // pokud jsou quaterniony velmi blízko -> použijeme LERP
        if (dot > 0.9995f)
        {
            // lineární interpolace + normalizace
            Quaternion result(
                a.x + t * (end.x - a.x),
                a.y + t * (end.y - a.y),
                a.z + t * (end.z - a.z),
                a.w + t * (end.w - a.w)
            );
            result.normalize();
            return result;
        }

        // SLERP
        float theta = acosf(dot);
        float sinTheta = sinf(theta);

        const float weightA = sinf((1.0f - t) * theta) / sinTheta;
        const float weightB = sinf(t * theta) / sinTheta;

        return Quaternion(
            a.x * weightA + end.x * weightB,
            a.y * weightA + end.y * weightB,
            a.z * weightA + end.z * weightB,
            a.w * weightA + end.w * weightB
        );
    }

    // otoceni o angle kolem osy X / Y / Z (jednotkove)
    static Quaternion RotationX(float angle)
    {
        const float half = angle * 0.5f;
        return Quaternion(sinf(half), 0, 0, cosf(half));
    }

    static Quaternion RotationY(float angle)
    {
        const float half = angle * 0.5f;
        return Quaternion(0, sinf(half), 0, cosf(half));
    }

    static Quaternion RotationZ(float angle)
    {
        const float half = angle * 0.5f;
        return Quaternion(0, 0, sinf(half), cosf(half));
    }

    // Prida otoceni PO stavajicim: this = q * this, tedy otoceni ve
    // SVETOVYCH osach (rotateY otoci kolem svisle osy sveta, at je objekt
    // natoceny jakkoli). Pozor, Mtx4::rotateX/Y nasobi naopak zprava
    // (otoceni v lokalnich osach). Bez normalizace.
    void rotateX(float angle)
    {
        *this = RotationX(angle) * (*this);
    }

    void rotateY(float angle)
    {
        *this = RotationY(angle) * (*this);
    }

    // Matice otoceni 4x4 (bez posunu, posledni radek 0 0 0 1); pro
    // jednotkovy kvaternion q plati toMatrix() * v == q * v.
    Mtx4 toMatrix() const
    {
        float xx = x * x;
        float yy = y * y;
        float zz = z * z;
        float xy = x * y;
        float xz = x * z;
        float yz = y * z;
        float wx = w * x;
        float wy = w * y;
        float wz = w * z;

        return Mtx4(
            1 - 2 * (yy + zz), 2 * (xy - wz), 2 * (xz + wy), 0,
            2 * (xy + wz), 1 - 2 * (xx + zz), 2 * (yz - wx), 0,
            2 * (xz - wy), 2 * (yz + wx), 1 - 2 * (xx + yy), 0,
            0, 0, 0, 1
        );
    }

};
