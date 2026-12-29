#pragma once

#include "ResourceHandles.h"
#include "Mtx4.h"
#include "Color.h"

#include <type_traits>

namespace GLibpp::Assets {

// Co se ma nakreslit: mesh + material + odstin + lokalni transformace.
// Obycejna hodnota, ktera patri hre (backlog Registr-3) - nikde se
// neregistruje, jde vytvorit, zmenit i zahodit kdykoli, i za behu. Co se
// nemeni, drzi hra ve svych clenech (nastavi v setup); co se meni, patri do
// jejiho stavu. DrawList::drawMesh si ji zkopiruje.
// Neni to "vyskyt ve svete": svetovou matici dostane az drawMesh, takze jedna
// instance se smi kreslit vickrat (napr. ctyri kola).
// Uroven detailu (LOD, Funkce-36): tyz objekt vickrat na stejnem miste, kazda
// instance s jinym meshem a navazujicim rozsahem visibleFrom..visibleTo -
// nakresli se vzdy prave jedna. Rozsah bez dalsi urovne = dosah zobrazeni.
// Mesh a material musi byt z ResourceManageru; overi je az prehrani draw listu
// (Render::submitDrawList).
struct MeshInstance {
    MeshHandle mesh = MESH_HANDLE_INVALID;               // INVALID = nekresli se nic (tise)
    Mtx4 localTransform = Mtx4::Identity();              // v prostoru objektu, pouzije se pred svetovou matici
    Core::Color color = Core::Color::Grayscale(0.3f);    // odstin; neni v materialu, at jdou ruzne odstiny jednou davkou
    MaterialHandle material = MATERIAL_HANDLE_INVALID;   // INVALID = vychozi material (plny Lambert)

    // Kdy se kresli: vzdalenost d pocatku objektu (posunuti localTransform) od
    // kamery v jednotkach sveta, visibleFrom <= d < visibleTo; visibleTo 0 =
    // bez omezeni. Plati jen v zapecene sade (DrawList::drawStatic), stejne
    // jako Material::maxDistance; drawMesh kresli vzdy. Zaporna hodnota a NaN =
    // bez omezeni, visibleFrom >= visibleTo > 0 = nekresli se nikdy. Pohled
    // nesmi mit meritko, vzdalenost se meri v prostoru kamery.
    float visibleFrom = 0.0f;
    float visibleTo = 0.0f;
};

static_assert(std::is_trivially_copyable_v<MeshInstance>, "instance smi byt ve stavu hry");

}
