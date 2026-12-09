#pragma once

#include "Camera.h"
#include "Car.h"
#include "ResourceHandles.h"
#include "WorldParams.h"
#include "LogicSnapshot.h"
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

	// kostel z data/models/kostel.obj - dominanta u vozovky; pozice je zapecena
	// v localTransform instance (staticka scenerie, world matice Identity)
	GLibpp::Assets::MeshInstanceHandle church = GLibpp::Assets::MESH_INSTANCE_HANDLE_INVALID;

	// alej sloupu z .obj modelu: JEDNA geometrie v residency, kazda instance
	// ma vlastni pozici zapecenou v localTransform (staticka scenerie, world
	// matice je pak Identity) - pole je trivialne kopirovatelne, takze Scene
	// zustava publikovatelna bez alokaci.
	//
	// Meritko sveta je RUNTIME (config), takze pole jsou nadimenzovana na
	// WorldParams::kScaleMax a skutecne obsazeni nese columnCount/sceneryCount.
	// Kdo je iteruje, MUSI jit podle countu - za nim jsou INVALID handly.
	static constexpr size_t kColumnCapacity = WorldParams::kColumnCapacity;
	std::array<GLibpp::Assets::MeshInstanceHandle, kColumnCapacity> columns{};
	uint32_t columnCount = 0;

	// rozeseta scenerie rozsahleho sveta (koule + kvadry, sdilene geometrie);
	// pri scale == 1 je sceneryCount nula a scena je identicka s puvodni
	static constexpr size_t kSceneryCapacity = WorldParams::kSceneryCapacity;
	std::array<GLibpp::Assets::MeshInstanceHandle, kSceneryCapacity> scenery{};
	uint32_t sceneryCount = 0;

	// textura terenu - binduje se commandem SetTexture pro pruchod zeme
	GLibpp::Assets::TextureHandle terrainTexture = GLibpp::Assets::TEXTURE_HANDLE_INVALID;

	// textura panelu - binduje se commandem SetTexture pro texturovany pass
	GLibpp::Assets::TextureHandle panelTexture    = GLibpp::Assets::TEXTURE_HANDLE_INVALID;

	// capture textury: na konci framu se do nich kopiruje hotovy framebuffer
	// a grayscale vizualizace hloubky (commandy CopyColor a CopyDepthGray);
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


// Stav, ktery logika publikuje vykreslovani (scena + cas kroku), a SPSC most
// mezi logickym a render vlaknem - jediny sdileny stav App <-> Renderer.
// Obecne typy jsou v enginu (LogicSnapshot.h), tady jen jmena pro demo.
using LogicState = GLibpp::Core::LogicSnapshot<Scene>;
using BufferedLogicState = GLibpp::Core::LogicSnapshotBuffer<Scene>;
