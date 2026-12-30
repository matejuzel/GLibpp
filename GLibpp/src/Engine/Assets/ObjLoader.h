#pragma once

#include "IModelLoader.h"
#include <string>

namespace GLibpp::Assets
{

    // Loader Wavefront .obj souboru.
    //
    // Podporovano:
    //   v  - pozice vrcholu (x y z; pripadny 4. parametr w a barevne rozsireni se ignoruji)
    //   vt - texturovaci souradnice (u [v]; chybejici v = 0, pripadne w se
    //        ignoruje). OBJ ma v = 0
    //        DOLE, engine nahore (radky textury od shora) - loader uklada 1 - v.
    //   f  - facy: trojuhelniky i polygony (fan triangulace), 1-based i zaporne
    //        relativni indexy, vsechny tvary "v", "v/vt", "v//vn", "v/vt/vn"
    //
    // UV (backlog Funkce-13): odkazuji-li na vt VSECHNY rohy vsech facu, ma
    // MeshData UV a kazda dvojice (v, vt) je jeden vrchol Meshe - pozice s ruznymi
    // UV se zdvoji, pozice ani UV nikdy nesmichaji. Kdyz se v kazdem rohu
    // index vt shoduje s indexem v (a vt je stejne jako v), zustane poradi i
    // pocet vrcholu jako v souboru. Neodkazuje-li na vt zadny roh, je MeshData bez
    // UV (vt radky se ignoruji). Smichane facy s vt a bez nej jsou chyba.
    //
    // Preskakovano: vn, vp, s, o, g, l, p.
    // Materialy (mtllib/usemtl) se zatim ignoruji - dvirka jsou otevrena v parsovaci
    // smycce: az ModelData dostane materialy, sesbiraji se tam jmeno .mtl a usemtl sub-range.
    //
    // Text: radky ukoncene LF i CRLF; UTF-8 BOM na zacatku se preskoci.
    // Cisla nezavisle na locale; cely token musi byt cislo a konecne
    // ("1.0abc", nan, inf jsou chyba). Index facu 0 je chyba.
    //
    // Chyby (soubor nejde otevrit, poskozeny format, zadna geometrie) hlasi
    // std::runtime_error s cislem radku (load i s cestou) - loading je urceny
    // pro setup fazi (pred resources.freeze()).
    class ObjLoader final : public IModelLoader
    {
    public:

        bool supportsExtension(std::string_view ext) const override;

        // nacte a naparsuje .obj soubor z disku; cesta v UTF-8
        ModelData load(const std::string& path) const override;

        // parsovani primo z textu (testy, generovana / embedded data)
        static Geometry::MeshData LoadFromString(const std::string& text);
    };

}
