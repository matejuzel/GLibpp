// Pocatek kresleni (Streaming-11): WorldPosition, DrawList::setOrigin a MeshData::recenter.
//
// Kontrakt: svet posunuty daleko od nuly, kresleny s pocatkem u sebe, vyjde stejne
// jako tentyz svet u nuly. Posun je v nasobcich 1024 a souradnice v osminach, takze
// se ve floatu nic nezaokrouhli a smi se chtit presna shoda. Tez na karte a se stiny
// viz BackendScenes::testOrigin.

#include "TestRunner.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "BackendScenes.h"
#include "Camera.h"
#include "Contract.h"
#include "DrawCommand.h"
#include "DrawListSubmit.h"
#include "DrawingState.h"
#include "FreeLook.h"
#include "MeshFactory.h"
#include "ResourceManager.h"
#include "ShadowMap.h"
#include "VertexWind.h"
#include "WorldPosition.h"

using namespace GLibpp;
using GLibppTests::check;
using Render::DrawCommand;
using Render::MeshDrawItem;

namespace OriginTest
{
    const WorldPosition kFar(81920.0, 2048.0, -49152.0);

    bool sameMatrix(const Mtx4& a, const Mtx4& b)
    {
        return std::equal(a.data, a.data + 16, b.data);
    }

    bool isPoint(const Vec4& v, float x, float y, float z, float w)
    {
        return v.x == x && v.y == y && v.z == z && v.w == w;
    }

    Mtx4 placedAt(const WorldPosition& base, float x, float y, float z)
    {
        const Vec4 place = (base + Vec4(x, y, z, 0.0f)).rounded();
        return Mtx4::Translation(place.x, place.y, place.z);
    }

    void testWorldPosition()
    {
        const WorldPosition eye(100000.0, 0.0, 0.0);
        const WorldPosition beside = eye + Vec4(0.001f, 0.0f, 0.0f, 0.0f);
        check(std::fabs((beside - eye).x - 0.001f) < 1e-6f, "WorldPosition: milimetr 100 km od nuly neztrati");
        check((beside - eye).w == 0.0f && beside.relativeTo(eye).w == 1.0f, "WorldPosition: rozdil je smer, poloha od pocatku bod");
        check(isPoint(WorldPosition(5.0, 6.0, 7.0).relativeTo({ 1.0, 2.0, 4.0 }), 4.0f, 4.0f, 3.0f, 1.0f), "relativeTo: odecte pocatek");
        const WorldPosition middle = Lerp(eye, beside, 0.5f);
        check(std::fabs(middle.relativeTo(eye).x - 0.0005f) < 1e-6f, "Lerp(WorldPosition): pul milimetru 100 km od nuly");
        check(WorldPosition(1535.0, -513.0, 511.0).snapped(1024.0) == WorldPosition(1024.0, -1024.0, 0.0), "snapped: nejblizsi uzel");
        check(WorldPosition(5000.0, 1.0, 1.0).snapped(0.0) == WorldPosition() && WorldPosition(5000.0, 1.0, 1.0).snapped(-3.0) == WorldPosition(),
            "snapped: nekladny krok = pocatek sveta");
    }

    void testRecenter()
    {
        Geometry::MeshData mesh = Geometry::MeshFactory::CreateCube(2.0f);
        const Geometry::MeshData before = mesh;
        for (Vec4& v : mesh.positions)
        {
            v = Vec4(v.x + 35000.0f, v.y + 1200.0f, v.z - 20000.0f, 1.0f);
        }
        const Vec4 center = mesh.recenter();
        check(isPoint(center, 35000.0f, 1200.0f, -20000.0f, 1.0f), "recenter: vrati, kde mesh lezel");
        bool same = mesh.positions.size() == before.positions.size();
        for (size_t i = 0; same && i < before.positions.size(); ++i)
        {
            const Vec4& wanted = before.positions[i];
            same = isPoint(mesh.positions[i], wanted.x, wanted.y, wanted.z, 1.0f);
        }
        check(same, "recenter: vrcholy presne kolem nuly");
        mesh.applyTransformation(Mtx4::Translation(130.0f, 50.0f, -10.0f));
        check(isPoint(mesh.recenter(40.0f), 120.0f, 40.0f, 0.0f, 1.0f), "recenter: stred v nasobcich grid");
        Geometry::MeshData empty;
        check(isPoint(empty.recenter(), 0.0f, 0.0f, 0.0f, 1.0f), "recenter: prazdny mesh");
    }

