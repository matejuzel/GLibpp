#pragma once

#include "Camera.h"
#include "Car.h"
#include "ResourceHandles.h"
#include "WorldParams.h"
#include "ZeroAllocTripleBuffer.h"
#include <array>
#include <type_traits>

// handly demo renderables - trivialne kopirovatelne, zadne alokace pri publish/Slerp
// jedna instance se smi kreslit vicekrat (wheel je sdilena vsemi 4 koly)
struct SceneRenderables {
	GLibpp::Assets::MeshInstanceHandle gridWave  = GLibpp::Assets::MESH_INSTANCE_HANDLE_INVALID;
	GLibpp::Assets::MeshInstanceHandle carBody   = GLibpp::Assets::MESH_INSTANCE_HANDLE_INVALID;
	GLibpp::Assets::MeshInstanceHandle wheel     = GLibpp::Assets::MESH_INSTANCE_HANDLE_INVALID;
	GLibpp::Assets::MeshInstanceHandle icosphere = GLibpp::Assets::MESH_INSTANCE_HANDLE_INVALID;
	GLibpp::Assets::MeshInstanceHandle icrBeam   = GLibpp::Assets::MESH_INSTANCE_HANDLE_INVALID;
	GLibpp::Assets::MeshInstanceHandle texPanel   = GLibpp::Assets::MESH_INSTANCE_HANDLE_INVALID;
	GLibpp::Assets::MeshInstanceHandle fbPanel    = GLibpp::Assets::MESH_INSTANCE_HANDLE_INVALID;
	GLibpp::Assets::MeshInstanceHandle depthPanel = GLibpp::Assets::MESH_INSTANCE_HANDLE_INVALID;

	// drateny ram kolem zrcadla (obrys fbPanelu, sdili jeho localTransform)
	GLibpp::Assets::MeshInstanceHandle fbPanelFrame = GLibpp::Assets::MESH_INSTANCE_HANDLE_INVALID;

	// alej sloupu z .obj modelu: JEDNA geometrie v residency, kazda instance
	// ma vlastni pozici zapecenou v localTransform (staticka scenerie, world
	// matice je pak Identity) - pole je trivialne kopirovatelne, takze Scene
	// zustava publikovatelna bez alokaci; pocet urcuje meritko sveta
	static constexpr size_t kColumnCount = WorldParams::kColumnCount;
	std::array<GLibpp::Assets::MeshInstanceHandle, kColumnCount> columns{};

	// rozeseta scenerie rozsahleho sveta (koule + kvadry, sdilene geometrie);
	// pri GLIB_WORLD_SCALE == 1 je pole prazdne a scena je identicka s puvodni
	static constexpr size_t kSceneryCount = WorldParams::kSceneryCount;
	std::array<GLibpp::Assets::MeshInstanceHandle, kSceneryCount> scenery{};

	// parametry zemni vlny - renderer je cte pro per-frame UpdateGridWave
	// (drive zadratovane v Renderer.h; size MUSI sedet s registrovanym meshem,
	// meshUpdate zmenu poctu vrcholu odmita)
	uint32_t waveSize = 0;
	float waveHeight = 0.0f;
	float waveSpeed = 0.0f;

	// textura panelu - binduje se commandem SetTexture pro texturovany pass
	GLibpp::Assets::TextureHandle panelTexture    = GLibpp::Assets::TEXTURE_HANDLE_INVALID;

	// capture textury: na konci framu do nich renderer kopiruje hotovy
	// framebuffer a grayscale vizualizaci hloubky (Renderer::captureFrame);
	// panely je samplují s latenci 1 frame - zivy framebuffer samplovat
	// nejde, clear na zacatku framu by predchozi obraz znicil
	GLibpp::Assets::TextureHandle fbTexture       = GLibpp::Assets::TEXTURE_HANDLE_INVALID;
	GLibpp::Assets::TextureHandle depthTexture    = GLibpp::Assets::TEXTURE_HANDLE_INVALID;
};

struct Scene {

	GLibpp::Geometry::Camera camera;

	Car car;

	SceneRenderables renderables;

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
// - nesmi vlastnit zadna heapova data (meshe patri do ResourceManageru, Scene nese jen handly)
static_assert(std::is_trivially_copyable_v<Scene>);


struct LogicTickInfo {
	double lastLogicTick = 0.0;
};

struct LogicState {
	LogicTickInfo tickInfo;
	Scene scene;
};

// SPSC most mezi logickym a render vlaknem (jediny sdileny stav App <-> Renderer)
using BufferedLogicState = GLibpp::Core::ZeroAllocTripleBuffer<LogicState>;
