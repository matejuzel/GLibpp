#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>
#include "Bounds.h"
#include "Mtx4.h"

namespace GLibpp::Geometry
{

// Data trojuhelnikove geometrie: proudy atributu vrcholu a indexy po trojicich.
// Prosta data bez vlastnika a bez invariantu - plni je MeshFactory, loadery
// modelu nebo hra; zda drzi pohromade, rekne isValid(). Uloziste assetu
// (ResourceManager::meshRegister) ji overi jednou pri registraci a neplatna
// data odmitne, takze vykreslovani uz indexy nekontroluje.
//
// Kazdy atribut vrcholu je vlastni pole ("proud"). Dalsi atribut
// (napr. barva vrcholu) = dalsi nepovinne pole tady, jeho delka v
// isValid a kopie v backendech; tvurci dat, kteri ho nemaji, se nemeni.
//
// KONVENCE ORIENTACE: trojuhelnik (A, B, C) ma LIC na te strane, kam miri
// normala (B - A) x (C - A) - pri pohledu na lic jdou vrcholy proti smeru
// hodinovych rucicek (stejne jako vychozi nastaveni OpenGL a jako format
// .obj). U uzavrenych teles miri lic VEN. Ploche utvary z MeshFactory
// (quad, trojuhelnik, mrizky, teren) lezi v rovine XY licem k +Z.
//
// Na orientaci zavisi osvetleni: backendy pocitaji plochou normalu z poradi
// vrcholu a shader sviti na lic. Mesh s opacnou orientaci je proto temny
// (jen ambient). Rub se kresli taky,
// pokud ho material nevynecha (Assets::Material::cullBack).
struct MeshData
{

    // Vrcholy v souradnicich meshe; w je 1 (body) - MeshFactory a loadery
    // jinak nevyrabi, ale applyTransformation s neafinni matici (posledni
    // radek jiny nez 0 0 0 1) w zmeni a isValid to nehlida.
    std::vector<Vec4> positions;

    // Indexy do positions po trojicich, jedna trojice = jeden trojuhelnik
    // s orientaci podle konvence vyse.
    std::vector<uint32_t> indices;

    // UV per vrchol, prokladane [u0, v0, u1, v1, ...], v = 0 je horni radek
    // textury. Prazdne = mesh bez UV (backend dosadi nuly). Hodnoty mimo 0..1
    // jsou dovolene (samplery opakuji texturu).
    std::vector<float> uvs;

    // Normaly vrcholu pro hladke osvetleni (shader SmoothLambert), prokladane
    // [x0, y0, z0, x1, ...], jednotkove, z lice ven. Prazdne = mesh bez normal
    // (vychozi; tvary z MeshFactory je nemaji): kresli se s plochou normalou
    // trojuhelniku. Nulova normala = totez pro jeden vrchol. Spocita je
    // MeshModifier::SmoothNormals.
    std::vector<float> normals;

    // Barvy vrcholu ARGB (0xAARRGGBB), jedna na vrchol. Prazdne = mesh bez
    // barev (vychozi). Cte je jen shader, ktery o ne stoji
    // (Assets::usesVertexColors, napr. TexturedLitColored: barva nasobi
    // texturu, alfa je vaha pro michani - vrstvy terenu); ostatni kresleni
    // za ne neplati. Backlog Funkce-33.
    std::vector<uint32_t> colors;

    // Vlastni hodnoty vrcholu pro vertex shader klienta: customCount (1 az
    // kMaxCustom) cisel na vrchol za sebou, treba vaha ohybu ve vetru. Engine
    // je jen dopravi (Assets::VertexInput::custom), vyznam zna shader a ten, kdo
    // data pripravil. Prazdne a customCount 0 = mesh je nema (vychozi), shader
    // dostane nuly a mesh za ne neplati pamet. Backlog Funkce-60.
    static constexpr uint32_t kMaxCustom = 4;
    std::vector<float> custom;
    uint32_t customCount = 0;

    // Drzi data pohromade? Indexu je nasobek tri, kazdy ukazuje na existujici
    // vrchol, UV jsou bud prazdna, nebo dve na vrchol, normaly bud prazdne,
    // nebo tri slozky na vrchol, barvy bud prazdne, nebo jedna na vrchol a
    // vlastnich hodnot presne customCount na vrchol. Prazdny mesh je platny
    // (nic nekresli). Hodnoty souradnic nekontroluje. Projde vsechny
    // indexy - vola se pri priprave assetu, ne ve snimku.
    bool isValid() const noexcept
    {
        if (indices.size() % 3 != 0)
        {
            return false;
        }
        if (!uvs.empty() && uvs.size() != positions.size() * 2)
        {
            return false;
        }
        if (!normals.empty() && normals.size() != positions.size() * 3)
        {
            return false;
        }
        if (!colors.empty() && colors.size() != positions.size())
        {
            return false;
        }
        if (customCount > kMaxCustom || custom.size() != positions.size() * customCount)
        {
            return false;
        }

        const uint32_t* index = indices.data();
        const size_t indexCount = indices.size();
        const size_t vertexCount = positions.size();
        for (size_t i = 0; i < indexCount; ++i)
        {
            if (index[i] >= vertexCount)
            {
                return false;
            }
        }
        return true;
    }