    Geometry::FreeLook lookFrom(const WorldPosition& base)
    {
        Geometry::FreeLook look;
        look.position = base + Vec4(0.5f, 1.75f, 8.0f, 0.0f);
        look.yaw = 0.2f;
        look.pitch = -0.1f;
        return look;
    }

    // vsechno, co ma v seznamu polohu ve svete
    void fill(Render::DrawList& list, const WorldPosition& base)
    {
        list.setCamera(lookFrom(base).camera(0.9f, 0.5f, 60.0f), { 0, 0, 320, 240 });
        list.drawMesh(placedAt(base, 1.0f, 0.5f, -3.0f), {});
        list.drawMesh(base + Vec4(0.25f, 0.0f, 0.0f, 0.0f), Mtx4::Translation(0.0f, 1.0f, 0.5f), {});
        list.drawAxis(placedAt(base, -1.0f, 0.0f, 2.0f));
        list.addPointLight({ .position = (base + Vec4(2.0f, 3.0f, 1.0f, 0.0f)).rounded(), .color = { 1.0f, 1.0f, 1.0f }, .range = 5.0f });
        list.setHeightFog(Core::Color(90, 90, 90), 0.1f, static_cast<float>(base.y) + 4.0f, 8.0f);
    }

    void testCommands()
    {
        Render::DrawList home(16);
        fill(home, {});
        Render::DrawList remote(16);
        remote.setOrigin(kFar);
        fill(remote, kFar);
        const bool shape = remote.size() == home.size() + 1 && remote.begin()->kind == DrawCommand::Kind::SetOrigin;
        check(shape, "setOrigin: jeden prikaz na zacatku");
        if (!shape)
        {
            return;
        }
        const DrawCommand* const a = home.begin();
        const DrawCommand* const b = remote.begin() + 1;
        check(sameMatrix(a[0].matrix.matrix, b[0].matrix.matrix), "setOrigin: pohled od pocatku");
        check(sameMatrix(a[2].drawMesh.model, b[2].drawMesh.model), "setOrigin: drawMesh od pocatku");
        check(sameMatrix(a[3].drawMesh.model, b[3].drawMesh.model), "setOrigin: drawMesh s polohou v double od pocatku");
        check(sameMatrix(a[4].drawAxis.world, b[4].drawAxis.world), "setOrigin: osy od pocatku");
        const Vec4 light = a[5].pointLight.light.position;
        check(isPoint(b[5].pointLight.light.position, light.x, light.y, light.z, light.w), "setOrigin: bodove svetlo od pocatku");
        check(a[6].fog.base == b[6].fog.base && a[6].fog.density == b[6].fog.density, "setOrigin: vyska mlhy od pocatku");

        // 0,1 mm u kamery, kterou float 80 km od nuly neudrzi (8 mm)
        Render::DrawList fine(4);
        fine.setOrigin(kFar);
        fine.drawMesh(kFar + Vec4(0.0001f, 0.0f, 0.0f, 0.0f), Mtx4::Identity(), {});
        check(std::fabs(fine.begin()[1].drawMesh.model.at(0, 3) - 0.0001f) < 1e-7f, "drawMesh s polohou v double: desetina milimetru zustane");
    }

