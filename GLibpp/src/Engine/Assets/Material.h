#pragma once

#include "FragmentShaderId.h"
#include "ResourceHandles.h"
#include "TextureMotion.h"
#include "VertexProgram.h"

namespace GLibpp::Assets
{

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
struct Material
{
    FragmentShaderId shader = FragmentShaderId::Lambert;

    // Textura pro texturovane shadery; smi to byt i streamovane misto (kresli
    // se pak nejlepsi nahrana textura jeho retezu). TEXTURE_HANDLE_INVALID =
    // zadna: texturovany shader kresli odstinem instance.
    TextureHandle texture = TEXTURE_HANDLE_INVALID;

    // Drateny model: jen hrany trojuhelniku, hloubku ignoruje (ladici cary).
    bool wireframe = false;

    // Alfa test: pixel, kde ma textura alfu pod polovinou, se zahodi - ani
    // barva, ani hloubka (listi, trava, ploty). Bez textury nic nedela;
    // drateny model ho ignoruje. Cena jen pro kresleni s nim. Bez vyhlazovani
    // hran rozhoduje nejblizsi texel, s nim (RenderTargetDescriptor::samples)
    // alfa prolozena mezi texely, takze obrys je hladky a detail uzky jeden
    // texel vyjde tenci.
    bool alphaTest = false;

    // Pruhledne michani (Funkce-34): barva se smicha s obrazem podle alfy
    // shaderu (textura, u TexturedLitColored krat alfa barvy vrcholu), hloubka
    // se testuje "mensi nebo rovno" a nezapisuje. Kreslit po nepruhlednem;
    // zapecena sada takove polozky kresli az po ostatnich, v poradi registrace.
    // Prednost pred alphaTest. Drateny model ho ignoruje.
    // CUDA: kresleni se stejnou texturou jdou v jedne davce, takze kde se
    // prekryvaji, neni poradi michani mezi nimi zarucene; bez textury to plati
    // jen pro instance tehoz meshe kreslene za sebou.
    bool blend = false;

    // Dosah zobrazeni (jednotky sveta): polozka zapecene sady, jejiz obalka je
    // cela dal od kamery, se nekresli (trava, kere - Risen). 0 = bez omezeni.
    // Plati jen pro zapecenou sadu (DrawList::drawStatic), ne pro drawMesh.
    float maxDistance = 0.0f;

    // Pohyb textury v case (tekouci voda, ohen; Funkce-37), vychozi zadny.
    TextureMotion motion;

    // Kam se dostanou vrcholy: vychozi jen maticemi. Vlastni shader klienta se
    // sem da jako &Assets::kVertexProgram<MujShader> (VertexShader.h), jeho
    // parametry nastavuje DrawList::setVertexParams. Nesmi byt nullptr.
    const VertexProgram* vertexShader = &kVertexProgram<VertexTransform>;
};

}
