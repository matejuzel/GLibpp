#pragma once

#include "Color.h"
#include "Json.h"
#include "Mtx4.h"
#include "TextureMotion.h"
#include "Vec4.h"

#include <array>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace GLibpp::Assets
{

    // Popis sceny: co ve svete je a kde to stoji (soubor scena.json, backlog
    // Funkce-97). Jen data - nic se nenacita ani neregistruje, site a obrazky jsou
    // jmena souboru. Co z popisu vznikne, rozhoduje klient. Cte ho readScene
    // (SceneReader.h), uklada SceneWriter.h.
    //
    // Soubor je JSON v UTF-8, smi mit komentare "//". Delky v metrech, uhly ve
    // STUPNICH (v popisu uz v radianech), barvy 0..1 (u svetel i vic). Povinne je
    // jen "version": 1. Cesty k souborum plati od slozky souboru, ve kterem jsou.
    //
    //   "name"       jmeno sceny
    //   "include"    ["pocasi.json", ...]: obsah jinych souboru, jako by byl napsany
    //                pred timhle. Kazdy se vezme jednou. Co je v obou (start, bounds,
    //                material nebo model tehoz jmena), plati z pozdejsiho
    //   "editable"   true = scenu smi prepsat ukladani z programu (vychozi false)
    //   "start"      { "position": [x, y, z], "yaw", "pitch" }: kde zacina kamera
    //   "bounds"     { "min": [x, y, z], "max": [x, y, z] }: obalka sveta
    //   "materials"  { "<jmeno>": { ... } }, viz SceneMaterial
    //   "models"     { "<jmeno>": { "parts": [ { "mesh" nebo "shape", "material",
    //                "from", "to" }, ... ], "shadowDetail" } }, viz SceneModel
    //   "pieces"     [ { "material", "meshes": [ ... ] }, ... ]: site primo v
    //                souradnicich sveta (teren), kresli se v tomto poradi
    //   "objects"    [ { "name", "model", "parent", "position", "rotation", "scale",
    //                "color", "static", "light": { ... }, ... }, ... ], viz SceneObject
    //   "scatter"    [ { "model", "columns": ["x", "y", "z", "yaw", "scale"],
    //                "items": [ [ ... ], ... ] }, ... ]: hromadne umisteni, jeden
    //                radek na kus. Dalsi sloupce: pitch, roll, scaleX, scaleY,
    //                scaleZ, r, g, b; nebo jediny sloupec "matrix" (12 cisel)
    //
    // "parent" je jmeno objektu, ktery je v popisu driv a nema "static": false.
    // Zadny clen na nejvyssi urovni nesmi byt v jednom souboru dvakrat.
    //
    // Umisteni: "position" [x, y, z], "rotation" [kolem X, kolem Y, kolem Z] (nejdriv
    // Z, pak X, nakonec Y), "scale" cislo nebo [x, y, z]. Co tak zapsat nejde
    // (zkoseni), ma "matrix": 12 cisel, matice 3x4 po radcich.
    //
    // Cesty uvnitr casti, kterym engine nerozumi, resi klient sam.
    // Cokoli dalsiho na nejvyssi urovni a v objektu je SceneSection: engine tomu
    // nerozumi a preda to klientovi (pocasi, castice, zvuk ...). Nova vlastnost tak
    // prida clen a nic nemeni.

    // Cast popisu, kterou cte klient. Drzi dokument, ve kterem je.
    struct SceneSection
    {
        std::string name;
        std::shared_ptr<const Core::JsonDocument> document;
        Core::JsonValue value;
    };

    // Povrch. Nezadane hodnoty = matny nepruhledny povrch bez textury. Vyznam cisel
    // je u Assets::Material.
    struct SceneMaterial
    {
        std::string name;
        std::string texture;              // "texture"; prazdna = jen barva
        bool blend = false;               // "blend": pruhledne michani
        bool alphaTest = false;           // "alphaTest": listi, trava, ploty
        bool solid = false;               // "solid": uzavrene teleso, rub se nekresli
        bool unlit = false;               // "unlit": sviti samo, bez svetla a stinu
        float shadowOpacity = 1.0f;       // "shadowOpacity": 0..1, kolik svetla zastavi
        float maxDistance = 0.0f;         // "range": dosah zobrazeni v m, 0 = bez omezeni
        std::string heightMap;            // "bump": obrazek vysek
        float heightDepth = 0.0f;         // "bumpDepth": v nasobcich sirky obrazku
        std::string normalMap;            // "normalMap": hotova normalova mapa
        float normalStrength = 1.0f;      // "normalStrength"
        float parallaxDepth = 0.0f;       // "parallax": hloubka v nasobcich sirky obrazku
        float displacement = 0.0f;        // "displacement": skutecne posunuti povrchu v metrech
        std::string displacementMap;      // "displacementMap": obrazek s vyskou v alfe
        float displacementTile = 1.0f;    // "displacementTile": po kolika metrech se opakuje
        float specular = 0.0f;            // "specular": 0..1
        float shininess = 32.0f;          // "shininess": 1..1000
        TextureMotion motion;             // "scroll": [u, v] za sekundu,
                                          // "frames": { "columns", "rows", "rate" }
        float secondNormalScale = 0.0f;   // "ripple": { "scale", "scroll": [u, v] }
        TextureMotion secondNormalMotion;
        float refraction = 0.0f;          // "refraction": jak lame obraz za sebou, m
    };

    // Dil modelu. Kresli se od "from" do "to" metru od kamery (0 = bez omezeni);
    // navazujici rozsahy jsou urovne detailu.
    struct ScenePart
    {
        std::string mesh;       // soubor site
        std::string shape;      // misto souboru jmeno tvaru, ktery sklada klient
        std::string material;   // prazdny = vychozi
        float visibleFrom = 0.0f;
        float visibleTo = 0.0f;
    };

    struct SceneModel
    {
        std::string name;
        std::vector<ScenePart> parts;
        float shadowDetail = 1.0f;   // 0..1: kolikrat driv se dily stridaji ve stinu
    };

    struct ScenePieces
    {
        std::string material;
        std::vector<std::string> meshes;
    };

    // "light": { "offset": [x, y, z], "color": [r, g, b], "range", "flicker" }
    struct SceneLight
    {
        Vec4 offset{ 0.0f, 0.0f, 0.0f, 1.0f };   // v souradnicich objektu
        std::array<float, 3> color{ 1.0f, 1.0f, 1.0f };
        float range = 10.0f;                     // m
        float flicker = 0.0f;                    // 0..1, 0 = sviti klidne
    };

    // Vec, na ktere zalezi jednotlive.
    struct SceneObject
    {
        std::string name;
        std::string model;                       // prazdny = jen svetlo nebo slozky
        Mtx4 transform = Mtx4::Identity();       // do sveta, uz i s rodicem
        std::optional<Core::Color> color;
        std::optional<SceneLight> light;
        // false = program ho smi za behu menit a odebrat. Jen ve ctene scene, ktera je
        // "editable"; jinde by se zmena nemela kam ulozit, proto je tam vzdy true.
        bool isStatic = true;
        std::vector<SceneSection> components;    // co engine nezna
        std::string source;                      // text objektu ze souboru; jen u !isStatic
    };

    struct ScenePlacement
    {
        Mtx4 transform = Mtx4::Identity();
        Core::Color color{ 255, 255, 255 };
    };

    struct SceneScatter
    {
        std::string model;
        bool colored = false;                    // plati ScenePlacement::color
        std::vector<ScenePlacement> places;
    };

    struct SceneStart
    {
        Vec4 position{ 0.0f, 0.0f, 0.0f, 1.0f };
        float yaw = 0.0f;                        // rad, 0 = pohled do -Z
        std::optional<float> pitch;              // rad
    };

    struct SceneBounds
    {
        Vec4 min{ 0.0f, 0.0f, 0.0f, 1.0f };
        Vec4 max{ 0.0f, 0.0f, 0.0f, 1.0f };
    };

    struct SceneDescription
    {
        std::string name;
        bool editable = false;
        std::optional<SceneStart> start;
        std::optional<SceneBounds> bounds;
        std::vector<SceneMaterial> materials;    // kazde jmeno jednou
        std::vector<SceneModel> models;
        std::vector<ScenePieces> pieces;
        std::vector<SceneObject> objects;
        std::vector<SceneScatter> scatter;
        std::vector<SceneSection> sections;      // co engine nezna; pozdejsi soubor je dal
        std::filesystem::path file;              // odkud je prectena
        // Text sceny pro ulozeni. Velky svet v nem drzi desitky MB: kdo neuklada,
        // smi ho i s casti sections, objects a scatter zahodit.
        std::shared_ptr<const Core::JsonDocument> document;

        // indexy do materials a models
        std::unordered_map<std::string, size_t> materialIndex;
        std::unordered_map<std::string, size_t> modelIndex;

        // Posledni cast daneho jmena (nullptr = zadna): vlastni soubor ma prednost
        // pred vlozenym.
        const SceneSection* section(std::string_view wanted) const
        {
            for (size_t i = sections.size(); i > 0; --i)
            {
                if (sections[i - 1].name == wanted)
                {
                    return &sections[i - 1];
                }
            }
            return nullptr;
        }
    };

}