    // Kamera o desetinu milimetru vedle: 95 km od nuly to float nepozna (krok 8 mm).
    void testCameraPrecision()
    {
        constexpr float kTenth = 0.0001f;   // m
        const auto shiftOf = [](const Geometry::Camera& camera)
        {
            Render::DrawList list(4);
            list.setOrigin(kFar);
            list.setCamera(camera, { 0, 0, 320, 240 });
            return -list.begin()[1].matrix.matrix.at(0, 3);   // pohled do -Z: posun doprava
        };
        Geometry::FreeLook still;
        still.position = kFar;
        Geometry::FreeLook moved = still;
        moved.position = kFar + Vec4(2.0f * kTenth, 0.0f, 0.0f, 0.0f);
        const Geometry::Camera before = still.camera(0.9f, 0.5f, 60.0f);
        const Geometry::Camera after = moved.camera(0.9f, 0.5f, 60.0f);
        check(std::fabs(shiftOf(after) - 2.0f * kTenth) < 1e-7f, "setCamera: poloha kamery se pred odectenim pocatku nezaokrouhli");
        check(std::fabs(shiftOf(Lerp(still, moved, 0.5f).camera(0.9f, 0.5f, 60.0f)) - kTenth) < 1e-7f, "Lerp(FreeLook): poloha v double");
        check(std::fabs(shiftOf(Lerp(before, after, 0.5f)) - kTenth) < 1e-7f, "Lerp(Camera): poloha v double");
    }

    void testWhenAllowed()
    {
        Render::DrawList list(8);
        list.setOrigin({});
        check(list.size() == 0, "setOrigin: nula nic neprida");
        list.setOrigin(kFar);
        list.reset();
        list.drawMesh(Mtx4::Translation(7.0f, 0.0f, 0.0f), {});
        list.drawMesh(list.getOrigin(), Mtx4::Identity(), {});
        check(list.getOrigin() == WorldPosition() && list.begin()[1].drawMesh.model.at(0, 3) == 0.0f, "getOrigin: po reset nula");
        check(list.size() == 2 && list.begin()->drawMesh.model.at(0, 3) == 7.0f, "setOrigin: dalsi snimek zacina v pocatku sveta");
        const Core::ScopedContractAssertsOff off;
        list.setOrigin(kFar);
        list.drawMesh(Mtx4::Translation(7.0f, 0.0f, 0.0f), {});
        check(list.size() == 3 && list.begin()[2].drawMesh.model.at(0, 3) == 7.0f, "setOrigin: uprostred seznamu se vynecha");
        list.reset();
        list.setOrigin({ NAN, 0.0, 0.0 });
        check(list.size() == 0, "setOrigin: neplatna poloha se vynecha");
    }

    // backend, ktery jen zapisuje, co se kresli a jestli se mapa stinu plni cela
    struct Recorder
    {
        struct
        {
            struct
            {
                uint32_t width = 0;
                uint32_t height = 0;
                Render::TextureFormat format = Render::TextureFormat::RGBA8;
            } descriptor;
        } target;
        std::vector<Mtx4> models;
        std::vector<Mtx4> shadowModels;
        std::vector<Mtx4> projected;   // projekce * pohled * model kazdeho kresleni
        std::vector<bool> wholeMaps;

        void add(const Render::DrawingState& drawingState, const Mtx4& model)
        {
            (drawingState.shadowPass ? shadowModels : models).push_back(model);
            projected.push_back(drawingState.getViewProjection() * model);
        }

        void drawMesh(Render::DrawingState& drawingState, Assets::MeshHandle, const Mtx4& model, Core::Color, bool)
        {
            add(drawingState, model);
        }

        void drawMeshBatch(Render::DrawingState& drawingState, Assets::MeshHandle, const MeshDrawItem* items, uint32_t count, bool)
        {
            for (uint32_t i = 0; i < count; ++i)
            {
                add(drawingState, items[i].transform);
            }
        }

        bool targetIsValid(Render::TargetHandle) const
        {
            return true;
        }

        auto& targetGet(Render::TargetHandle)
        {
            return target;
        }

        bool textureResident(Assets::TextureHandle) const
        {
            return true;
        }

        Render::TargetHandle textureTargetGet(Assets::TextureHandle) const
        {
            return Render::TARGET_INVALID;
        }

