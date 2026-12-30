#pragma once
#include <functional>

#include "MeshData.h"

namespace GLibpp::Geometry
{

// Zakladni primitiva. Vsechna dodrzuji konvenci orientace z MeshData.h: uzavrena
// telesa (krychle, koule, valec, icosan, icosphere) maji lic ven, ploche
// utvary v rovine XY (quad, ram, trojuhelnik, teren) licem k +Z.
// Hlida to test_meshfactory.cpp.
//
// Vsechny utvary jsou vystredene v pocatku (krome terenu, ten zacina v
// pocatku a roste do +X, +Y), osa teles je Y. UV maji jen quad a teren
// (CreateGridHeightmap); ostatni maji UV prazdne.
// Rozmery se nekontroluji: zaporny nebo nulovy rozmer da zrcadleny nebo
// degenerovany mesh. Funkce alokuji (pri nedostatku pameti vyhodi) - patri
// do pripravy assetu, ne do snimku. Volat smi kterekoli vlakno (sdileny
// stav nemaji).
class MeshFactory
{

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

    // Staticky teren: frakralni (hodnotovy) sum do vysky mrizky. size*size
    // vrcholu v mesh prostoru (x, y = plocha, z = vyska), 6*(size-1)^2 indexu a UV; licem k +Z, size < 2 = prazdny mesh.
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