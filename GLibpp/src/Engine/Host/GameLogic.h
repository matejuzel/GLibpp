#pragma once

#include "AssetLoader.h"
#include "InputState.h"
#include "ResourceManager.h"
#include "TextureStreaming.h"

#include <concepts>
#include <cstdint>

namespace GLibpp::Host {

    // Co hra dostane, nez se rozbehne vykreslovani: kam registrovat assety,
    // cim je nacist ze souboru a jak velke je okno. Plati jen behem Game::setup: po navratu z nej uz hra
    // do uloziste registrovat nesmi (prevezme ho vlakno vykreslovani a
    // zmrazi) a odkaz si nema schovavat.
    struct SetupContext {
        Assets::ResourceManager& resources;

        // klientska plocha okna pri startu, v pixelech
        uint32_t width;
        uint32_t height;

        // modely a textury ze souboru: cesta -> handle v resources
        Assets::AssetLoader& assets;
    };

    // Jeden pevny krok logiky z pohledu hry.
    // Predava se odkazem a nejde kopirovat: zadost o ukonceni zapsana do
    // kopie by se ztratila.
    class LogicStep {

        bool quit = false;

    public:

        // delka kroku v sekundach; je pro kazdy krok stejna (1 / frekvence logiky)
        const float dt;

        // stav vstupu zmrazeny pro tento krok: behem kroku se nemeni a hrany
        // (wasPressed, wasReleased) se vztahuji k predchozimu kroku
        const Input::InputState& input;

        // streamovane textury (backlog Streaming-12): load / release obsahu
        // mist, ktera hra zaregistrovala v setup (textureRegisterStreamed).
        // Nikdy neceka; kontrakt u Render::TextureStreaming.
        Render::TextureStreaming& textures;

        // Vytvari ho LogicPipeline pro kazdy krok (testy her ho stavi
        // rucne); input a textures musi krok prezit. Hra ho jen dostava.
        LogicStep(float dt, const Input::InputState& input, Render::TextureStreaming& textures) noexcept
            : dt(dt), input(input), textures(textures) {}

        LogicStep(const LogicStep&) = delete;
        LogicStep& operator=(const LogicStep&) = delete;

        // Hra chce skoncit. Tento krok se jeste dokonci a publikuje, dalsi uz
        // neprobehne.
        void requestQuit() noexcept { quit = true; }
        // Zazadala hra v tomto kroku o konec? Cte ho LogicPipeline po update;
        // hra ho muze pouzit, kdyz zadost vznika v nekolika mistech.
        bool quitRequested() const noexcept { return quit; }
    };

    // Hra z pohledu logiky: co musi typ hry mit, aby ho hostitel umel
    // krokovat. (Co musi mit pro vykreslovani, rika Render::DrawListSource;
    // hostitel chce oboji.)
    //
    //   Game::State
    //     Stav sveta. Hostitel drzi jeden, hra ho v kazdem kroku meni na
    //     miste a hostitel jeho kopii publikuje vykreslovani.
    //
    //   void setup(Host::SetupContext& context, State& initial)
    //     Jednou pred startem vykreslovani, na vlakne logiky: zaregistruje
    //     assety (context.assets ze souboru, context.resources
    //     vyrobene hrou) a pripravi pocatecni stav. Ten se
    //     publikuje jako prvni, s casem 0, jeste nez vykreslovani zacne
    //     cist - musi tedy uz nest platne handly.
    //
    //   void update(State& state, Host::LogicStep& step) const
    //     Jeden pevny krok: posune stav o step.dt podle step.input. Vola se
    //     na vlakne logiky, nikdy soubezne se setup ani sama se sebou.
    //     Je KONSTANTNI: vykreslovani bezi soubezne a cte tentyz objekt hry
    //     (buildDrawList), takze krok nesmi menit zadny jeho clen - vsechno,
    //     co se v case meni, patri do State. Prekladac to tak hlida sam.
    //
    // State se musi predavat odkazem a jako konkretni typ, tedy presne
    // (State&): typ, ktery by si ho vzal hodnotou nebo konstantnim odkazem,
    // by menil kopii nebo nic, a koncept ho odmitne. Odmitne i parametr
    // zapsany sablonou nebo pres auto& (ten by konstantni stav prijal take).
    template <typename Game>
    concept GameLogic =
        std::default_initializable<typename Game::State>
        && std::copyable<typename Game::State>
        && requires(Game& game, const Game& constGame, typename Game::State& state, SetupContext& context, LogicStep& step)
        {
            { game.setup(context, state) } -> std::same_as<void>;
            { constGame.update(state, step) } -> std::same_as<void>;
        }
        && !requires(Game& game, const typename Game::State& state, SetupContext& context)
        {
            game.setup(context, state);
        }
        && !requires(const Game& constGame, const typename Game::State& state, LogicStep& step)
        {
            constGame.update(state, step);
        };

}
