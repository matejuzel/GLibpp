#pragma once

#include "Camera.h"
#include "Car.h"
#include <type_traits>

// Stav sveta dema: jen to, co se v case meni. Objekty scenerie a textury se
// nemeni, takze je drzi hra (DemoGame::objects), ne stav.
struct Scene {

	GLibpp::Geometry::Camera camera;

	Car car;

	friend Scene Slerp(const Scene& a, const Scene& b, float t) {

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

