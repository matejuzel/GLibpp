#pragma once

#include "BackendFeatures.h"
#include "DrawCommand.h"
#include "TargetHandle.h"
#include "Viewport.h"

#include <concepts>
#include <cstddef>
#include <type_traits>

namespace GLibpp::Render
{

    // Co Renderer predava stavbe snimku: kam se kresli a jak velky je obraz.
    // Targety i viewport uz draw list nastavene ma; hra je potrebuje, jen kdyz
    // mezitim kreslila jinam.
    // Handly plati pro snimek, pro ktery byly predany (po zmene velikosti
    // okna zustavaji stejne, meni se jen viewport).
    struct FrameInfo
    {
        TargetHandle framebuffer;  // barevny target okna
        TargetHandle depthbuffer;  // hloubkovy target stejneho rozmeru
        Viewport viewport;         // cely framebuffer: { 0, 0, sirka, vyska }
        uint32_t pointLights = 0; // kolik bodovych svetel smi byt v zaberu (RenderSettings::pointLights)
        BackendFeatures features;  // co z efektu je v tomto behu backendu opravdu videt (Engine-35)
    };

    // Hra z pohledu vykreslovani: typ, kterym se Renderer<Backend, Game>
    // parametrizuje. Renderer o obsahu sceny nic nevi - co se v kazdem
    // snimku nakresli, urcuje hra.
    //
    // Game musi mit:
    //
    //   Game::State
    //     Stav, ktery logika publikuje (Render::LogicSnapshot<State>): cely
    //     svet, nebo jen to, co je videt, kdyz ma hra oddelenou simulaci
    //     (Game::Simulation, Host::GameLogic).
    //     Kopirovatelny a s vychozim konstruktorem; vychozi stav se kresli,
    //     dokud od logiky zadny neprisel. Je bud pevny, nebo rostouci - o tom,
    //     ktery to je, rozhoduje std::is_trivially_copyable:
    //
    //   PEVNY stav (trivialne kopirovatelny) - pocet objektu se nemeni:
    //
    //     State Slerp(const State& a, const State& b, float t)
    //       Stav mezi starsim a a novejsim b, t v <0, 1>. Skryty friend typu
    //       State, vola se nekvalifikovane (konvence interpolace, viz Vec4.h).
    //       Jmenuje se Lerp, kdyz v nem nic neotaci sfericky; ma-li stav obe, plati Slerp.
    //
    //     size_t drawListCapacity() const   (nepovinne, Engine-38)
    //       Nejvetsi pocet commandu jednoho snimku, aspon 1. Vyplati se, kdyz
    //       zavisi na datech; bez ni plati RenderSettings::drawCommands. Typ
    //       navratu je presne size_t, aby se chybny vypocet v int nezmenil
    //       potichu v obri cislo. Vola se na render vlakne pri vytvareni kroku
    //       snimku (FramePipeline): pri startu a po vymene backendu, tedy az po
    //       setup hry - smi zaviset i na nastaveni, ktere hra dostala za behu.
    //
    //   ROSTOUCI stav (napr. se std::vector) - objekty za behu pribyvaji a
    //   mizi (backlog Engine-18). Vsechno zvetsovani pameti dela logika, kdyz
    //   stav publikuje; vykreslovani nealokuje ani neuvolnuje nic:
    //
    //     void SlerpInto(State& out, const State& a, const State& b, float t)
    //       Totez co Slerp, ale do hotoveho mista (nebo LerpInto). out UZ JE kopii b (interpolovana
    //       pole v nem mohou byt z drivejsiho volani se stejnym b), staci tedy
    //       prepsat vsechno, co se interpoluje. Nesmi menit velikost poli v
    //       out ani vytvaret docasny State - obojim by alokovala na render
    //       vlakne. a a b mohou mit ruzny pocet objektu a tentyz objekt muze
    //       lezet na jinem indexu: hra je musi parovat sama, typicky podle
    //       cisla objektu; objekt, ktery v a neni, zustane jako v b.
    //
    //     size_t drawListCapacity(const State& state) const   (nepovinne)
    //       Bez ni plati RenderSettings::drawCommands bez ohledu na stav.
    //       Nejvetsi pocet commandu snimku kresleneho ze stavu state (nebo
    //       slozeneho pres SlerpInto s b == state), aspon 1. Vola se na vlakne
    //       logiky pri kazdem publikovani a jednou pri vytvareni kroku snimku.
    //
    //   Kolik commandu mel nejvetsi snimek, vypise Renderer na konci behu.
    //   Command nad kapacitu je chyba hry: v Debug assert, v Release se
    //   zahodi a prvni takovy snimek se nahlasi (Core::Log). Kapacita 0 je
    //   tataz chyba: v Debug assert, v Release se zahodi vsechno a ohlasi se
    //   to jako preteceni.
    //
    //   void buildDrawList(DrawList& out, const State& state,
    //                      const FrameInfo& frame) const
    //     Prevede stav na seznam commandu jednoho snimku. Seznam dostane
    //     odkazem (DrawList nejde kopirovat) a prazdny; kresli se do okna
    //     (barva, hloubka i viewport uz nastavene jsou), hra zacina kamerou
    //     (setCamera) a smazanim (clear) - z minuleho snimku se neprenasi
    //     nic. Vola se na RENDER vlakne, jednou za snimek, soubezne s logikou
    //     na logickem vlakne: smi cist jen svuj parametr state a to, co se po
    //     startu render vlakna nemeni. Nema alokovat ani blokovat.
    //
    // Typ backendu hra nezna a nepotrebuje: draw list, command i FrameInfo
    // jsou na nem nezavisle (backlog Engine-1).
    //
    // Objekt hry predany Rendereru musi prezit Renderer a po startu render
    // vlakna se nesmi menit.
    template <typename Game>
    concept HasDrawListCapacity = requires(const Game& game)
    {
        game.drawListCapacity();
        { game.drawListCapacity() } -> std::same_as<size_t>;
    };

