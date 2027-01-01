#pragma once
#include <ostream>
#include <string>
#include "Vec4.h"

// Matice 4x4 floatu. Konvence (pravidla .claude/rules/matematika-a-geometrie.md):
//  - SLOUPCOVE vektory: bod se transformuje jako M * v, matice se skladaji
//    zprava doleva (projection * view * model = nejdriv model).
//  - Ulozeni po RADCICH: data[r * 4 + c] = at(r, c); posun je v poslednim
//    sloupci (data[3], data[7], data[11]).
//  - Uhly v radianech, pravidlo prave ruky.
// Globalni typ (ne v GLibpp::Math) zamerne - je skoro v kazdem souboru.
// Obycejna hodnota: zadna metoda nealokuje (krome toStringDetail), nehazi ani
// nekontroluje vstup (NaN a nekonecna projdou dal); smi se pouzivat z
// libovolneho vlakna, sdileny stav nema.
struct Mtx4
{
    float data[16];

    // jednotkova matice
    Mtx4();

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

    // ---- Zmena na miste, vraci *this (retezitelne) ----
    // Skladajici funkce nasobi ZPRAVA: M.translate(t).rotateY(a) je
    // M * T * R, tedy bod se nejdriv otoci a pak posune.

    Mtx4& translate(float x, float y, float z);   // this * Translation
    Mtx4& scale(float x, float y, float z);       // this * Scaling
    Mtx4& scale(float factor);
    Mtx4& rotateX(float a);                       // this * RotationX
    Mtx4& rotateY(float a);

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
    // Totez, pohled ale zadava smer (w = 0, delka libovolna). Kdo smer zna, at ho da
    // sem: bod kousek pred kamerou se daleko od pocatku zaokrouhli a pohled skace.
    static Mtx4 LookAlong(const Vec4& eye, const Vec4& direction, const Vec4& up);
    // Perspektivni projekce kamery hledici po -Z: fov = svisly zorny uhel v
    // RADIANECH, aspect = sirka / vyska, nearZ a farZ = vzdalenosti orezovych
    // rovin (0 < nearZ < farZ). Hloubku [nearZ, farZ] mapuje na NDC z v
    // [-1, +1] (konvence OpenGL); neplatne hodnoty se nekontroluji.
    static Mtx4 Perspective(float fov, float aspect, float nearZ, float farZ);
    // Rovnobezna projekce kamery hledici po -Z (veci se vzdalenosti nezmensuji):
    // height = kolik metru sveta se vejde na vysku obrazu, ostatni jako u
    // Perspective. Mlhu, stiny slunce a mekke okraje pruhlednych ploch engine
    // s ni nekresli (Funkce-96).
    static Mtx4 Orthographic(float height, float aspect, float nearZ, float farZ);
    // determinant cele matice 4x4
    float determinant() const;

    // ladici vypis (alokuje): zarovnane radky, delky sloupcu a determinant
    std::string toStringDetail() const;

    friend std::ostream& operator<<(std::ostream& os, const Mtx4& m)
    {
        os << m.toStringDetail();
        return os;
    }

};

