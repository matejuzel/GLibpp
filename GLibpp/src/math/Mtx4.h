#pragma once
#include <string>
#include <cstring>
#include <cmath>
#include "Vec4.h"

#include <algorithm>

// Matice 4x4 floatu. Konvence (pravidla .claude/rules/matematika-a-geometrie.md):
//  - SLOUPCOVE vektory: bod se transformuje jako M * v, matice se skladaji
//    zprava doleva (projection * view * model = nejdriv model).
//  - Ulozeni po RADCICH: data[r * 4 + c] = at(r, c); posun je v poslednim
//    sloupci (data[3], data[7], data[11]).
//  - Uhly v radianech, pravidlo prave ruky.
// Globalni typ (ne v GLibpp::Math) zamerne - je skoro v kazdem souboru.
// Obycejna hodnota: zadna metoda nealokuje (krome toString), nehazi ani
// nekontroluje vstup (NaN a nekonecna projdou dal); smi se pouzivat z
// libovolneho vlakna, sdileny stav nema.
struct Mtx4 {
    float data[16];

    // jednotkova matice
    Mtx4();

    // 16 floatu po radcich ze src (musi jich tam byt 16)
    Mtx4(const float* src);

    // 16 hodnot po radcich: mRS = radek R, sloupec S (m03 = posun v X)
    Mtx4(
        float m00, float m01, float m02, float m03,
        float m10, float m11, float m12, float m13,
        float m20, float m21, float m22, float m23,
        float m30, float m31, float m32, float m33
    );

    // special member functions — all defaulted
    Mtx4(const Mtx4&) = default;
    Mtx4(Mtx4&&) = default;
    Mtx4& operator=(const Mtx4&) = default;
    Mtx4& operator=(Mtx4&&) = default;
    ~Mtx4() = default;

	// 16 floatu po radcich (stejne jako data)
	const float* getRawData() const
    {
        return data;
    }

    // prvek v radku r a sloupci c, oba 0..3 (nekontroluje se). V Debug se
    // nevkladuje - v hot path pouzivat data[] primo (viz operator*).
    float& at(int r, int c);
    float  at(int r, int c) const;

    // Soucin matic: (A * B) * v = A * (B * v) - nejdriv B, pak A.
    Mtx4 operator*(const Mtx4& m) const;
    // Transformace vektoru vsemi ctyrmi slozkami: bod (w = 1) se posune,
    // smer (w = 0) ne. Po projekci vysledek NEDELI w (Vec4::divideW).
    Vec4 operator*(const Vec4& v) const;
    // soucet a rozdil po prvcich
    Mtx4 operator+(const Mtx4& m) const;
    Mtx4 operator-(const Mtx4& m) const;

    // this = this * m (m smi byt i *this); += a -= po prvcich
    Mtx4& operator*=(const Mtx4& m);
    Mtx4& operator+=(const Mtx4& m);
    Mtx4& operator-=(const Mtx4& m);

    // ---- Zmena na miste, vraci *this (retezitelne) ----
    // Skladajici funkce nasobi ZPRAVA: M.translate(t).rotateY(a) je
    // M * T * R, tedy bod se nejdriv otoci a pak posune.

    Mtx4& setIdentity();
    // Obecna inverze. Singularni matice (determinant presne 0) inverzi
    // nema - vysledek je nulova matice. Skoro singularni matice da velka
    // cisla bez varovani.
    Mtx4& inverse();
    // Inverze afinni matice (posledni radek 0 0 0 1 - predpoklada se,
    // nekontroluje): invertuje blok 3x3 a posun. Levnejsi nez inverse().
    // Singularni blok 3x3 = nulova matice jako u inverse().
    Mtx4& inverseAffine();
    Mtx4& transpose();
    Mtx4& translate(float x, float y, float z);   // this * Translation
    Mtx4& scale(float x, float y, float z);       // this * Scaling
    Mtx4& scale(float factor);
    Mtx4& rotateX(float a);                       // this * RotationX
    Mtx4& rotateY(float a);
    Mtx4& rotateZ(float a);
    Mtx4& multiply(const Mtx4& m);                // this * m, totez co *=
    Mtx4& add(const Mtx4& m);                     // +=
    Mtx4& subtract(const Mtx4& m);                // -=
    Mtx4& multiply(float k);                      // kazdy prvek * k

    // ---- Kopie, objekt se nemeni (pravidla jako protejsky vyse) ----
    Mtx4 transposed() const;
    Mtx4 inverted() const;
    Mtx4 invertedAffine() const;

