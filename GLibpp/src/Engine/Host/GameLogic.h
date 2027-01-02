#pragma once

#include "AssetLoader.h"
#include "BackendFeatures.h"
#include "Commands.h"
#include "InputState.h"
#include "ResourceManager.h"
#include "TaskSystem.h"
#include "TextureStreaming.h"
#include "MeshStreaming.h"

#include <concepts>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace GLibpp::Host
{

    // Co hra dostane, nez se rozbehne vykreslovani: kam registrovat assety,
    // cim je nacist ze souboru a jak velke je okno. Plati jen behem Game::setup: po navratu z nej uz hra
    // do uloziste registrovat nesmi (prevezme ho vlakno vykreslovani a
    // zmrazi) a odkaz si nema schovavat.
    struct SetupContext
    {
        Assets::ResourceManager& resources;

        // klientska plocha okna pri startu, v pixelech; za behu ji hra najde v
        // LogicStep::input.window
        uint32_t width;
        uint32_t height;

        // modely a textury ze souboru: cesta -> handle v resources
        Assets::AssetLoader& assets;

        // Prace startu na vice vlaknech (Settings::workerThreads). Registrovat do
        // resources a nacitat pres assets smi dal jen vlakno, ktere vola setup.
        Core::TaskSystem& tasks;

        // Kolik kroku logiky za sekundu; prijde sem Settings::logicHz a hra ji smi
        // prepsat, kdyz krok patri k ni (fyzika na nej vyladena, udaj v nactenych
        // datech). Plati na cely beh, za behu ji zmenit nejde. Musi byt kladna a
        // konecna, jinak Host::run skonci vyjimkou driv, nez se zacne kreslit.
        float logicHz = 60.0f;
    };

    // Jeden pevny krok logiky z pohledu hry.
    // Predava se odkazem a nejde kopirovat: zadost o ukonceni zapsana do
    // kopie by se ztratila.
    class LogicStep
    {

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

        // streamovane site (backlog Streaming-20): load / release / isReady mist z
        // meshRegisterStreamed. Kontrakt u Render::MeshStreaming.
        Render::MeshStreaming& meshes;

        // Cim se prave kresli a co z efektu je videt (Engine-35). Mezi dvema
        // kroky se muze zmenit (vymena backendu z konzole). V setup jeste znamo
        // neni; pri stavbe snimku totez rika FrameInfo::features.
        const Render::RenderingInfo rendering;

        // Vytvari ho LogicPipeline pro kazdy krok (testy her ho stavi
        // rucne); input, textures a meshes musi krok prezit. Hra ho jen dostava.
        LogicStep(float dt, const Input::InputState& input, Render::TextureStreaming& textures, Render::MeshStreaming& meshes,
                  const Render::RenderingInfo& rendering = {}) noexcept
            : dt(dt), input(input), textures(textures), meshes(meshes), rendering(rendering) {}

        LogicStep(const LogicStep&) = delete;
        LogicStep& operator=(const LogicStep&) = delete;

        // Hra chce skoncit. Tento krok se jeste dokonci a publikuje, dalsi uz
        // neprobehne.
        void requestQuit() noexcept
        {
            quit = true;
        }

        // Zazadala hra v tomto kroku o konec? Cte ho LogicPipeline po update;
        // hra ho muze pouzit, kdyz zadost vznika v nekolika mistech.
        bool quitRequested() const noexcept
        {
            return quit;
        }
    };

    namespace detail
    {
        template <typename Game>
        struct SimulationOf
        {
            using type = typename Game::State;
        };

        template <typename Game>
            requires requires { typename Game::Simulation; }
        struct SimulationOf<Game>
        {
            using type = typename Game::Simulation;
        };
    }

    // Ma hra vlastni simulaci oddelenou od toho, co se kresli (Engine-19)?
    template <typename Game>
    inline constexpr bool hasSimulation = requires { typename Game::Simulation; };

    // Stav, se kterym pracuje logika hry (parametr setup a update):
    // Game::Simulation, kdyz ji hra ma, jinak Game::State.
    template <typename Game>
    using SimulationOf = typename detail::SimulationOf<Game>::type;

    // Hra s vlastni simulaci musi umet zapsat jeji obraz do stavu pro
    // kresleni. State se predava odkazem; typ, ktery by si ho vzal hodnotou
    // nebo konstantnim odkazem, by obraz zahodil, a koncept ho odmitne.
    template <typename Game>
    concept SimulationSource =
        hasSimulation<Game>
        && requires(const Game& constGame, const SimulationOf<Game>& simulation, typename Game::State& out)
        {
            { constGame.publishState(simulation, out) } -> std::same_as<void>;
        }
        && !requires(const Game& constGame, const SimulationOf<Game>& simulation, const typename Game::State& out)
        {
            constGame.publishState(simulation, out);
        };

    // Prida hra do konzole vlastni prikazy (nepovinne, Settings::console)?
    //
    //   void registerCommands(CommandTable<SimulationOf<Game>>& commands) const
    //     Jednou po setup, na vlakne logiky, jen se zapnutou konzoli. Prikazy
    //     pak bezi na zacatku kroku pred update a dostanou stav, se kterym
    //     update pracuje. Smeji si pamatovat hru (this), ta je prezije.
    template <typename Game>
    concept HasCommands = requires(const Game& constGame, CommandTable<SimulationOf<Game>>& commands)
    {
        { constGame.registerCommands(commands) } -> std::same_as<void>;
    };

    // Umi hra za behu nacist jinou scenu (nepovinne, prikaz konzole import, Funkce-95)?
    //
    //   std::vector<std::string> sceneNames() const
    //     Nabidka pro konzoli; cte se jednou po setup kazde hry, jen se zapnutou konzoli.
    //
    //   std::unique_ptr<Game> openScene(const std::string& name) const
    //     Nova hra pro scenu name, pred setup; name nemusi byt z nabidky.
    //     Neznama scena = std::runtime_error s duvodem pro uzivatele.
    //
    // Oboji na vlakne logiky. Hostitel pak novou hru pripravi (setup), zatimco stara
    // se dal kresli, jen stoji, a kdyz vsechno vyjde, starou zrusi i s assety a stavem.
    // Kdyz nova nejde nacist nebo nakreslit, pokracuje stara. Hra, kterou predal
    // volajici Host::run, zanikne az s nim. Pri vymene jsou v pameti obe. Zavreni
    // okna behem nacitani pocka, az setup nove hry dobehne.
    template <typename Game>
    concept HasScenes = requires(const Game& constGame, const std::string& name)
    {
        { constGame.sceneNames() } -> std::same_as<std::vector<std::string>>;
        { constGame.openScene(name) } -> std::same_as<std::unique_ptr<Game>>;
    };

    // Hra z pohledu logiky: co musi typ hry mit, aby ho hostitel umel
    // krokovat. (Co musi mit pro vykreslovani, rika Render::DrawListSource;
    // hostitel chce oboji.)
    //
    //   Game::State
    //     Stav, ktery dostane vykreslovani. Bez Simulation je to zaroven cely
    //     stav sveta: hostitel drzi jeden, hra ho v kazdem kroku meni na
    //     miste a hostitel jeho kopii publikuje.
    //
    //   Game::Simulation   (nepovinne, backlog Engine-19)
    //     Stav sveta oddeleny od toho, co se kresli: rychlosti, casovace,
    //     mrizka sousedu, cokoli, co si logika pamatuje a obraz nepotrebuje.
    //     Vyplati se, kdyz je simulace vyrazne vetsi nez obraz, nebo kdyz
    //     nejde kopirovat. Hostitel drzi jednu, zije cely beh na vlakne
    //     logiky a NIKDY se nekopiruje ani nepresouva - staci vychozi
    //     konstruktor. Co je ve Simulation, vykreslovani nevidi; vsechno, co
    //     buildDrawList potrebuje, musi prenest publishState. V setup a
    //     update pak misto State stoji Simulation.
    //
    //   void publishState(const Simulation& simulation, State& out) const
    //     Povinne prave se Simulation: zapise do out obraz simulace. Vola se
    //     na vlakne logiky po setup a po kazdem update. out NENI prazdny:
    //     drzi obraz z nektereho drivejsiho kroku (snimky obihaji), aby slo
    //     znovu pouzit pamet jeho poli. Prepsat se proto musi VSECHNO; pole
    //     nejdriv clear(), pak plnit. Nedostatek pameti (std::bad_alloc) za
    //     behu znamena, ze se krok nepublikuje a dalsi to zkusi znovu; jina
    //     vyjimka ukonci hru stejne jako vyjimka z update. Simulaci ber
    //     konstantnim odkazem: hodnotou by se v kazdem kroku kopirovala a
    //     koncept to u kopirovatelne simulace nepozna.
    //     Muze i pocitat (barva z rychlosti) nebo vybirat (jen okoli kamery).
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
    //     co se v case meni, patri do State (Simulation). Prekladac to tak
    //     hlida sam.
    //
    // Stav se musi predavat odkazem a jako konkretni typ, tedy presne
    // (State&) nebo (Simulation&): typ, ktery by si ho vzal hodnotou nebo
    // konstantnim odkazem, by menil kopii nebo nic, a koncept ho odmitne.
    // Odmitne i parametr zapsany sablonou nebo pres auto& (ten by konstantni
    // stav prijal take).
    template <typename Game>
    concept GameLogic =
        std::default_initializable<typename Game::State>
        && std::copyable<typename Game::State>
        && std::default_initializable<SimulationOf<Game>>
        && (!hasSimulation<Game> || SimulationSource<Game>)
        && requires(Game& game, const Game& constGame, SimulationOf<Game>& state,
            SetupContext& context, LogicStep& step)
        {
            { game.setup(context, state) } -> std::same_as<void>;
            { constGame.update(state, step) } -> std::same_as<void>;
        }
        && !requires(Game& game, const SimulationOf<Game>& state, SetupContext& context)
        {
            game.setup(context, state);
        }
        && !requires(const Game& constGame, const SimulationOf<Game>& state, LogicStep& step)
        {
            constGame.update(state, step);
        };

}
