#pragma once

#include "FragmentShaderId.h"
#include "ResourceHandles.h"
#include "TextureMotion.h"
#include "VertexProgram.h"

#include <algorithm>
#include <cmath>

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

    // Alfa test: pixel, kde ma textura alfu pod alphaThreshold, se zahodi - ani
    // barva, ani hloubka (listi, trava, ploty). Bez textury nic nedela;
    // drateny model ho ignoruje. Cena jen pro kresleni s nim. Bez vyhlazovani
    // hran rozhoduje nejblizsi texel, s nim (RenderTargetDescriptor::samples)
    // alfa prolozena mezi texely, takze obrys je hladky a detail uzky jeden
    // texel vyjde tenci.
    bool alphaTest = false;

    // Od jake alfy (0 az 1) pixel pri alphaTest zustane. Nizsi = listi a ploty
    // jsou plnejsi a v dalce tolik neridnou, ale muze byt videt lem z pruhledne
    // casti textury; vyssi = tenci tvary bez lemu. 0 zahodi jen uplne
    // pruhledne, 1 necha jen uplne nepruhledne. Plati i pro stin, ten ma prah
    // umerne nizsi (alfu cte zprumerovanou). S vyhlazovanim hran je prah asi o
    // setinu prisnejsi a nad 0.99 se uz nemeni. Kazdy backend.
    float alphaThreshold = 0.5f;

    // Pruhledne michani (Funkce-34): barva se smicha s obrazem podle alfy
    // shaderu (textura, u TexturedLitColored krat alfa barvy vrcholu), hloubka
    // se testuje "mensi nebo rovno" a nezapisuje. Kreslit po nepruhlednem;
    // zapecena sada takove polozky kresli az po ostatnich, v poradi registrace.
    // Prednost pred alphaTest. Drateny model ho ignoruje.
    // CUDA: kresleni se stejnou texturou jdou v jedne davce, takze kde se
    // prekryvaji, neni poradi michani mezi nimi zarucene; bez textury to plati
    // jen pro instance tehoz meshe kreslene za sebou.
    bool blend = false;

    // Nekreslit rub, tj. stranu, ze ktere jdou vrcholy po smeru hodin (orientace
    // viz Geometry::MeshData; Funkce-51). Pro uzavrena telesa, kde rub neni
    // videt: usetri jeho pixely. Listi, trava, latka a ploty z jedne plochy ho
    // musi mit vypnuty, jinak z druhe strany zmizi. Zrcadlici transformace
    // instance strany prohodi. Projekce nesmi zrcadlit (DIB pozna
    // rub podle kamery v pocatku, u rovnobezne projekce podle smeru pohledu). Do mapy stinu se kresli obe strany vzdy, takze
    // jednostranna stena vrha stin z obou stran; drateny model ho ignoruje.
    // CUDA zatim kresli obe strany.
    bool cullBack = false;

    // Kolik svetla povrch zastavi, kdyz vrha stin (Funkce-50): 1 = vsechno,
    // 0.6 = 40 % projde (listi, latka), 0 = stin nevrha. Vic takovych povrchu
    // za sebou stini vetsinou vic (nahodne prekryti, urceno pro listi a travu);
    // rovna plocha slozena z vic obdelniku muze mit na jejich hranach ve stinu
    // slabou caru. Mimo 0..1 plati krajni hodnota, NaN = stin nevrha.
    // Do mapy stinu se kresli jen cast texelu z kazdych 3 x 3, takze se hodnota
    // zaokrouhli na devitiny. Plati pro zapecenou sadu v castShadows a
    // addPointLight; pruhledne michani stin nevrha nikdy.
    float shadowOpacity = 1.0f;

    // Normalova mapa (Funkce-54): nerovnosti, ktere nejsou v geometrii, jen ve
    // svetle. R = doprava, G = nahoru v obrazku, B = z povrchu, 128 = nula;
    // zmensene urovne jsou prumer, delku dorovna shader. Bere tatez UV jako
    // textura, i s posunem (motion), a smi to byt i streamovane misto (jeho
    // nahradni textura pak musi byt take normalova mapa). Z mapy vysek ji udela
    // normalMapFromHeight. INVALID = zadna, zbudou jen podminky.
    // Plati pro shadery se svetlem (usesNormalMap). S ni pouziji
    // vsechny normaly vrcholu, kdyz je mesh ma, jinak
    // by na oblem tvaru zustaly videt hrany. Stin pocita dal s normalou
    // povrchu. DIB a CUDA mapu nekresli; vypina ji i DrawList::setNormalMaps.
    TextureHandle normalMap = TEXTURE_HANDLE_INVALID;

    // Kolikrat jsou nerovnosti strmejsi nez v mape; 0 = bez mapy, zaporna
    // prohodi dul a kopec. Musi byt konecna.
    float normalStrength = 1.0f;

    // Hloubka povrchu v obraze (parallax, Funkce-56): spary a prohlubne se pri
    // pohledu ze strany zakryvaji, geometrie pritom zustane rovna - rovny je i
    // obrys. Vysku bere z alfy normalMap (1 = na povrchu, 0 = nejhloubeji), tohle je
    // rozdil mezi nimi jako cast sirky textury, tedy jako depth v
    // normalMapFromHeight: 0.02 na texture siroke 2 m jsou 4 cm. Vic nez 1
    // plati za 1. 0 = vypnuto, nic nestoji; jinak 8 az 24 cteni mapy na pixel.
    // Zblizka; kde by hloubka zabrala mene nez pixel, sama zmizi, a pri
    // pohledu skoro podel plochy (nad 75 stupnu) se zplosti. Rub je rovny.
    // Zaporna normalStrength vysku neotoci.
    // Posune se barva, normaly i odlesk. Stiny, hloubka obrazu a kolize
    // zustanou na povrchu. Plati s normalMap a shaderem se svetlem
    // (usesNormalMap), ne s alphaTest a distortion. Kresli ji jen Direct3D 12
    // (BackendFeatures::parallax); meni ji DrawList::setParallax.
    // Nezaporne konecne cislo.
    float parallaxDepth = 0.0f;

    // Skutecne posunuti povrchu (Funkce-57): karta trojuhelniky blizko kamery
    // rozdeli a vrcholy posune podle mapy vysek, takze se zmeni i obrys a stin.
    // displacement = rozdil mezi nejnizsim a nejvyssim mistem v jednotkach meshe;
    // vyska 0.5 necha povrch, kde je, 1 ho zvedne o pulku rozdilu. 0 = vypnuto.
    //
    // Kam a jak moc se vrchol posouva, nese mesh: MeshData::custom ma presne tri
    // cisla, smer v souradnicich meshe krat sila 0 az 1. Vysku bere z alfy displacementMap podle mista,
    // ne podle UV: mapa se promita ze tri stran a opakuje po displacementTile jednotkach
    // meshe. Povrchy, ktere na sebe navazuji nebo lezi na sobe, drzi pohromade
    // tehdy, kdyz maji na spolecnych mistech na bit stejnou polohu i custom a
    // shodne vsechny tri vlastnosti; lezici na sobe navic stejne poradi rohu kazdeho
    // trojuhelniku. Hrana, ktera ma na obou koncich nulu, se nedeli a navazuje i na obycejny povrch
    // (kdyz material nema measured).
    //
    // Kolize, statistika trojuhelniku a obalka meshe o posunu nevedi. Plati jen
    // s VertexTransform a s vertex shaderem, ktery to dovoli (kDisplaceable ve VertexShader.h). Kresli ho jen Direct3D 12 (BackendFeatures::displacement),
    // jinde a bez custom zustane povrch puvodni; silu, dosah a jemnost meni DrawList::setDisplacement.
    // Mapa nesmi byt dynamicka. Cisla konecna, displacement nezaporny, displacementTile
    // aspon kSmallestDisplacementTile.
    float displacement = 0.0f;
    TextureHandle displacementMap = TEXTURE_HANDLE_INVALID;
    float displacementTile = 1.0f;

    // Namereny povrch (Funkce-106): mapa, ktera lezi jednou, shora pres obdelnik v
    // osach X a Z meshe, a posouva ho jen podel osy Y. heightRange = rozdil mezi nejnizsim a
    // nejvyssim mistem v jednotkach meshe, vyska je v alfe a 0.5 necha povrch, kde je.
    // Cervena, zelena a modra nesou vyslednou normalu v osach meshe (128 = 0); seda 128, 128,
    // 128 necha puvodni. Stred krajniho bodu mapy je o pul bodu uvnitr obdelniku, za nim
    // plati krajni hodnota.
    //
    // Dosah a jemnost jsou spolecne s displacement (DrawList::setDisplacement), nasobek
    // scale ne: plati jen pro displacement. Kdyz jsou obe, polozi se displacement na namereny
    // povrch. Mesh musi mit custom o trech cislech (smi byt nulova) a mapa nesmi byt dynamicka.
    // Kusy, ktere sdili vrcholy hrany, na sebe navazuji, kdyz se jim krajni body map shoduji;
    // v dalce, kde se cte zmensena mapa, jen priblizne. Na povrch bez teto mapy kus nenavazuje:
    // posouva se kazdy jeho vrchol. Normala plati pro model bez nerovnomerneho meritka a seda
    // nema v mape sousedit s normalami (mezi nimi by byl ostry prechod). Dokud streamovana
    // mapa neni nactena, cte se jeji nahradni: ma to byt tataz mapa, jen zmensena. Jen Direct3D 12.
    // Vypnuto = samy vychozi hodnoty; jinak platna mapa a kladny rozsah, sirka i hloubka.
    struct MeasuredSurface
    {
        TextureHandle map = TEXTURE_HANDLE_INVALID;
        float heightRange = 0.0f;
        float x = 0.0f;
        float z = 0.0f;
        float width = 0.0f;
        float depth = 0.0f;

        bool operator==(const MeasuredSurface&) const = default;
    };
    MeasuredSurface measured;
    static constexpr float kSmallestDisplacementTile = 0.001f;
    static constexpr float kLargestDisplacementScale = 4.0f;   // nejvetsi nasobek od hry (Render::Displacement)

    // Odlesk svetla (Funkce-55): jakou cast svetla povrch odrazi smerem ke
    // kamere pri kolmem pohledu. 0 = matny, voda 0.02, mokry kamen a lak 0.05;
    // pod ostrym uhlem se odrazi vic samo (Fresnel), u kazde hodnoty nad 0. Ma barvu
    // svetla, ne povrchu, a ve stinu neni. Mimo 0..1 plati krajni hodnota, musi
    // byt konecny. Plati pro shadery se svetlem (usesNormalMap); s odleskem berou
    // normaly vrcholu, kdyz je mesh ma. Na pruhlednem povrchu (blend) ho
    // alfa zeslabi s povrchem. Zrcadli jen svetla, ne okoli. DIB a CUDA ho
    // nekresli; vypina ho i DrawList::setSpecular.
    float specular = 0.0f;

    // Jak je odlesk maly a ostry: 10 = siroky na drsnem povrchu, 50 = hladke
    // drevo, 300 = voda. Plati 1..1000, musi byt konecna. Nerovnosti z normalove
    // mapy, ktere jsou uz mensi nez pixel, ho samy rozsiri.
    float shininess = 32.0f;

    // Mekky okraj pruhledneho povrchu (Funkce-61): kde je za nim jiny povrch
    // bliz nez tolik jednotek sveta, plynule mizi. Kour a mlha pak nemaji u zeme
    // a sten ostry rez. Vzdalenost se meri ve smeru pohledu; s vic vzorky na pixel
    // rozhoduje prvni. 0 = vypnuto, nic nestoji. Bez blend, bez hloubky, bez
    // perspektivni projekce a na dratenem modelu se neuplatni a povrch se nakresli
    // cely. Nezaporna a konecna. DIB a CUDA ho nekresli.
    float softDistance = 0.0f;

    // Druha vrstva teze normalove mapy (Funkce-71): mapa se precte jeste jednou,
    // secondNormalScale-krat hustsi a s vlastnim pohybem, a oba sklony se sectou. Dve vrstvy
    // s ruznou rychlosti se prelevaji - vlny na vode, horky vzduch - misto aby jel jeden
    // pevny vzor. Meritko neceleho pomeru (1.7) oddali opakovani. 0 = jen
    // jedna vrstva, nic nestoji; jinak jedno cteni textury navic. Konecne
    // nezaporne cislo. secondNormalMotion je v opakovanich teto vrstvy za
    // sekundu, na motion nezavisi. normalStrength plati pro obe; plocha mapa nemeni nic.
    // Plati vsude, kde normalMap (svetlo, odlesk i distortion).
    float secondNormalScale = 0.0f;
    TextureMotion secondNormalMotion;

    // Zkresleni obrazu za povrchem (Funkce-70): vlneni vzduchu nad ohnem, sklo,
    // voda. Misto sve barvy ukaze povrch to, co uz je za nim nakreslene, posunute
    // tam, kam se odklani normalova mapa: normala sklonena o x (sinus uhlu) posune
    // obraz o distortion * x jednotek sveta, mereno ve vzdalenosti povrchu. Pohyb
    // mapy (motion) obraz rozvlni. Alfa povrchu (textura, barva vrcholu i odstin
    // instance, nearFade a softDistance) posun zmensuje, u nuly prejde
    // povrch plynule do okoli, vlastni barva videt neni. 0 = vypnuto.
    // Plati s blend, normalMap a shaderem se svetlem (usesNormalMap); bez blend
    // se nic nemeni, bez mapy a se shaderem bez svetla se povrch nekresli. DrawList::setNormalMaps ho
    // nevypina. Co je pred povrchem, se do nej neposune, je-li navazana hloubka.
    // Cena: kopie obrazu na karte, spolecna vsem zkreslujicim povrchum kreslenym
    // hned po sobe - proto je kresli najednou, az po ostatnim. Povrchy z jedne
    // kopie se navzajem nevidi. Nezaporne cislo. Drateneho modelu se netyka, DIB
    // a CUDA povrch nekresli.
    float distortion = 0.0f;

    // Ztraceni tesne u kamery (Funkce-69): listi, trava nebo cokoli jineho, co by
    // jinak zakrylo cely obraz. Ve vzdalenosti nearFadeStart od kamery zacne
    // povrch mizet a v nearFadeEnd uz neni zadny; mezi tim rovnomerne. Vzdalenost
    // je v jednotkach sveta a pocita se pro kazdy pixel zvlast, takze se ztrati jen
    // blizka cast objektu a otoceni kamery nic nezmeni. nearFadeStart 0 =
    // vypnuto, nic nestoji.
    // Nepruhlednemu povrchu ubyvaji jednotlive pixely (s vyhlazovanim hran jejich
    // vzorky), takze se nemusi radit a kde chybi, je videt vsechno za nim;
    // pruhlednemu (blend) slabne alfa. Stin vrha povrch dal cely. Dratenemu modelu
    // se nic nestane. nearFadeEnd dej aspon tam, kam sahaji rohy blizke roviny
    // (Geometry::nearPlaneFor), jinak je videt rez. Obe konecne, 0 <= nearFadeEnd <
    // nearFadeStart. DIB a CUDA kresli povrch cely.
    float nearFadeStart = 0.0f;
    float nearFadeEnd = 0.0f;

    // Dosah zobrazeni (jednotky sveta): polozka zapecene sady, jejiz obalka je
    // cela dal od kamery, se nekresli (trava, kere - Risen). 0 = bez omezeni.
    // Plati jen pro zapecenou sadu (DrawList::drawStatic), ne pro drawMesh.
    float maxDistance = 0.0f;

    // Pohyb textury v case (tekouci voda, ohen; Funkce-37), vychozi zadny.
    TextureMotion motion;

    // alphaThreshold jako uroven alfy textury, 1 az 255: zustane alfa >= uroven
    uint32_t alphaTestLevel() const noexcept
    {
        const float level = std::clamp(alphaThreshold * 256.0f, 1.0f, 255.0f);
        return static_cast<uint32_t>(level);
    }

    // Faze pohybu instance (MeshInstance::motionPhase), jak se opravdu
    // pouzije: 0, kdyz se textury nehybou nebo cislo neni konecne.
    float usedPhase(float phase) const noexcept
    {
        const bool textureMoves = motion.moves() || (secondNormalScale > 0.0f && secondNormalMotion.moves());
        return textureMoves && std::isfinite(phase) ? phase : 0.0f;
    }

    // Kam se dostanou vrcholy: vychozi jen maticemi. Vlastni shader klienta se
    // sem da jako &Assets::kVertexProgram<MujShader> (VertexShader.h), jeho
    // parametry nastavuje DrawList::setVertexParams. Nesmi byt nullptr.
    const VertexProgram* vertexShader = &kVertexProgram<VertexTransform>;
};

}
