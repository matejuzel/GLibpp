#pragma once

#include "GameConsole.h"
#include "GameLogic.h"
#include "InputState.h"
#include "Log.h"
#include "DrawListSource.h"
#include "LogicSnapshot.h"
#include "Telemetry.h"

#include <cassert>
#include <memory>
#include <new>
#include <stdexcept>
#include <utility>

namespace GLibpp::Host
{

    // Logika jako kroky: drzi stav sveta, v kazdem kroku ho necha hru posunout
    // a jeho kopii - nebo obraz simulace (Game::publishState) - s casem kroku
    // publikuje vykreslovani.
    //
    // Nema vlastni hodiny a na nic neceka: delku kroku i jeho cas dostava
    // parametrem. Kolik kroku ma probehnout a kdy, urcuje ten, kdo ji vola
    // (smycka pevneho kroku v Host::run). Proto jde volat i z testu.
    //
    // Vlakna: vsechny metody se volaji z vlakna logiky. Hra, vstup, logicka
    // strana streamovanych textur i buffer stavu musi LogicPipeline prezit.
    // U rostouciho stavu musi hra umet i cast pro vykreslovani (kapacitu draw
    // listu podle stavu) - pripravuje se pri publikovani.
    template <typename Game>
        requires GameLogic<Game> && (!Render::isGrowingState<typename Game::State> || Render::GrowingStateSource<Game>)
    class LogicPipeline
    {

    public:

        using State = typename Game::State;
        using Snapshot = Render::LogicSnapshot<State>;
        using SnapshotBuffer = Render::LogicSnapshotBuffer<State>;

    private:

        Game& game;
        Input::InputState& input;
        Render::TextureStreaming& textures;
        Render::MeshStreaming& meshes;
        SnapshotBuffer& published;

        // stav sveta (Game::Simulation, jinak Game::State); zije tady cely
        // beh, Simulation se nikdy nekopiruje
        SimulationOf<Game> state{};

        std::unique_ptr<GameConsole<SimulationOf<Game>>> console;

        bool started = false;
        bool quit = false;

        // posledni publikovani neslo - dosla pamet (hlasi se jen prvni z rady)
        bool publishFailing = false;

        double publishedTime = 0.0;   // cas naposledy publikovaneho stavu

        size_t drawCommands;                  // RenderSettings::drawCommands
        Render::RenderingInfo rendering;      // cim se kresli; prazdne, dokud se nezacalo

        void beginConsole()
        {
            if constexpr (HasCommands<Game>)
            {
                std::as_const(game).registerCommands(console->commands());
            }
            if constexpr (HasScenes<Game>)
            {
                console->offerScenes(std::as_const(game).sceneNames());
            }
            console->begin(state);
        }

        void publish(double tickTime)
        {
            Snapshot& out = published.get_write_buffer();
            if constexpr (hasSimulation<Game>)
            {
                std::as_const(game).publishState(std::as_const(state), out.state);
                Render::prepareSnapshot(out, std::as_const(game), tickTime, drawCommands);
            }
            else
            {
                Render::fillSnapshot(out, std::as_const(game), state, tickTime, drawCommands);
            }
            published.publish();
            publishedTime = tickTime;
        }

        // Rostouci stav si pri publikovani muze rict o pamet. Kdyz neni,
        // vykreslovani dal kresli posledni stav, ktery dostalo, a pristi
        // krok to zkusi znovu (selhani prostredi za behu, CLAUDE.md).
        void publishOrReport(double tickTime)
        {
            try
            {
                publish(tickTime);
                publishFailing = false;
            }
            catch (const std::bad_alloc&)
            {
                if (!publishFailing)
                {
                    Core::Log::error("logika: na stav pro vykreslovani nestaci pamet, obraz stoji "
                                     "(dalsi selhani se nehlasi, dokud se to nepovede)");
                }
                publishFailing = true;
            }
        }

    public:

        // Jen si zapamatuje, s cim pracuje (nic nevola, neselze); hra se
        // spusti az start(). Vsechny predane objekty musi LogicPipeline prezit.
        // published je buffer, do ktereho je LogicPipeline jedinym
        // zapisovatelem (cte ho render vlakno). drawCommands viz RenderSettings.
        LogicPipeline(Game& game, Input::InputState& input, Render::TextureStreaming& textures, Render::MeshStreaming& meshes,
            SnapshotBuffer& published, size_t drawCommands = Render::DrawList::kDefaultCapacity)
            : game(game)
            , input(input)
            , textures(textures)
            , meshes(meshes)
            , published(published)
            , drawCommands(drawCommands)
        {
        }

        LogicPipeline(const LogicPipeline&) = delete;
        LogicPipeline& operator=(const LogicPipeline&) = delete;

        // Od pristiho kroku ma hra konzoli (Settings::console); jeji obsah pise
        // do views. Nejvys jednou, pred start().
        void enableConsole(Render::ConsoleViewBuffer& views, Input::KeyMap toggleKey, ConsoleLinks links = {})
        {
            assert(!started && "enableConsole az po start");
            console = std::make_unique<GameConsole<SimulationOf<Game>>>(views, toggleKey, std::move(links));
        }

