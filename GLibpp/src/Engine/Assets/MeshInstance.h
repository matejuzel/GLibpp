#pragma once

#include "ResourceHandles.h"
#include "Mtx4.h"
#include "Color.h"

namespace GLibpp::Assets {

// instance = odkaz na mesh + odkaz na material + "zapeceny" lokalni transform + odstin
// world transform se predava per-draw, protoze ho pocita logika kazdy tick (fyzika auta)
// instance je "mesh + vzhled", ne "vyskyt ve svete" - jedna instance se smi kreslit vicekrat
// (napr. 4 kola = 1 instance kreslena 4x s ruznymi world maticemi)
// color (odstin) je udaj instance, ne materialu: instance tehoz meshe a materialu
// se slucuji do davky, i kdyz ma kazda jiny odstin (viz Material.h)
struct MeshInstance {
    MeshHandle mesh = MESH_HANDLE_INVALID;
    Mtx4 localTransform = Mtx4::Identity();
    Core::Color color = Core::Color::Grayscale(0.3f);
    MaterialHandle material = MATERIAL_HANDLE_INVALID;   // INVALID = vychozi material
};

}
