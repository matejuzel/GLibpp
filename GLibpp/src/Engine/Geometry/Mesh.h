#pragma once
#include <vector>
#include "Mtx4.h"

// loadery modelu (GLibpp::Assets) plni Mesh vyhradne pres MeshAccess
namespace GLibpp::Assets { struct MeshAccess; }

namespace GLibpp::Geometry {

// Trojuhelnikova geometrie: vrcholy, indexy po trojicich a volitelne UV.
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
class Mesh {

	friend class MeshFactory;
    friend class MeshModifier;
    friend struct GLibpp::Assets::MeshAccess;

public:

	Mesh() = default;

    // Transformuje vrcholy na miste. Orientaci zachova rotace, posun a kladne
    // meritko; zrcadleni (zaporny determinant) lic a rub prohodi - po nem je
    // potreba zavolat flipFaces().
    Mesh& applyTransformation(const Mtx4& mtx)
    {
        for (auto& v : vertexBuffer) {
            v = mtx * v;
        }
        return *this;
    }

    // Prohodi lic a rub vsech trojuhelniku. Je to nastroj pro data s opacnou
    // orientaci, nez je konvence vyse (cizi model, zrcadlena geometrie) - pro
    // meshe z MeshFactory a pro bezne .obj se volat nema.
    Mesh& flipFaces()
    {
        // každý trojúhelník má 3 indexy
        for (size_t i = 0; i + 2 < indexBuffer.size(); i += 3)
        {
            std::swap(indexBuffer[i + 1], indexBuffer[i + 2]);
        }
        return *this;
    }


	// Vrcholy v souradnicich meshe; w je 1 (body) - MeshFactory a loadery
	// jinak nevyrabi, ale applyTransformation s neafinni matici (posledni
	// radek jiny nez 0 0 0 1) w zmeni a Mesh to nehlida.
	const std::vector<Vec4>& getVertexBuffer() const;

	// Indexy do getVertexBuffer po trojicich, jedna trojice = jeden
	// trojuhelnik s orientaci podle konvence vyse. Mesh sam nehlida, ze
	// indexy lezi ve vrcholech a ze jich je nasobek tri - zajistuji to
	// MeshFactory a loadery (MeshAccess), ktere mesh plni.
	const std::vector<uint32_t>& getIndexBuffer() const;

	// UV per vrchol, prokladane [u0, v0, u1, v1, ...], v = 0 je horni radek
	// textury. Prazdne = mesh bez UV (backend dosadi nuly); jinak ma
	// 2 * getVertexBuffer().size() hodnot. Hodnoty mimo 0..1 jsou dovolene
	// (samplery opakuji texturu).
	const std::vector<float>& getUVBuffer() const;

private:

	//void computeAABB();


	std::vector<Vec4> vertexBuffer;
	std::vector<uint32_t> indexBuffer;

	// texturovaci UV per vrchol, prokladane [u0, v0, u1, v1, ...];
	// prazdny buffer = mesh bez UV (jinak size == 2 * vertexBuffer.size()).
	// Pozn.: MeshModifier::Subdivide UV nedopocitava - pouziva se jen na
	// icosphere, ktera UV nema
	std::vector<float> uvBuffer;
	//AABB boundingBox;
};

}

