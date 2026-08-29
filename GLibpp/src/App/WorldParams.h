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
#define GLIB_WORLD_SCALE 1
#endif

struct WorldParams {

    static constexpr uint32_t kScale = GLIB_WORLD_SCALE;
    static_assert(kScale >= 1 && kScale <= 8,
        "GLIB_WORLD_SCALE mimo rozumny rozsah (1..8) - pocet draw callu roste kvadraticky");

    // zem (vlna): mrizka kWaveSize x kWaveSize, mesh souradnice 0..size-1
    // s rozteci 1.0 -> plocha [-(size-1)/2, +(size-1)/2]^2 po vycentrovani.
    // POZOR: velikost musi sedet mezi CreateGridWave a per-frame UpdateGridWave
    // (meshUpdate odmita zmenu poctu vrcholu) - renderer ji cte ze SceneRenderables
    static constexpr uint32_t kWaveSize = 60u * kScale;
    static constexpr float kWaveHeight = 0.2f;
    static constexpr float kWaveSpeed = 0.05f;

    // alej sloupu podel vozovky - roste linearne s hloubkou sveta
    static constexpr size_t kColumnCount = size_t(10) * kScale;

    // nova scenerie rozsahleho sveta: pole rozesetych kouli a kvadru.
    // Roste s plochou, ale drzi se v nizkych stovkach - kazda instance je
    // draw call (~3 CUDA kernely) a launch overhead je hlavni limit
    static constexpr size_t kSceneryCount = (kScale > 1) ? size_t(6) * kScale * kScale : size_t(0);

    // far rovina kamery musi pokryt roh vetsi zeme (default kamery je 100)
    static constexpr float kCameraFarZ = 100.0f * float(kScale);
};
