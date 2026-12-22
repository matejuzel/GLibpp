#pragma once

#include "DrawCommand.h"
#include "TargetHandle.h"
#include "Viewport.h"

#include <concepts>
#include <cstddef>
#include <type_traits>

namespace GLibpp::Render {

    // Co Renderer predava stavbe snimku: kam se kresli a jak velky je obraz.
    // Handly plati pro snimek, pro ktery byly predany (po zmene velikosti
    // okna zustavaji stejne, meni se jen viewport).
    struct FrameInfo {
        TargetHandle framebuffer;  // barevny target okna
        TargetHandle depthbuffer;  // hloubkovy target stejneho rozmeru
        Viewport viewport;         // cely framebuffer: { 0, 0, sirka, vyska }
    };

    // Hra z pohledu vykreslovani: typ, kterym se Renderer<Device, Game>
    // parametrizuje. Renderer o obsahu sceny nic nevi - co se v kazdem
    // snimku nakresli, urcuje hra.
    //
    // Game musi mit:
    //
    //   Game::State
    //     Stav sveta, ktery logika publikuje (Render::LogicSnapshot<State>).
    //     Trivialne kopirovatelny, priraditelny a s vychozim konstruktorem;
    //     vychozi stav se kresli, dokud od logiky zadny neprisel. Mezi dvema stavy se
    //     interpoluje nekvalifikovanym volanim Slerp(starsi, novejsi, t) s
    //     t v <0, 1> - skryty friend typu State (konvence interpolace enginu,
    //     viz Vec4.h).
    //
    //   size_t drawListCapacity() const
    //     Nejvetsi pocet commandu jednoho snimku, aspon 1. Typ navratu je
    //     presne size_t, aby se chybny vypocet v int nezmenil potichu v obri
    //     cislo. Vola se PRAVE JEDNOU, na render vlakne pri vytvareni kroku
    //     snimku (FramePipeline), tedy az po setup hry - smi proto zaviset i
    //     na nastaveni, ktere hra dostala za behu (demo: meritko sveta).
    //     Podle ni se jednou alokuje draw list i pracovni pole pro davky;
    //     za behu se kapacita nemeni.
    //     Command nad kapacitu je chyba hry: v Debug assert, v Release se
    //     zahodi a prvni takovy snimek se nahlasi (Core::Log). Kapacita 0 je
    //     tataz chyba: v Debug assert uz pri vzniku kroku snimku, v Release
    //     se zahodi vsechno a ohlasi se to jako preteceni.
    //
    //   void buildDrawList(DrawList& out, const State& state,
    //                      const FrameInfo& frame) const
    //     Prevede stav na seznam commandu jednoho snimku. Seznam dostane
    //     odkazem (DrawList nejde kopirovat) a prazdny; ma v nem nastavit
    //     vsechno, co snimek potrebuje (targety,
    //     viewport, view, projekci, clear) - z minuleho snimku se neprenasi
    //     nic. Vola se na RENDER vlakne, jednou za snimek, soubezne s logikou
    //     na logickem vlakne: smi cist jen svuj parametr state a to, co se po
    //     startu render vlakna nemeni. Nema alokovat ani blokovat.
    //
    // Typ zarizeni hra nezna a nepotrebuje: draw list, command i FrameInfo
    // jsou na nem nezavisle (backlog Engine-1).
    //
    // Objekt hry predany Rendereru musi prezit Renderer a po startu render
    // vlakna se nesmi menit.
    template <typename Game>
    concept DrawListSource =
        std::is_trivially_copyable_v<typename Game::State>
        && std::default_initializable<typename Game::State>
        && std::copyable<typename Game::State>
        && requires(const Game& game,
                    DrawList& out,
                    const typename Game::State& state,
                    const FrameInfo& frame,
                    float t)
        {
            { game.drawListCapacity() } -> std::same_as<size_t>;
            { game.buildDrawList(out, state, frame) } -> std::same_as<void>;
            { Slerp(state, state, t) } -> std::convertible_to<typename Game::State>;
        };

}