    // ---- Tovarny ----
    static Mtx4 Identity();
    // posun o (x, y, z) - v poslednim sloupci
    static Mtx4 Translation(float x, float y, float z);
    // meritko po osach; zaporne zrcadli (prohodi lic a rub, MeshData.h)
    static Mtx4 Scaling(float x, float y, float z);
    static Mtx4 Scaling(float factor);
    // Otoceni o uhel a v RADIANECH kolem osy X / Y / Z (pravidlo prave ruky).
    static Mtx4 RotationX(float a);
    static Mtx4 RotationY(float a);
    static Mtx4 RotationZ(float a);
    // View matice kamery v bode eye, ktera hledi na target (svet ->
    // kamera): kamera pak hledi po -Z, +Y je nahoru, +X doprava (konvence
    // OpenGL, k Perspective). up nemusi byt kolmy na smer pohledu, nesmi
    // s nim ale byt rovnobezny a eye se nesmi rovnat target - jinak vyjde
    // degenerovana (nulova) osa a matice bez varovani nepouzitelna.
    static Mtx4 LookAt(const Vec4& eye, const Vec4& target, const Vec4& up);
    // Perspektivni projekce kamery hledici po -Z: fov = svisly zorny uhel v
    // RADIANECH, aspect = sirka / vyska, nearZ a farZ = vzdalenosti orezovych
    // rovin (0 < nearZ < farZ). Hloubku [nearZ, farZ] mapuje na NDC z v
    // [-1, +1] (konvence OpenGL); neplatne hodnoty se nekontroluji.
    static Mtx4 Perspective(float fov, float aspect, float nearZ, float farZ);
    // Pravouhla projekce: kvadr [left, right] x [bottom, top] x vzdalenosti
    // [nearZ, farZ] pred kamerou (kamera hledi po -Z) mapuje na NDC
    // [-1, +1] ve vsech osach - stejna konvence hloubky jako Perspective,
    // takze prepnuti projekce neobrati hloubkovy test. left == right,
    // bottom == top nebo nearZ == farZ deli nulou (nekontroluje se).
    static Mtx4 Orthographic(float left, float right, float bottom, float top, float nearZ, float farZ);

    // determinant cele matice 4x4
    float determinant() const;

    // ladici vypis (alokuje): toString = ctyri zarovnane radky,
    // toStringDetail navic delky sloupcu a determinant (pouziva ho operator<<)
    std::string toString() const;
    std::string toStringDetail() const;


    // Interpolace transformace bez zkoseni: osa Z po kouli (slerp), osa Y po
    // kouli a pak dorovnana kolmo k Z, osa X dopoctena; poloha linearne.
    // Meritko se zahodi - vysledek ma jednotkove, navzajem kolme osy; to
    // neplati pro otoceni o ~180 stupnu mezi a a b (osa se pak interpoluje
    // linearne a v polovine vyjde nulova). Skryty friend nalezeny pres ADL
    // (konvence interpolace ve Vec4.h). Engine ho dnes nevola; ortonormalitu
    // vysledku hlida test_math.
    friend Mtx4 Slerp(const Mtx4& a, const Mtx4& b, float t) {

        auto slerpVec = [](const Vec4& v1, const Vec4& v2, float t) -> Vec4 {
            float dot = std::clamp(v1.dot(v2), -1.0f, 1.0f);
            if (dot > 0.9999f) return v1;
            if (dot < -0.9999f) return (v1 * (1.0f - t) + v2 * t).normalized();

            float theta_0 = std::acos(dot);
            float s1 = std::sin((1.0f - t) * theta_0) / std::sin(theta_0);
            float s2 = std::sin(t * theta_0) / std::sin(theta_0);
            return (v1 * s1) + (v2 * s2);
            };

        // 1. EXTRAKCE (Row-Major indexy: X=0,4,8; Y=1,5,9; Z=2,6,10)
        Vec4 sideA(a.data[0], a.data[4], a.data[8], 0.0f);
        Vec4 upA(a.data[1], a.data[5], a.data[9], 0.0f);
        Vec4 fwdA(a.data[2], a.data[6], a.data[10], 0.0f);

        Vec4 sideB(b.data[0], b.data[4], b.data[8], 0.0f);
        Vec4 upB(b.data[1], b.data[5], b.data[9], 0.0f);
        Vec4 fwdB(b.data[2], b.data[6], b.data[10], 0.0f);

        // 2. INTERPOLACE SMĚRŮ
        Vec4 fwd = slerpVec(fwdA.normalized(), fwdB.normalized(), t);
        Vec4 up = slerpVec(upA.normalized(), upB.normalized(), t);

        // 3. ORTONORMALIZACE (Křížový součin pro pravotočivou soustavu)
        Vec4 right = up.cross(fwd).normalized();
        up = fwd.cross(right).normalized();

        // 4. INTERPOLACE POZICE (Row-Major: translace je obvykle v posledním sloupci 3,7,11)
        float om = 1.0f - t;
        Vec4 pos(
            a.data[3] * om + b.data[3] * t,
            a.data[7] * om + b.data[7] * t,
            a.data[11] * om + b.data[11] * t,
            1.0f
        );

        // 5. SESTAVENÍ (Zpět do Row-Major layoutu)
        Mtx4 res;
        // Řádek 0
        res.data[0] = right.x; res.data[1] = up.x;   res.data[2] = fwd.x;  res.data[3] = pos.x;
        // Řádek 1
        res.data[4] = right.y; res.data[5] = up.y;   res.data[6] = fwd.y;  res.data[7] = pos.y;
        // Řádek 2
        res.data[8] = right.z; res.data[9] = up.z;   res.data[10] = fwd.z; res.data[11] = pos.z;
        // Řádek 3
        res.data[12] = 0.0f;    res.data[13] = 0.0f;  res.data[14] = 0.0f;  res.data[15] = 1.0f;

        return res;
    }

    friend std::ostream& operator<<(std::ostream& os, const Mtx4& m)
    {
		os << m.toStringDetail();
        return os;
    }

};