        // Prevezme konzoli od hry, kterou tahle nahradila: vypis, historie, zkratky i
        // rozdelane radky zustanou, prikazy a vychozi hodnoty jsou nove. Az po start().
        void takeConsole(LogicPipeline& previous)
        {
            assert(started && "takeConsole az po start");
            console = std::move(previous.console);
            if (console)
            {
                console->forgetGame();
                beginConsole();
                console->renderingRestarted();
            }
        }

        // Hra zaregistruje assety a pripravi pocatecni stav (Game::setup); ten
        // se hned publikuje s casem time (0, za behu cas posledniho kroku). Vola se prave jednou, pred prvnim
        // step() a DRIV, nez vykreslovani zacne cist - prvni snimek tak uz
        // dostane stav s platnymi handly, ne vychozi stav hry.
        void start(SetupContext& context, double time = 0.0)
        {
            assert(!started && "start se vola prave jednou");
            started = true;

            game.setup(context, state);
            try
            {
                publish(time);
            }
            catch (const std::bad_alloc&)
            {
                throw std::runtime_error("logika: na pocatecni stav hry nestaci pamet");
            }
            if (console)
            {
                beginConsole();
            }
        }

        // cas naposledy publikovaneho stavu
        double lastPublishedTime() const noexcept
        {
            return publishedTime;
        }

        // Jeden pevny krok delky dt sekund s logickym casem tickTime (sekundy
        // od spolecneho pocatku hodin; casy po sobe jdoucich kroku musi rust):
        //
        //  1. Zmrazi vstup pro tento krok (Keyboard::update, Mouse::update,
        //     RacingWheel::update) - co se behem kroku stiskne nebo kam se mys
        //     ci volant pohne, uvidi az dalsi krok.
        //     Zapnuta konzole si pak vezme sve, provede napsane prikazy a kdyz je
        //     otevrena, vstup hre zataji.
        //  2. Hra posune stav (Game::update, vola se na konstantnim objektu
        //     hry - viz GameLogic).
        //  3. Kopie stavu (se Simulation jeji obraz, Game::publishState) se
        //     publikuje s casem tickTime. Dojde-li na ni pamet, stav se
        //     nepublikuje (jednou se to nahlasi) a pristi krok to zkusi znovu;
        //     logika bezi dal.
        //
        // Kdyz hra v kroku pozada o ukonceni, krok se dokonci vcetne
        // publikovani a quitRequested() pak vraci true; dalsi volani step()
        // uz nedelaji nic.
        // Predpoklad: start() uz probehl (v Debug assert).
        void step(double dt, double tickTime)
        {
            step(dt, tickTime, [](Core::LogicPhase) noexcept {});
        }

        // Totez; markPhase(LogicPhase) se zavola na konci kazde casti kroku
        // v poradi Input, Streaming, Update, Publish (telemetrie logiky -
        // hostitel tam cte hodiny, Telemetrie-2). Krok, ktery se po zadosti
        // o ukonceni neprovede, nezavola nic.
        template <typename MarkPhase>
        void step(double dt, double tickTime, MarkPhase&& markPhase)
        {
            assert(started && "step az po start");

            // po zadosti o ukonceni uz se nekrokuje (smycka muze v jednom
            // pruchodu dohanet vic kroku najednou)
            if (quit)
            {
                return;
            }

            input.keyboard.update();
            input.mouse.update();
            input.wheel.update();
            input.text.update();
            input.window.update();
            if (console) [[unlikely]]
            {
                console->step(state, input, static_cast<float>(dt));
                quit = console->quitRequested();
            }
            markPhase(Core::LogicPhase::Input);
            textures.beginStep(dt);   // selhani streamovani z render vlakna, odstup pred dalsim pokusem
            meshes.beginStep(dt);
            markPhase(Core::LogicPhase::Streaming);

            LogicStep logicStep(static_cast<float>(dt), input, textures, meshes, rendering);
            std::as_const(game).update(state, logicStep);
            if (logicStep.quitRequested())
            {
                quit = true;
            }
            markPhase(Core::LogicPhase::Update);

            publishOrReport(tickTime);
            markPhase(Core::LogicPhase::Publish);
        }

        // Vykreslovani se rozbehlo: hra se od pristiho kroku dozvi, cim se kresli
        // (LogicStep::rendering). Pri startu a po kazde vymene.
        void renderingStarted(const Render::RenderingInfo& info) noexcept
        {
            rendering = info;
        }

        // Stare vykreslovani skoncilo a nove (s jinym backendem) jeste nezacalo:
        // preda mu soucasny stav hry, obsah konzole a vyzada znovu streamovane
        // textury. Hra se nekrokuje a o vymene nevi.
        void renderingRestarted()
        {
            assert(started && "renderingRestarted az po start");
            textures.restart();
            meshes.restart();
            publishOrReport(publishedTime);
            if (console)
            {
                console->renderingRestarted();
            }
        }

        // Vymena backendu nebo nastaveni vykreslovani skoncila; message pro
        // uzivatele do konzole (bez ni nic).
        void renderingChanged(bool succeeded, std::string_view message)
        {
            if (console)
            {
                console->renderingChanged(succeeded, message);
            }
        }

        // Hra nebo prikaz konzole v nekterem z dosavadnich kroku pozadali o ukonceni. Jednou
        // nastavene uz zustava.
        bool quitRequested() const noexcept
        {
            return quit;
        }
    };

}
