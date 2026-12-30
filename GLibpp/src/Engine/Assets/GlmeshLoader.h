#pragma once

#include "IModelLoader.h"
#include <cstddef>
#include <cstdint>
#include <string>

namespace GLibpp::Assets
{

    // Loader predpripraveneho binarniho formatu siti ".glmesh" (backlog
    // Streaming-6): data se jen prectou a overi, nic se neparsuje. Pise ho
    // nastroj, ktery sit pripravi (napr. terrainviews tools/export_glibpp.py).
    //
    // Format (little-endian, bez zarovnani; x64 je little-endian):
    //   offset 0   char[8]   magie "GLMESH\0\0"
    //          8   uint32    verze = 1
    //         12   uint32    priznaky: bit 0 = UV, bit 1 = barvy vrcholu, bit 2 = normaly,
    //                        bity 3 az 5 = kolik vlastnich hodnot ma vrchol (0 az 4);
    //                        ostatni bity musi byt 0
    //         16   uint32    pocet vrcholu V  (>= 1)
    //         20   uint32    pocet indexu I   (>= 3, nasobek 3)
    //         24   float32   pozice x y z, V krat
    //              float32   UV u v, V krat - jen s priznakem UV; konvence
    //                        Meshe: v = 0 je HORNI radek textury (na rozdil
    //                        od OBJ se nic neotaci)
    //              uint32    barva ARGB, V krat - jen s priznakem barev
    //                        (MeshData::colors, Funkce-33)
    //              float32   normala x y z, V krat - jen s priznakem normal
    //                        (MeshData::normals, jednotkova; Funkce-54)
    //              float32   vlastni hodnoty, V krat jejich pocet - jen kdyz
    //                        nejake jsou (MeshData::custom, Funkce-60)
    //              uint32    indexy, I krat, po trojicich (trojuhelniky)
    // Soubor konci presne za indexy.
    //
    // Kontrakt: MeshData ma presne V vrcholu (w = 1), I indexu v poradi ze
    // souboru, s priznakem UV i 2V hodnot UV, s priznakem barev V barev
    // s priznakem normal 3V slozek normal a vlastnich hodnot
    // tolik, kolik rikaji priznaky. Odmitne (std::runtime_error s
    // popisem a u load i s cestou - chyba prostredi pri startu, loading patri
    // do setup): spatnou magii, jinou verzi, nezname priznaky, nulovy pocet
    // vrcholu, pocet indexu mimo nasobek 3 nebo nulu, velikost dat jinou nez
    // podle hlavicky (kratsi i delsi), index mimo vrcholy a pozici, normalu nebo vlastni hodnotu, ktera
    // neni konecne cislo (NaN, nekonecno). load overi hlavicku a velikost souboru
    // drive, nez alokuje pamet na data; i nedostatek pameti hlasi jako
    // std::runtime_error s cestou. UV se na konecnost nekontroluji.
    class GlmeshLoader final : public IModelLoader
    {
    public:

        static constexpr char kMagic[8] = { 'G', 'L', 'M', 'E', 'S', 'H', '\0', '\0' };
        static constexpr uint32_t kVersion = 1;
        static constexpr uint32_t kFlagUv = 1u;
        static constexpr uint32_t kFlagColors = 2u;
        static constexpr uint32_t kFlagNormals = 4u;
        static constexpr uint32_t kCustomShift = 3;    // pocet vlastnich hodnot, 3 bity
        static constexpr uint32_t kCustomMask = 7u << kCustomShift;
        static constexpr size_t kHeaderSize = 24;

        bool supportsExtension(std::string_view ext) const override;

        // nacte a overi .glmesh soubor z disku
        ModelData load(const std::string& path) const override;

        // overeni a prevod primo z bajtu (testy)
        static Geometry::MeshData LoadFromBytes(const uint8_t* data, size_t size);
    };

}
