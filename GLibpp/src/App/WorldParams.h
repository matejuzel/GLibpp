#pragma once

#include <cstddef>
#include <cstdint>

// Meritko demo sveta - prepinac pro generovani vyrazne rozsahlejsiho sveta
// (stress test, zejmena CUDA backendu; DIB v Debugu s velkym svetem poleze).
//
//   1 = puvodni mala scena (default, beze zmeny chovani)
//   4 = rozsahly svet: 16x vetsi zem, delsi alej sloupu, nova scenerie
//
// Konstanty MUSI byt kompile-time: urcuji velikost poli handlu ve
// SceneRenderables (Scene je trivialne kopirovatelna, zadne alokace pri
// publish/Slerp) a registrace zdroju probiha jen pred resources.freeze().
#ifndef GLIB_WORLD_SCALE
#define GLIB_WORLD_SCALE 8
#endif

struct WorldParams {

    static constexpr uint32_t kScale = GLIB_WORLD_SCALE;
    static_assert(kScale >= 1 && kScale <= 8,
        "GLIB_WORLD_SCALE mimo rozumny rozsah (1..8) - pocet draw callu roste kvadraticky");

    // zem (staticky teren) se generuje JEDNOU pred spustenim render vlakna;
    // drive to byla animovana vlna prepocitavana kazdy frame na CPU.
    //
    // ROZLOHA a ROZLISENI jsou zamerne oddelene. Rozloha roste s meritkem sveta,
    // ale hustota mrizky je zastropovana: detail terenu nese textura, ne geometrie.
    // Zmereno pri scale 8 (vyplneny texturovany teren, CUDA, Debug):
    //   mrizka 121 (rozestup 4,0) -> 100 FPS, ale velke diry u kamery
    //   mrizka 241 (rozestup 2,0) ->  97 FPS, diry male            <- zvoleno
    //   mrizka 481 (rozestup 1,0) ->  67 FPS, diry minimalni
    // Diry jsou dusledek chybejiciho orezavani trojuhelniku (trojuhelnik s
    // vrcholem mimo frustum se cely zahodi), takze u kamery mizi cele bunky -
    // jemnejsi mrizka je jen zmensuje, neodstrani. Skutecna oprava = clipping.
    static constexpr float kTerrainExtent = 60.0f * float(kScale);
    static constexpr uint32_t kTerrainGrid = (kScale <= 2) ? (60u * kScale + 1u) : 241u;
    static constexpr float kTerrainSpacing = kTerrainExtent / float(kTerrainGrid - 1u);

    static constexpr float kTerrainAmplitude = 6.0f;
    static constexpr uint32_t kTerrainSeed = 20260829u;

    // kolik svetovych jednotek pripada na jedno zopakovani textury terenu
    static constexpr float kTerrainUvRepeat = 16.0f;

    // polovicni sirka rovneho pruhu vozovky. Auto nema s terenem kolizi
    // (bicycle model jede po rovine y=0), takze pod nim musi zustat rovina;
    // stejnou hodnotu pouziva rozeseti scenerie, aby vozovka zustala volna.
    static constexpr float kRoadHalf = 8.0f;

    // sirka nabehu z rovneho koridoru do plne vysky terenu - musi byt vyrazne
    // vetsi nez kTerrainSpacing, jinak z nabehu vznikne kolma stena
    static constexpr float kRoadFade = 40.0f;

    // alej sloupu podel vozovky - roste linearne s hloubkou sveta
    static constexpr size_t kColumnCount = size_t(10) * kScale;

    // nova scenerie rozsahleho sveta: pole rozesetych kouli a kvadru.
    // Roste s plochou, ale drzi se v nizkych stovkach - kazda instance je
    // draw call (~3 CUDA kernely) a launch overhead je hlavni limit
    static constexpr size_t kSceneryCount = (kScale > 1) ? size_t(6) * kScale * kScale : size_t(0);

    // far rovina kamery musi pokryt roh vetsi zeme (default kamery je 100)
    static constexpr float kCameraFarZ = 100.0f * float(kScale);
};