    template <typename Game>
    concept HasDrawListCapacityOfState = requires(const Game& game, const typename Game::State& state)
    {
        game.drawListCapacity(state);
        { game.drawListCapacity(state) } -> std::same_as<size_t>;
    };

    // Ma hra neco, co se jmenuje drawListCapacity? Pak to musi mit spravny tvar:
    // zapomenute const nebo jiny typ navratu nesmi tise znamenat "nema".
    template <typename Game>
    concept MentionsDrawListCapacity =
        requires { &Game::drawListCapacity; }
        || requires(Game& game) { game.drawListCapacity(); }
        || requires(Game& game, typename Game::State& state) { game.drawListCapacity(state); };

    template <typename State>
    concept HasSlerp = requires(const State& state, float t)
    {
        { Slerp(state, state, t) } -> std::convertible_to<State>;
    };

    template <typename State>
    concept HasLerp = requires(const State& state, float t)
    {
        { Lerp(state, state, t) } -> std::convertible_to<State>;
    };

    template <typename State>
    concept HasSlerpInto = requires(State& out, const State& state, float t)
    {
        { SlerpInto(out, state, state, t) } -> std::same_as<void>;
    };

    template <typename State>
    concept HasLerpInto = requires(State& out, const State& state, float t)
    {
        { LerpInto(out, state, state, t) } -> std::same_as<void>;
    };

    // Stav mezi a a b, jak ho sklada hra: Slerp, bez nej Lerp.
    template <typename State>
    State interpolateState(const State& a, const State& b, float t)
    {
        if constexpr (HasSlerp<State>)
        {
            return Slerp(a, b, t);
        }
        else
        {
            return Lerp(a, b, t);
        }
    }

    // Totez do hotoveho mista (rostouci stav): SlerpInto, bez nej LerpInto.
    template <typename State>
    void interpolateStateInto(State& out, const State& a, const State& b, float t)
    {
        if constexpr (HasSlerpInto<State>)
        {
            SlerpInto(out, a, b, t);
        }
        else
        {
            LerpInto(out, a, b, t);
        }
    }

    template <typename Game>
    concept FixedStateSource =
        std::is_trivially_copyable_v<typename Game::State>
        && (HasDrawListCapacity<Game> || !MentionsDrawListCapacity<Game>)
        && (HasSlerp<typename Game::State> || HasLerp<typename Game::State>);

    template <typename Game>
    concept GrowingStateSource =
        !std::is_trivially_copyable_v<typename Game::State>
        && (HasDrawListCapacityOfState<Game> || !MentionsDrawListCapacity<Game>)
        && (HasSlerpInto<typename Game::State> || HasLerpInto<typename Game::State>);

    template <typename Game>
    concept DrawListSource =
        std::default_initializable<typename Game::State>
        && std::copyable<typename Game::State>
        && (FixedStateSource<Game> || GrowingStateSource<Game>)
        && requires(const Game& game,
                    DrawList& out,
                    const typename Game::State& state,
                    const FrameInfo& frame)
        {
            { game.buildDrawList(out, state, frame) } -> std::same_as<void>;
        };

    // Kolik commandu smi mit snimek kresleny ze stavu state: rekne hra, jinak
    // defaultCapacity (RenderSettings::drawCommands).
    template <typename Game>
    size_t drawListCapacityOf(const Game& game, const typename Game::State& state, size_t defaultCapacity)
    {
        if constexpr (HasDrawListCapacityOfState<Game>)
        {
            return game.drawListCapacity(state);
        }
        else if constexpr (HasDrawListCapacity<Game>)
        {
            return game.drawListCapacity();
        }
        else
        {
            return defaultCapacity;
        }
    }

}
