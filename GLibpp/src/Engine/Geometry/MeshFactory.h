#pragma once
#include <functional>

#include "MeshData.h"

namespace GLibpp::Geometry {

// Zakladni primitiva. Vsechna dodrzuji konvenci orientace z MeshData.h: uzavrena
// telesa (krychle, koule, valec, icosan, icosphere) maji lic ven, ploche
// utvary v rovine XY (quad, ram, trojuhelnik, mrizky, teren) licem k +Z.
// Hlida to test_meshfactory.cpp.
//
// Vsechny utvary jsou vystredene v pocatku (krome mrizek, ty zacinaji v
// pocatku a rostou do +X, +Y), osa teles je Y. UV maji jen quad a mrizky
// (CreateGridWave, CreateGridHeightmap); ostatni maji UV prazdne.
// Rozmery se nekontroluji: zaporny nebo nulovy rozmer da zrcadleny nebo
// degenerovany mesh. Funkce alokuji (pri nedostatku pameti vyhodi) - patri
// do pripravy assetu, ne do snimku. Volat smi kterekoli vlakno (sdileny
// stav nemaji; CreateGrid s rozhozenim viz nize).
class MeshFactory {

public:

	// Ctverec o strane size v rovine XY, licem k +Z, 4 vrcholy a 2
	// trojuhelniky. UV pokryva celou texturu jednou, v = 0 nahore (+Y).
	static MeshData CreateQuad(float size = 1.0f);

	// ram kolem quadu: prstenec ze 4 tenkych pasu v XY rovine (8 vrcholu,
	// 8 trojuhelniku); vnitrni hrana = size - 2*thickness, vnejsi = size
	static MeshData CreateQuadFrame(float size = 1.0f, float thickness = 0.05f);

	// Rovnostranny trojuhelnik o strane size v rovine XY, licem k +Z,
	// teziste v pocatku, spicka nahore (+Y).
	static MeshData CreateTriangle(float size = 1.0f);

	// Krychle o hrane side: 8 sdilenych vrcholu, 12 trojuhelniku.
	static MeshData CreateCube(float side = 1.0f);

	// UV koule (poledniky a rovnobezky): segments rovnobezkovych pasu i
	// poledniku, poly na +Y a -Y. Vrcholy na sevu a polech jsou zdvojene
	// (u polu vznikaji degenerovane trojuhelniky). segments < 3 = prazdny mesh.
	static MeshData CreateSphere(float radius = 1.0f, uint32_t segments = 16);

	// Valec s osou Y od -height/2 do +height/2, s podstavami (stredovy
	// vrchol kazde podstavy). Vrcholy hran jsou sdilene mezi plastem a
	// podstavou. segments < 3 = prazdny mesh.
	static MeshData CreateCylinder(float radius = 1.0f, float height = 1.0f, uint32_t segments = 16);

	// Pravidelny dvacetisten (ikosaedr) vepsany do koule o polomeru radius:
	// 12 vrcholu, 20 trojuhelniku.
	static MeshData CreateIcosan(float radius = 1.0f);

	// Ikosaedr subdivisions-krat rozdeleny (MeshModifier::Subdivide) a
	// vrcholy posunute na kouli: 20 * 4^subdivisions trojuhelniku, pocet
	// roste rychle (7 = 327 680). 0 = CreateIcosan.
	static MeshData CreateIcosphere(float radius = 1.0f, uint32_t subdivisions = 1);

	// Mrizka size x size vrcholu s rozestupem 1 v rovine XY od (0, 0) do
	// (size-1, size-1), licem k +Z, bez UV. distort > 0 nahodne posune
	// vrcholy v X a Y az o +-distort/2 - z rand() volajiciho vlakna (v MSVC
	// CRT ma kazde vlakno svuj stav, nove zacina se seedem 1), takze
	// vysledek zavisi na tom, kdo a kdy vola. size < 2 = prazdny mesh.
	static MeshData CreateGrid(uint32_t size = 1, float distort = 0.0f);

	// Mrizka jako CreateGrid (bez rozhozeni) s radialni vlnou ve vysce:
	// z = waveHeight * sin(vzdalenost od stredu - time * speed). UV pokryva
	// texturu jednou, ale v roste s +Y - proti CreateQuad je textura svisle
	// prevracena. size < 2 = prazdny mesh.
	static MeshData CreateGridWave(uint32_t size = 1, float waveHeight = 0.5f, float time = 0.0f, float speed = 1.0f);

	// Prepocita na miste vysku vlny meshe z CreateGridWave, bez alokaci.
	// size musi byt tataz jako pri vytvoreni; mesh s jinym poctem vrcholu
	// nez size*size se tise nezmeni. Data sdileneho meshe meni jen
	// vlastnik dat (u registrovaneho meshe render vlakno, viz
	// ResourceManager::meshGetDynamic).
	static void UpdateGridWave(MeshData& msh, uint32_t size, float waveHeight, float time, float speed);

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
	static MeshData CreateGridHeightmap(uint32_t size, float spacing, float amplitude, uint32_t seed,
	                                float uvRepeat = 16.0f,
	                                const std::function<float(float x, float y)>& heightScale = {});

};

}