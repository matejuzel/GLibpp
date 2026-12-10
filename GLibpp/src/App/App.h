#pragma once
#include <iostream>

// Host.h musi byt pred hlavickou zarizeni (hlavicky backendu se neprelozi
// samy o sobe - backlog Build-3)
#include "Host.h"

#include "Mathematics.h"
#include "Quaternion.h"

#include "DemoGame.h"
#include "WorldParams.h"
#include "AppConfig.h"

// volba render backendu - odkomentuj prave jeden RENDER_BACKEND_*.
// CUDA vyzaduje CUDA Toolkit 13.1 (GLIB_HAS_CUDA definuje GLibpp.vcxproj jen kdyz toolkit na stroji existuje)
#define RENDER_BACKEND_DIB
//#define RENDER_BACKEND_CUDA

#if defined(RENDER_BACKEND_CUDA) && !defined(GLIB_HAS_CUDA)
#error "RENDER_BACKEND_CUDA vyzaduje CUDA Toolkit 13.1 - na tomto stroji neni (GLIB_HAS_CUDA nedefinovano), pouzij RENDER_BACKEND_DIB"
#endif

#if defined(RENDER_BACKEND_DIB)
#include "DeviceDIB.h"
using RenderDevice = GLibpp::Render::DeviceDIB;
#elif defined(RENDER_BACKEND_CUDA)
#include "DeviceCUDA.h"
using RenderDevice = GLibpp::Render::DeviceCUDA;
#else
#error "Neni definovan backend!"
#endif

// Demo jako aplikace: z konfigurace (glibpp.ini, AppConfig) nastavi hru a
// hostitele a preda rizeni enginu. Co demo DELA - scena, ovladani, auto,
// kamera, stavba snimku - je v DemoGame; okno, vlakna a smycky jsou v enginu
// (Host::run). Tady zbyva jen prevod configu a volba backendu (makro vyse).

/*
Implementovat nekdy v budoucnu:
	Origin Rebasing
        pri rozsahlem svete a velkym offsetu kamery se zacne projevovat snizujicici se presnost floatu.
        Resenim je Origin Rebasing, ktery pravidelne posouva svet tak aby kamera byla co nejblize k originu.
*/

class App {
private:

    // demo jako hra (viz DemoGame.h); musi prezit Host::run
    DemoGame game;

    // nastaveni okna a casovani pro hostitele
    GLibpp::Host::Settings settings;

public:

    App() = default;
    ~App() = default;

    // Prevede konfiguraci na nastaveni hry a hostitele. Vola se pred run().
    void initialize(const AppConfig& config)
    {
        if (0) {

            float num = 0.5f;

            std::cout << GLibpp::Math::reciprocal_debug(num, 8) << std::endl;
            std::cout << 1.0f / num << std::endl;

            exit(0);
        }

        if (false)
        {
			Quaternion q1 = Quaternion::FromEuler(0.0f, GLibpp::Math::deg2rad(45.0f), 0.0f);
            auto q2 = q1;
            q2.rotateX(0.5f);

            std::cout << q1.toMatrix() << std::endl;
            std::cout << q2.toMatrix() << std::endl;

            std::cout << Slerp(q1, q2, 0.5f).toMatrix() << std::endl;

            exit(0);
        }

        // ---- hra: svet, kamera, vzhled ----
        game.world = WorldParams::ForScale(config.worldScale);

        // parametry terenu, ktere nezavisi na meritku, prebiji config
        game.world.terrainSeed = config.terrainSeed;
        game.world.terrainAmplitude = config.terrainAmplitude;
        game.world.terrainUvRepeat = config.terrainUvRepeat;

        game.cameraFovDeg = config.fovDeg;
        game.cameraNearZ = config.nearZ;
        game.cameraFarZ = config.farZ;

        game.clearGray = config.clearGray;
        game.panelShader = config.panelShader;
        game.capturePanelShader = config.capturePanelShader;

        // ---- hostitel: okno a casovani ----
        settings.width = config.width;
        settings.height = config.height;
        settings.monitor = config.monitor;
        settings.fullscreen = config.fullscreen;
        settings.maximized = config.maximized;
        settings.hideCursor = config.hideCursor;
        settings.logicHz = config.logicHz;
        settings.render.vsync = config.vsync;
        settings.render.fpsLimit = config.fpsLimit;
        settings.render.interpClampLog = config.interpClampLog;
        settings.racingWheel = config.wheelEnabled;
        settings.racingWheelLog = config.wheelLog;
    }

    // Spusti demo; vraci se az po ukonceni (ESC nebo zavreni okna).
    void run()
    {
        GLibpp::Host::run<RenderDevice, DemoGame>(game, settings);
    }
};
