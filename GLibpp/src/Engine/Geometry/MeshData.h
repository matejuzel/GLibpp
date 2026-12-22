#pragma once
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>
#include "Mtx4.h"

namespace GLibpp::Geometry {

// Data trojuhelnikove geometrie: proudy atributu vrcholu a indexy po trojicich.
// Prosta data bez vlastnika a bez invariantu - plni je MeshFactory, loadery
// modelu nebo hra; zda drzi pohromade, rekne isValid(). Uloziste assetu
// (ResourceManager::meshRegister) ji overi jednou pri registraci a neplatna
// data odmitne, takze vykreslovani uz indexy nekontroluje.
//
// Kazdy atribut vrcholu je vlastni pole ("proud"). Dalsi atribut (napr.
// normaly pro hladke stinovani) = dalsi nepovinne pole tady, jeho delka v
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
// (jen ambient). Viditelnost na orientaci nezavisi - rub se neorezava.
struct MeshData {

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

    // Drzi data pohromade? Indexu je nasobek tri, kazdy ukazuje na existujici
    // vrchol a UV jsou bud prazdna, nebo dve na vrchol. Prazdny mesh je
    // platny (nic nekresli). Hodnoty souradnic nekontroluje. Projde vsechny
    // indexy - vola se pri priprave assetu, ne ve snimku.
    bool isValid() const noexcept
    {
        if (indices.size() % 3 != 0) return false;
        if (!uvs.empty() && uvs.size() != positions.size() * 2) return false;

        const uint32_t* index = indices.data();
        const size_t indexCount = indices.size();
        const size_t vertexCount = positions.size();
        for (size_t i = 0; i < indexCount; ++i)
            if (index[i] >= vertexCount) return false;
        return true;
    }

    // Transformuje vrcholy na miste. Orientaci zachova rotace, posun a kladne
    // meritko; zrcadleni (zaporny determinant) lic a rub prohodi - po nem je
    // potreba zavolat flipFaces().
    MeshData& applyTransformation(const Mtx4& mtx)
    {
        for (Vec4& v : positions) v = mtx * v;
        return *this;
    }

    // Prohodi lic a rub vsech trojuhelniku. Je to nastroj pro data s opacnou
    // orientaci, nez je konvence vyse (cizi model, zrcadlena geometrie) - pro
    // meshe z MeshFactory a pro bezne .obj se volat nema.
    MeshData& flipFaces()
    {
        for (size_t i = 0; i + 2 < indices.size(); i += 3)
            std::swap(indices[i + 1], indices[i + 2]);
        return *this;
    }
};

}
