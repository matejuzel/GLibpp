#pragma once

#include "Camera.h"
#include "Car.h"
#include "OrbitLook.h"
#include <cstdint>
#include <type_traits>

// Mlha dema: zadna, opar v dalce, nebo mlha lezici pri zemi. Klavesa F prepina
// v tomto poradi dokola, [scene] fog v glibpp.ini urcuje, cim se zacne.
enum class FogMode : uint8_t { None, Distance, Ground, Count };

// Stav sveta dema: jen to, co se v case meni. Objekty scenerie a textury se
// nemeni, takze je drzi hra (DemoGame::objects), ne stav.
struct Scene
{

    GLibpp::Geometry::Camera camera;

    Car car;

    // Kde by kamera stala bez rozhlizeni mysi (dotahuje se za autem) a o kolik
    // ji hrac pootocil. Kresli se jen vysledna camera, proto se neinterpoluji.
    Vec4 followPosition;
    OrbitLook look;
    float followDistance = 7.0f;   // jak daleko za autem (zadni napravou) kamera jede, m; meni ji kolecko mysi

    FogMode fog = FogMode::None;
    bool panels = true;   // panely v rozich obrazu (zrcadlo a hloubka), prepina klavesa P

    friend Scene Slerp(const Scene& a, const Scene& b, float t)
    {

        // defaultne vse na current
        Scene sceneInterpolated = b;

        // volitelne jednotlive objekty interpolovat; jmeno rika, co se deje:
        // kamera se lerpuje (pozice + uhly), auto slerpuje heading quaternion
        sceneInterpolated.camera = Lerp(a.camera, b.camera, t);
        sceneInterpolated.car = Slerp(a.car, b.car, t);

        return sceneInterpolated;
    }

};

// Scene se kopiruje pri kazdem publishi (60 Hz) i interpolaci (kazdy frame)
// - nesmi vlastnit zadna heapova data (meshe patri do ResourceManageru, objekty scenerie do DemoGame)
static_assert(std::is_trivially_copyable_v<Scene>);

