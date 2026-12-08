#pragma once

#include <cstddef>
#include <cstdint>

// Měřítko demo světa - řídí, jak rozsáhlý svět se vygeneruje (stress test,
// zejména CUDA backendu; DIB v Debugu s velkým světem poleze).
//
//   1 = původní malá scéna
//   8 = rozsáhlý svět: 64x větší zem, dlouhá alej sloupů, pole scenérie
//
// Hodnota je RUNTIME (z configu, viz AppConfig `[world] scale`). Compile-time
// zůstává jen `kScaleMax`, protože ten dimenzuje pole handlů ve
// `SceneRenderables` - `Scene` musí zůstat trivially copyable a bez alokací
// při publish/Slerp. Pole jsou proto nadimenzovaná na nejhorší případ a
// skutečný počet nese runtime `columnCount` / `sceneryCount`.
//
// Cena té kapacity: 80 + 384 handlů = ~3,7 kB na kopii Scene (~11 kB přes
// triple buffer). Proti tomu, co Scene váží jinak, zanedbatelné - a odpadá
// nutnost rekompilace pro změnu velikosti světa.
//
// GLIB_WORLD_SCALE zůstává jako DEFAULT, kterým se předvyplní nově vytvořený
// config - AppConfig::worldScale ho přebírá přes kScaleDefault (a lze ho posunout
// přes -D bez editace zdrojáku). Default je 1: čerstvý klon se má rozběhnout
// svižně i na DIB backendu; zátěžové měřítko si každý nastaví ve svém configu.
#ifndef GLIB_WORLD_SCALE
#define GLIB_WORLD_SCALE 1
#endif

struct WorldParams {

    // ---- compile-time: strop měřítka a z něj plynoucí kapacity polí ----

    static constexpr uint32_t kScaleMax = 8;
    static constexpr uint32_t kScaleDefault = GLIB_WORLD_SCALE;

    static_assert(kScaleDefault >= 1 && kScaleDefault <= kScaleMax,
        "GLIB_WORLD_SCALE mimo rozsah 1..kScaleMax");

    // kapacity polí ve SceneRenderables - MUSÍ pokrýt kScaleMax
    static constexpr size_t kColumnCapacity = size_t(10) * kScaleMax;                 // 80
    static constexpr size_t kSceneryCapacity = size_t(6) * kScaleMax * kScaleMax;     // 384

    // ---- runtime: hodnoty odvozené od měřítka ----

    uint32_t scale = kScaleDefault;

    // zem (statický terén) se generuje JEDNOU před spuštěním render vlákna;
    // dříve to byla animovaná vlna přepočítávaná každý frame na CPU.
    //
    // ROZLOHA a ROZLIŠENÍ jsou záměrně oddělené. Rozloha roste s měřítkem světa,
    // ale hustota mřížky je zastropovaná: detail terénu nese textura, ne geometrie.
    // Změřeno při scale 8 (vyplněný texturovaný terén, CUDA, Debug):
    //   mřížka 121 (rozestup 4,0) -> 100 FPS, ale velké díry u kamery
    //   mřížka 241 (rozestup 2,0) ->  97 FPS, díry malé            <- zvoleno
    //   mřížka 481 (rozestup 1,0) ->  67 FPS, díry minimální
    // Díry byly důsledkem chybějícího orezávání trojúhelníků; to už engine má
    // (ClipTriangle.h), takže volba mřížky je dnes čistě výkonová.
    float terrainExtent = 0.0f;
    uint32_t terrainGrid = 0;
    float terrainSpacing = 0.0f;

    float terrainAmplitude = 6.0f;
    uint32_t terrainSeed = 20260829u;

    // kolik světových jednotek připadá na jedno zopakování textury terénu
    float terrainUvRepeat = 16.0f;

    // poloviční šířka rovného pruhu vozovky. Auto nemá s terénem kolizi
    // (bicycle model jede po rovině y=0), takže pod ním musí zůstat rovina;
    // stejnou hodnotu používá rozesetí scenérie, aby vozovka zůstala volná.
    float roadHalf = 8.0f;

    // šířka náběhu z rovného koridoru do plné výšky terénu - musí být výrazně
    // větší než terrainSpacing, jinak z náběhu vznikne kolmá stěna
    float roadFade = 40.0f;

    // alej sloupů podél vozovky - roste linearně s hloubkou světa
    size_t columnCount = 0;

    // scenérie rozsáhlého světa: pole rozesetých kouli a kvádrů. Roste s plochou,
    // ale drží se v nízkých stovkách - každá instance je draw call.
    size_t sceneryCount = 0;

    // far rovina kamery musí pokrýt roh větší země (default kamery je 100)
    float cameraFarZ = 100.0f;

    // Jediné místo, kde žijí formule závislé na měřítku. `scale` se ořezává do
    // 1..kScaleMax, aby přepis polí nikdy nepřetekl kapacitu (AppConfig sice
    // clampuje taky, ale invariant má držet i při programovém volání).
    static WorldParams ForScale(uint32_t scale) noexcept
    {
        if (scale < 1u) scale = 1u;
        if (scale > kScaleMax) scale = kScaleMax;

        WorldParams w;
        w.scale = scale;

        w.terrainExtent = 60.0f * float(scale);
        w.terrainGrid = (scale <= 2) ? (60u * scale + 1u) : 241u;
        w.terrainSpacing = w.terrainExtent / float(w.terrainGrid - 1u);

        w.columnCount = size_t(10) * scale;
        w.sceneryCount = (scale > 1) ? size_t(6) * scale * scale : size_t(0);

        w.cameraFarZ = 100.0f * float(scale);

        return w;
    }
};

// kapacity musí pokrýt to, co ForScale(kScaleMax) skutečně vygeneruje
static_assert(WorldParams::kColumnCapacity >= size_t(10) * WorldParams::kScaleMax);
static_assert(WorldParams::kSceneryCapacity >= size_t(6) * WorldParams::kScaleMax * WorldParams::kScaleMax);
