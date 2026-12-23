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
// Mesh a material musi byt z ResourceManageru; overi je az prehrani draw listu
// (Render::submitDrawList).
struct MeshInstance {
    MeshHandle mesh = MESH_HANDLE_INVALID;               // INVALID = nekresli se nic (tise)
    Mtx4 localTransform = Mtx4::Identity();              // v prostoru objektu, pouzije se pred svetovou matici
    Core::Color color = Core::Color::Grayscale(0.3f);    // odstin; neni v materialu, at jdou ruzne odstiny jednou davkou
    MaterialHandle material = MATERIAL_HANDLE_INVALID;   // INVALID = vychozi material (plny Lambert)
};

static_assert(std::is_trivially_copyable_v<MeshInstance>, "instance smi byt ve stavu hry");

}