        Render::TargetHandle captureTargetResize(Render::TargetHandle, uint32_t, uint32_t)
        {
            return Render::TARGET_INVALID;
        }

        void shadowMapBegin(Render::TargetHandle, bool whole)
        {
            wholeMaps.push_back(whole);
        }

        void drawAxis(Render::DrawingState&, const Mtx4&) {}
        void drawQuads(const Render::DrawingState&, const Render::OverlayQuad*, uint32_t) noexcept {}
        void clear(Render::DrawingState&) {}
        void targetCopyColor(Render::TargetHandle, Render::TargetHandle) {}
        void targetCopyDepthGray(Render::TargetHandle, Render::TargetHandle) {}
        void pointLightSet(uint32_t, const Render::PointLightData&) {}
        void shadowMapClear(Render::TargetHandle, const Render::Viewport&) {}
        void shadowMapEnd(Render::TargetHandle) {}
    };

    // mrizka krychli kolem base zapecena do sady, jedna vrstva pruhledna
    struct World
    {
        Assets::ResourceManager resources;
        Assets::StaticSetHandle set;
        WorldPosition base;

        explicit World(const WorldPosition& base) : base(base)
        {
            const Assets::MeshHandle cube = resources.meshRegister(Geometry::MeshFactory::CreateCube(1.0f));
            const Assets::MaterialHandle glass = resources.materialRegister({ .blend = true });
            const Assets::MaterialHandle close = resources.materialRegister({ .maxDistance = 12.0f });
            std::vector<Assets::MeshInstance> objects;
            for (int x = -12; x <= 12; x += 3)
            {
                for (int z = -24; z <= 12; z += 3)
                {
                    Assets::MeshInstance object;
                    object.mesh = cube;
                    object.localTransform = placedAt(base, float(x), 0.5f, float(z));
                    object.material = x == 0 ? glass : x == 3 ? close : Assets::MATERIAL_HANDLE_INVALID;
                    object.visibleTo = x == 6 ? 15.0f : 0.0f;
                    objects.push_back(object);
                }
            }
            set = resources.staticSetRegister(objects);
        }

        Recorder frame(const WorldPosition& origin, Render::SubmitState& state) const
        {
            Render::DrawList list(16);
            list.setOrigin(origin);
            list.setCamera(lookFrom(base).camera(0.9f, 0.5f, 60.0f), { 0, 0, 320, 240 });
            list.setLight(Vec4(0.5f, 1.0f, 0.25f, 0.0f), Render::lightGray(0.6f), Render::lightGray(0.3f));
            list.castShadows(set, Render::ShadowSettings{ .distance = 40.0f, .farInterval = 8 });
            list.drawStatic(set);
            Recorder backend;
            Render::DrawingState drawingState;
            drawingState.depthbufferHandle = Render::TargetHandle{ 2, 0 };
            MeshDrawItem arena[16];
            Render::submitDrawList(backend, drawingState, list.begin(), list.end(), resources, arena, 16, state);
            return backend;
        }
    };

    Render::SubmitState withShadows()
    {
        Render::SubmitState state;
        state.shadowMap = Render::TargetHandle{ 5, 0 };
        state.shadowMapSize = 1024;
        return state;
    }

    bool sameMatrices(const std::vector<Mtx4>& a, const std::vector<Mtx4>& b)
    {
        return !a.empty() && std::equal(a.begin(), a.end(), b.begin(), b.end(), sameMatrix);
    }

    void testStaticSet()
    {
        const World home({});
        const World remote(kFar);
        Render::SubmitState homeState = withShadows();
        Render::SubmitState remoteState = withShadows();
        const Recorder wanted = home.frame({}, homeState);
        const Recorder drawn = remote.frame(kFar, remoteState);
        check(sameMatrices(wanted.models, drawn.models), "drawStatic: vybere a polozi totez jako u pocatku sveta");
        check(sameMatrices(wanted.shadowModels, drawn.shadowModels), "castShadows: stin vrha totez jako u pocatku sveta");
        check(sameMatrices(wanted.projected, drawn.projected), "drawStatic a castShadows: v obraze i v mape na stejnem miste");
    }

