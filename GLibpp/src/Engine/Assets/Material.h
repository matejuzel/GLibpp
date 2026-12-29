#pragma once

#include "FragmentShaderId.h"
#include "ResourceHandles.h"
#include "VertexProgram.h"

namespace GLibpp::Assets {

// Material = jak se povrch kresli: shadery, textura a priznaky. Data, ne
// kod - registruje se v ResourceManageru (materialRegister), instance na nej
// ukazuje handlem a vic instanci tentyz material sdili.
//
// Odstin (barva) v materialu ZAMERNE neni, je udajem instance: material je
// soucasti klice davky (DrawListSubmit.h) a objekty scenerie maji kazdy svuj
// odstin - s barvou v materialu by se neslouclo nic.
//
// Vychozi hodnoty = vychozi material: plny povrch osvetleny Lambertem, bez
// textury. Dostane ho instance, ktera zadny material neuvede.
struct Material {
    FragmentShaderId shader = FragmentShaderId::Lambert;

    // Textura pro texturovane shadery; smi to byt i streamovane misto (kresli
    // se pak nejlepsi nahrana textura jeho retezu). TEXTURE_HANDLE_INVALID =
    // zadna: texturovany shader kresli odstinem instance.
    TextureHandle texture = TEXTURE_HANDLE_INVALID;

    // Drateny model: jen hrany trojuhelniku, hloubku ignoruje (ladici cary).
    bool wireframe = false;

    // Kam se dostanou vrcholy: vychozi jen maticemi. Vlastni shader klienta se
    // sem da jako &Assets::kVertexProgram<MujShader> (VertexShader.h), jeho
    // parametry nastavuje DrawList::setVertexParams. Nesmi byt nullptr.
    const VertexProgram* vertexShader = &kVertexProgram<VertexTransform>;
};

}
