#pragma once

#include "AssetLoader.h"
#include "GameLogic.h"
#include "HostPlatform.h"
#include "HostSettings.h"
#include "InputState.h"
#include "LogicPipeline.h"
#include "LogicSnapshot.h"
#include "MeshStreaming.h"
#include "RenderSession.h"
#include "ResourceManager.h"
#include "TaskSystem.h"
#include "TextureStreaming.h"

#include <cmath>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

namespace GLibpp::Host
{

    // Hra a vsechno, co patri k jeji nactene scene: assety, streamovani, stav a jeho
    // predavani vykreslovani. Vymenuje se vcelku (prikaz konzole import, Funkce-95);
    // okno, vstup, konzole a nastaveni jsou mimo a vymenu preziji.
    //
    // Vznika, pripravuje se i zanika na vlakne logiky. Zaniknout smi, az z nej nic
    // nekresli (RenderSession uz neexistuje).
    template <typename Game, typename OS>
    class GameWorld
    {
        std::unique_ptr<Game> owned;   // prazdne u hry, se kterou program zacal; ta patri volajicimu

    public:
        // poradi clenu = poradi vzniku
        Game& game;
        Assets::ResourceManager resources;
        Render::TextureStreaming textures;   // pracovni vlakna k nim patri k backendu (RenderSession)
        Render::MeshStreaming meshes;
        Render::LogicSnapshotBuffer<typename Game::State> states;   // logika zapisuje, vykreslovani cte
        LogicPipeline<Game> logic;
        const Assets::Font* font = nullptr;   // pismo konzole a pocitadla snimku, v resources
        float logicHz = 0.0f;                 // plati po prepare

        GameWorld(Game& game, Input::InputState& input, const Settings& settings)
            : game(game)
            , textures(resources, [](const std::string& path) { return OS::loadImage(path); })
            , meshes(resources)
            , logic(game, input, textures, meshes, states, settings.render.drawCommands)
        {
        }

        // opened nesmi byt prazdny
        GameWorld(std::unique_ptr<Game> opened, Input::InputState& input, const Settings& settings)
            : GameWorld(*opened, input, settings)
        {
            owned = std::move(opened);
        }

        GameWorld(const GameWorld&) = delete;
        GameWorld& operator=(const GameWorld&) = delete;

        // Necha hru nacist assety a pocatecni stav (LogicPipeline::start s casem time).
        // beforeStart() se zavola, az je pismo a nez zacne hra. Vse, co selze, vyhodi.
        template <typename BeforeStart>
        void prepare(const OS& platform, const Settings& settings, double time, BeforeStart&& beforeStart)
        {
            // nedostupna pracovni slozka start nezastavi (prazdna cesta), hleda se u exe
            std::error_code ignored;
            const std::filesystem::path workingDirectory = std::filesystem::current_path(ignored);

            // nacitani ze souboru i pracovni vlakna ziji jen po dobu setup
            Assets::AssetLoader assetLoader(resources,
                [](const std::string& path) { return OS::loadImage(path); },
                Assets::AssetLoader::defaultSearchDirectories(workingDirectory, OS::executableDirectory()),
                [](const Assets::FontRequest& request) { return OS::loadFont(request); });
            Core::TaskSystem tasks(settings.workerThreads > 0 ? settings.workerThreads : OS::physicalCoreCount(),
                []() { OS::setThreadPriority(ThreadPriority::BelowNormal); });
            SetupContext setupContext{
                .resources = resources,
                .width = platform.clientWidth(),
                .height = platform.clientHeight(),
                .assets = assetLoader,
                .tasks = tasks,
                .logicHz = settings.logicHz,   // posledni slovo ma hra v setup
            };
            if (settings.console.enabled || settings.fpsCounter)
            {
                font = assetLoader.font(settings.console.font);
                if (!font)
                {
                    throw std::runtime_error("konzole a pocitadlo snimku: pismo '" + settings.console.font.family + "' nejde pouzit");
                }
            }
            beforeStart();
            logic.start(setupContext, time);
            logicHz = setupContext.logicHz;

            // Vyjimka, ne assert: cislo muze prijit z konfigurace nebo z
            // dat hry a s neplatnym nejde beh vubec zacit.
            if (!std::isfinite(logicHz) || logicHz <= 0.0f)
            {
                throw std::runtime_error("frekvence logiky musi byt kladne konecne cislo, je " + std::to_string(logicHz));
            }
        }

        // S cim ma pracovat vykreslovani; plati, dokud svet zije.
        RenderSurroundings<Game, OS> surroundings(OS& platform, Render::RenderLinks& links, const Settings& settings)
        {
            return RenderSurroundings<Game, OS>{
                .platform = platform,
                .resources = resources,
                .game = game,
                .states = states,
                .textures = textures,
                .meshes = meshes,
                .links = links,
                .settings = settings,
                .logicHz = logicHz,
            };
        }
    };

}