    // Presune vrcholy tak, aby mely stred obalky u nuly, a vrati, kde stred byl (w = 1):
    // mesh pak patri kreslit s Mtx4::Translation tohoto bodu. Stred je v nasobcich grid
    // (kladny): s celym cislem se odectenim nezaokrouhli nic, co je od nuly dal nez od
    // stredu. Sousedni meshe s posunutym povrchem (Assets::Material::displacement) na sebe
    // navazi jen s nasobkem delky jeho dlazdice. Pro mesh zadany primo v souradnicich velkeho
    // sveta (Render::DrawList::setOrigin); normaly ani UV se nemeni. Prazdny mesh vrati nulu.
    Vec4 recenter(float grid = 1.0f)
    {
        const MeshBounds bounds = computeBounds(positions);
        if (!bounds.bounded)
        {
            return Vec4(0.0f, 0.0f, 0.0f, 1.0f);
        }
        const auto middle = [grid](float low, float high)
        {
            return std::round((low + high) * 0.5f / grid) * grid;
        };
        const Vec4 center(middle(bounds.min.x, bounds.max.x), middle(bounds.min.y, bounds.max.y), middle(bounds.min.z, bounds.max.z), 1.0f);
        for (Vec4& v : positions)
        {
            v.x -= center.x;
            v.y -= center.y;
            v.z -= center.z;
        }
        return center;
    }

    // Transformuje vrcholy i normaly na miste. Orientaci zachova rotace, posun a kladne
    // meritko; zrcadleni (zaporny determinant) lic a rub prohodi - po nem je
    // potreba zavolat flipFaces(). Na docasnem meshi (CreateCube().applyTransformation(m))
    // vraci mesh sam, ne odkaz: da se predat dal bez kopie dat.
    MeshData& applyTransformation(const Mtx4& mtx) &
    {
        for (Vec4& v : positions)
        {
            v = mtx * v;
        }

        // Normaly matici kofaktoru (kolme zustanou i pri nestejnem meritku):
        // jeji radky jsou vektorove souciny radku matice.
        const Vec4 row0(mtx.at(0, 0), mtx.at(0, 1), mtx.at(0, 2), 0.0f);
        const Vec4 row1(mtx.at(1, 0), mtx.at(1, 1), mtx.at(1, 2), 0.0f);
        const Vec4 row2(mtx.at(2, 0), mtx.at(2, 1), mtx.at(2, 2), 0.0f);
        // (p x q) . normal
        const auto dotWithCross = [](const Vec4& p, const Vec4& q, const float* normal)
        {
            const float crossX = p.y * q.z - p.z * q.y;
            const float crossY = p.z * q.x - p.x * q.z;
            const float crossZ = p.x * q.y - p.y * q.x;
            return crossX * normal[0] + crossY * normal[1] + crossZ * normal[2];
        };
        for (size_t i = 0; i + 2 < normals.size(); i += 3)
        {
            float* const normal = normals.data() + i;
            const float x = dotWithCross(row1, row2, normal);
            const float y = dotWithCross(row2, row0, normal);
            const float z = dotWithCross(row0, row1, normal);
            const float length = std::sqrt(x * x + y * y + z * z);
            const float inverse = length > 0.0f ? 1.0f / length : 0.0f;
            normal[0] = x * inverse;
            normal[1] = y * inverse;
            normal[2] = z * inverse;
        }
        return *this;
    }

    [[nodiscard]] MeshData applyTransformation(const Mtx4& mtx) &&
    {
        applyTransformation(mtx);   // *this ma jmeno, vola se varianta vyse
        return std::move(*this);
    }

    // Prohodi lic a rub vsech trojuhelniku a otoci normaly. Je to nastroj pro data s opacnou
    // orientaci, nez je konvence vyse (cizi model, zrcadlena geometrie) - pro
    // meshe z MeshFactory a pro bezne .obj se volat nema.
    MeshData& flipFaces() &
    {
        for (size_t i = 0; i + 2 < indices.size(); i += 3)
        {
            std::swap(indices[i + 1], indices[i + 2]);
        }
        for (float& n : normals)
        {
            n = -n;
        }
        return *this;
    }

    [[nodiscard]] MeshData flipFaces() &&
    {
        flipFaces();
        return std::move(*this);
    }
};

}
