#pragma once

#include "ResourceHandles.h"
#include "Mtx4.h"
#include "Color.h"

#include <type_traits>

namespace GLibpp::Assets
{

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
struct MeshInstance
{
    // INVALID = nekresli se nic (tise)
    MeshHandle mesh = MESH_HANDLE_INVALID;

    // v prostoru objektu, pouzije se pred svetovou matici
    Mtx4 localTransform = Mtx4::Identity();

    // odstin; neni v materialu, at jdou ruzne odstiny jednou davkou
    Core::Color color = Core::Color::Grayscale(0.3f);

    // INVALID = vychozi material (plny Lambert)
    MaterialHandle material = MATERIAL_HANDLE_INVALID;

    // Kdy se kresli: vzdalenost d pocatku objektu (posunuti localTransform) od
    // kamery v jednotkach sveta, visibleFrom <= d < visibleTo; visibleTo 0 =
    // bez omezeni. Plati jen v zapecene sade (DrawList::drawStatic), stejne
    // jako Material::maxDistance; drawMesh kresli vzdy. Zaporna hodnota a NaN =
    // bez omezeni, visibleFrom >= visibleTo > 0 = nekresli se nikdy. Pohled
    // nesmi mit meritko, vzdalenost se meri v prostoru kamery.
    float visibleFrom = 0.0f;
    float visibleTo = 0.0f;

    // Kolikrat blizsi je tento rozsah ve stinech, vic nez 0 az 1: 0.5 = hrubsi
    // uroven vrha stin uz od poloviny vzdalenosti, od ktere je videt. Nasobi
    // se s ShadowSettings::casterDetail, plati ale i pro stiny bodovych svetel.
    // Material::maxDistance nemeni.
    // Vsechny urovne tehoz objektu ho maji mit stejny, jinak se ve stinu
    // prekryji nebo mezi nimi vznikne mezera. Jina hodnota = 1.
    float casterDetail = 1.0f;

    // O kolik sekund je pohyb textur teto instance napred (Material::motion a
    // secondNormalMotion; Funkce-72): stejne plameny s ruznou fazi nehori a
    // nevlni se spolecne. Cas sam dava DrawList::setAnimationTime. Instance s
    // ruznou fazi nejdou jednou davkou, proto ji dej jen tam, kde je to videt; u
    // materialu bez pohybu nedela nic a davky nedeli. Dily, ktere na sebe
    // navazuji (hladina), maji mit stejnou. Neplatne cislo = 0.
    float motionPhase = 0.0f;
};

static_assert(std::is_trivially_copyable_v<MeshInstance>, "instance smi byt ve stavu hry");

}
