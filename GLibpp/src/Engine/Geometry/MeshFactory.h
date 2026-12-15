#pragma once
#include <functional>

#include "Mesh.h"

namespace GLibpp::Geometry {

// Zakladni primitiva. Vsechna dodrzuji konvenci orientace z Mesh.h: uzavrena
// telesa (krychle, koule, valec, icosan, icosphere) maji lic ven, ploche
// utvary v rovine XY (quad, ram, trojuhelnik, mrizky, teren) licem k +Z.
// Hlida to test_meshfactory.cpp.
class MeshFactory {

public:

	static Mesh CreateQuad(float size = 1.0f);

	// ram kolem quadu: prstenec ze 4 tenkych pasu v XY rovine (8 vrcholu,
	// 8 trojuhelniku); vnitrni hrana = size - 2*thickness, vnejsi = size
	static Mesh CreateQuadFrame(float size = 1.0f, float thickness = 0.05f);

	static Mesh CreateTriangle(float size = 1.0f);

	static Mesh CreateCube(float side = 1.0f);
	static Mesh CreateSphere(float radius = 1.0f, uint32_t segments = 16);
	static Mesh CreateCylinder(float radius = 1.0f, float height = 1.0f, uint32_t segments = 16);
	static Mesh CreateIcosan(float radius = 1.0f);
	static Mesh CreateIcosphere(float radius = 1.0f, uint32_t subdivisions = 1);
	static Mesh CreateGrid(uint32_t size = 1, float distort = 0.0f);
	static Mesh CreateGridWave(uint32_t size = 1, float waveHeight = 0.5f, float time = 0.0f, float speed = 1.0f);

	// aktualizuje in-place vysku vlny meshe vytvoreneho pres CreateGridWave (stejne size!) - zadne alokace
	static void UpdateGridWave(Mesh& msh, uint32_t size, float waveHeight, float time, float speed);

	// Staticky teren: frakralni (hodnotovy) sum do vysky mrizky. size*size
	// vrcholu v mesh prostoru (x, y = plocha, z = vyska), 6*(size-1)^2 indexu a UV.
	//
	// spacing = rozestup vrcholu ve svetovych jednotkach, takze ROZLISENI mrizky
	// je nezavisle na jeji ROZLOZE (size-1)*spacing. To je podstatne: detail
	// terenu ma nest textura, ne geometrie - hustá mrizka jen vyrobi statisice
	// sub-pixelovych trojuhelniku, za ktere rasterizer plati plnou rezii.
	//
	// heightScale(x, y) (nepovinne) nasobi vysku vrcholu v bode (x, y) mrizky
	// (SVETOVE jednotky od rohu, 0..(size-1)*spacing) - tvarovani terenu
	// klientem, napr. rovny pruh pod vozovkou dema (0 = rovina, 1 = plna vyska).
	// Prazdna funkce = beze zmeny.
	//
	// uvRepeat = kolik svetovych jednotek pripada na jedno zopakovani textury;
	// UV zamerne prerustaji pres 1 (samplery wrapuji, viz ShaderTextured),
	// jinak by se jedna textura roztahla pres cely teren.
	static Mesh CreateGridHeightmap(uint32_t size, float spacing, float amplitude, uint32_t seed,
	                                float uvRepeat = 16.0f,
	                                const std::function<float(float x, float y)>& heightScale = {});

};

}