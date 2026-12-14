#pragma once

#include <cstdint>

namespace GLibpp::Render {

    // Statistika trojuhelniku za snimky (diagnostika, RenderSettings::triangleStats).
    // Vraci ji zarizeni z frameStatsTake() (DeviceBase).
    //
    //  - trianglesSubmitted: trojuhelniky vsech kreslenych meshu (plnych
    //    i dratenych) krat pocet instanci - co se zarizeni dalo nakreslit.
    //    DIB nepocita trojuhelnik s indexem mimo mesh ani draw, ktery se
    //    vubec nespusti. CUDA odeslane pocita na hostiteli pred spustenim
    //    kernelu bez cteni indexu, takze takovy trojuhelnik nebo draw
    //    (prazdny mesh, neznamy shader, vycerpana arena instanci) zapocita
    //    do odeslanych - do vykreslenych nikdy.
    //  - trianglesDrawn: z nich ty, ktere neodpadly trivialnim testem
    //    frustumu, tj. nelezi cele za jednou rovinou zorneho jehlanu.
    //    Plny trojuhelnik, ktery jehlan protina a orizne se, se pocita
    //    jednou. Drateny model se neorezava - obrys se kresli jen u
    //    trojuhelniku cele uvnitr jehlanu, takze jen takovy se pocita.
    //    Odvracene strany se nezahazuji (engine nic neculli), takze se pocitaji;
    //    nepocita se, kolik pixelu trojuhelnik nakonec pokryje.
    struct FrameStats {
        uint64_t trianglesSubmitted = 0;
        uint64_t trianglesDrawn = 0;
    };

}
