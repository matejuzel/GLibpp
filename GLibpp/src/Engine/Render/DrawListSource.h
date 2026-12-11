#pragma once

#include "DrawCommand.h"
#include "Viewport.h"

#include <concepts>
#include <cstddef>
#include <type_traits>

namespace GLibpp::Render {

    // Co Renderer predava stavbe snimku: kam se kresli a jak velky je obraz.
    // Handly plati pro snimek, pro ktery byly predany (po zmene velikosti
    // okna zustavaji stejne, meni se jen viewport).
    template <typename Device>
    struct FrameInfo {
        typename Device::TargetHandle framebuffer;  // barevny target okna
        typename Device::TargetHandle depthbuffer;  // hloubkovy target stejneho rozmeru
        Viewport viewport;                          // cely framebuffer: { 0, 0, sirka, vyska }
    };

    // Hra z pohledu vykreslovani: typ, kterym se Renderer<Device, Game>
    // parametrizuje. Renderer o obsahu sceny nic nevi - co se v kazdem
    // snimku nakresli, urcuje hra.
    //
    // Game musi mit:
    //
    //   Game::State
    //     Stav sveta, ktery logika publikuje (Core::LogicSnapshot<State>).
    //     Trivialne kopirovatelny, priraditelny a s vychozim konstruktorem;
    //     vychozi stav se kresli, dokud od logiky zadny neprisel. Mezi dvema stavy se
    //     interpoluje nekvalifikovanym volanim Slerp(starsi, novejsi, t) s
    //     t v <0, 1> - skryty friend typu State (konvence interpolace enginu,
    //     viz Vec4.h).
    //
    //   Game::kDrawListCapacity
    //     Nejvetsi pocet commandu jednoho snimku (konstanta pri prekladu,
    //     aspon 1).
    //     Renderer podle ni dimenzuje draw list i pracovni pole pro davky.
    //     Command nad kapacitu je chyba hry: v Debug assert, v Release se
    //     zahodi a prvni takovy snimek se nahlasi (Core::Log).
    //
    //   void buildDrawList(DrawList<Device, kDrawListCapacity>& out,
    //                      const State& state, const FrameInfo<Device>& frame) const
    //     Prevede stav na seznam commandu jednoho snimku. Seznam dostane
    //     odkazem (DrawList nejde kopirovat) a prazdny; ma v nem nastavit
    //     vsechno, co snimek potrebuje (targety,
    //     viewport, view, projekci, clear) - z minuleho snimku se neprenasi
    //     nic. Vola se na RENDER vlakne, jednou za snimek, soubezne s logikou
    //     na hlavnim vlakne: smi cist jen svuj parametr state a to, co se po
    //     startu render vlakna nemeni. Nema alokovat ani blokovat.
    //
    // Objekt hry predany Rendereru musi prezit Renderer a po startu render
    // vlakna se nesmi menit.
    template <typename Game, typename Device>
    concept DrawListSource =
        std::is_trivially_copyable_v<typename Game::State>
        && std::default_initializable<typename Game::State>
        && std::copyable<typename Game::State>
        && (Game::kDrawListCapacity > 0)
        && requires(const Game& game,
                    DrawList<Device, Game::kDrawListCapacity>& out,
                    const typename Game::State& state,
                    const FrameInfo<Device>& frame,
                    float t)
        {
            { game.buildDrawList(out, state, frame) } -> std::same_as<void>;
            { Slerp(state, state, t) } -> std::convertible_to<typename Game::State>;
        };

}
