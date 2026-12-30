#pragma once
#include <bit>
#include <iostream>

#include "HostBackends.h"

#include "Mathematics.h"
#include "Quaternion.h"

#include "DemoGame.h"
#include "WorldParams.h"
#include "AppConfig.h"

// Demo jako aplikace: z konfigurace (glibpp.ini, AppConfig) nastavi hru a
// hostitele a preda rizeni enginu. Co demo DELA - scena, ovladani, auto,
// kamera, stavba snimku - je v DemoGame; okno, vlakna a smycky jsou v enginu
// (Host::run). Tady zbyva jen prevod configu; backend vybira pri startu
// Host::runWithBackend podle [render] backend / --backend (backlog Engine-15).

/*
Implementovat nekdy v budoucnu:
    Origin Rebasing
        pri rozsahlem svete a velkym offsetu kamery se zacne projevovat snizujicici se presnost floatu.
        Resenim je Origin Rebasing, ktery pravidelne posouva svet tak aby kamera byla co nejblize k originu.
*/

// Sonda pro App::initialize: priblizne 1 / x bez deleni (odhad z bitu floatu
// a Newtonovy iterace); vypise odhad a chybu po kazde Newtonove iteraci. Patri sem, ne do enginu -
// pise na std::cout (presunuto z Mathematics.h, Dokumentace-8).
inline float reciprocal_debug(float x, int steps, int magic = 0x7EF311C2)
{
    uint32_t ix = std::bit_cast<uint32_t>(x);
    uint32_t iy = magic - ix;

    float y = std::bit_cast<float>(iy);

    std::cout << "initial guess: " << y
        << " (err = " << fabsf(y - 1.0f / x) << ")\n";

    for (int i = 0; i < steps; ++i)
    {
        y = y * (2.0f - x * y);
        std::cout << "iteration " << i << ": " << y
            << " (err = " << fabsf(y - 1.0f / x) << ")\n";
    }

    return y;
}

class App
{
private:

    // demo jako hra (viz DemoGame.h); musi prezit Host::run
    DemoGame game;

    // nastaveni okna a casovani pro hostitele
    GLibpp::Host::Settings settings;

    // ktery backend si konfigurace preje (auto | dib | cuda | opengl | d3d12)
    GLibpp::Host::BackendRequest backend = GLibpp::Host::BackendRequest::Auto;

public:

    App() = default;
    ~App() = default;

    // Prevede konfiguraci na nastaveni hry a hostitele. Vola se pred run().
    void initialize(const AppConfig& config)
    {
        if (0)
        {

            float num = 0.5f;

            std::cout << reciprocal_debug(num, 8) << std::endl;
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
        game.fogAtStart = config.fog;
        game.fogDensity = config.fogDensity;
        game.fogGroundDensity = config.fogGroundDensity;
        game.fogGroundFalloff = config.fogGroundFalloff;
        game.panelShader = config.panelShader;
        game.capturePanelShader = config.capturePanelShader;

        // ---- hostitel: okno a casovani ----
        settings.width = config.width;
        settings.height = config.height;
        settings.monitor = config.monitor;
        settings.fullscreen = config.fullscreen;
        settings.maximized = config.maximized;
        settings.hideCursor = config.hideCursor;
        settings.mouseLook = true;   // kliknuti zamkne kurzor, mysi se pak hrac rozhlizi kolem auta
        settings.logicHz = config.logicHz;
        settings.render.vsync = config.vsync;
        settings.render.fpsLimit = config.fpsLimit;
        settings.render.samples = config.msaa;
        settings.render.interpClampLog = config.interpClampLog;
        settings.render.triangleStats = config.triangleStats;
        settings.render.telemetry = config.telemetry;
        settings.render.telemetryCsv = config.telemetryCsv;
        settings.render.telemetrySpikeMs = config.telemetrySpikeMs;
        settings.racingWheel = config.wheelEnabled;
        settings.racingWheelLog = config.wheelLog;

        settings.presenter = config.present;
        backend = config.backend;
    }

    // Spusti demo; vraci se az po ukonceni (ESC nebo zavreni okna).
    void run()
    {
        GLibpp::Host::runWithBackend(game, settings, backend);
    }
};