    void testShadowsStay()
    {
        const World world(kFar);
        Render::SubmitState state = withShadows();
        const Recorder first = world.frame(kFar, state);
        const WorldPosition moved = kFar + Vec4(1024.0f, 0.0f, -1024.0f, 0.0f);
        const Recorder second = world.frame(moved, state);
        const Recorder third = world.frame(moved, state);
        check(first.wholeMaps == std::vector<bool>{ true } && second.wholeMaps == std::vector<bool>{ false }
            && third.wholeMaps == std::vector<bool>{ false },
            "castShadows: zmena pocatku necha v mape vzdalena pasma");

        Render::ShadowMap map;
        map.map = Render::TargetHandle{ 5, 0 };
        const Geometry::Camera camera = lookFrom({}).camera(0.9f, 0.5f, 60.0f);
        const bool fits = Render::ShadowMap::fit(map, camera.calculateViewMatrix(), camera.projection(1.5f), Vec4(0.5f, 1.0f, 0.25f, 0.0f),
            Render::ShadowSettings{ .distance = 40.0f }, 1024);
        Render::ShadowMap shifted = map;
        const Vec4 by(64.0f, -8.0f, 32.0f, 0.0f);
        shifted.moveOrigin(by);
        bool same = fits;
        for (uint32_t i = 0; i < map.count; ++i)
        {
            const Vec4 point(3.0f, 1.0f, -6.0f, 1.0f);
            const Vec4 before = map.lightProjection(i) * (map.lightView(i) * point);
            const Vec4 after = shifted.lightProjection(i) * (shifted.lightView(i) * (point - by));
            same = same && std::fabs(before.x - after.x) < 1e-4f && std::fabs(before.y - after.y) < 1e-4f && std::fabs(before.z - after.z) < 1e-4f;
        }
        check(same, "ShadowMap::moveOrigin: bod sveta zustane v mape na svem miste");
    }

    // faze vetru je vazana na misto ve svete, pri zmene pocatku nesmi poskocit
    void testVertexShader()
    {
        const Geometry::Camera camera = lookFrom(kFar).camera(0.9f, 0.5f, 60.0f);
        const auto along = [&camera](const WorldPosition& origin)
        {
            Render::DrawingState drawingState;
            if (!(origin == WorldPosition()))
            {
                drawingState.setOrigin(origin);
            }
            drawingState.setView(camera.calculateViewMatrix(origin));
            drawingState.setProjection(camera.projection(1.5f));
            const VertexWind::Params wind = VertexWind::at(3.7, 1.0f);
            unsigned char params[Assets::kMaxVertexParams] = {};
            std::memcpy(params, &wind, sizeof(wind));
            const Assets::VertexProgram& program = Assets::kVertexProgram<VertexWind>;
            drawingState.setVertexParams(&program, params);
            const Assets::VertexBlock block = drawingState.vertexBlock(program);
            VertexWind::Block typed;
            std::memcpy(&typed, &block, sizeof(typed));
            return typed.along;
        };
        const float wanted = along({});
        check(std::fabs(wanted) > 1000.0f && std::fabs(along(kFar) - wanted) < 0.1f
            && std::fabs(along(kFar + Vec4(1024.0f, 0.0f, 0.0f, 0.0f)) - wanted) < 0.1f,
            "vertex shader: pohled dostane od pocatku sveta, at je pocatek kresleni kdekoli");
    }
}

namespace GLibppTests
{

    void runOriginTests()
    {
        section("Pocatek kresleni (Streaming-11)");
        OriginTest::testWorldPosition();
        OriginTest::testRecenter();
        OriginTest::testCommands();
        OriginTest::testCameraPrecision();
        OriginTest::testWhenAllowed();
        OriginTest::testStaticSet();
        OriginTest::testShadowsStay();
        OriginTest::testVertexShader();
        BackendScenes::testOrigin<Render::GuardedBackendDIB>();
    }

}
