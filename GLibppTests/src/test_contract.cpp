// Chyby programatora na hranici API (backlog Stabilita-6; CLAUDE.md, Errors
// and reporting): v Debug assert, v Release se volani preskoci a jednou
// nahlasi. Test si assert vypina (ScopedContractAssertsOff), aby v Debug
// videl chovani z Release.
//
// Tady: samotny vypinac (Core/Contract.h) a uloziste assetu
// (ResourceManager). Prehrani draw listu hlida test_drawlist.cpp, plny draw
// list test_device_failures.cpp.

#include "TestRunner.h"

#include <cstring>
#include <utility>

#include "Contract.h"
#include "Log.h"
#include "MeshFactory.h"
#include "ResourceManager.h"
#include "TextureData.h"

using namespace GLibpp;

namespace {

    using GLibppTests::check;

    void drainLog()
    {
        Core::LogRecord r;
        while (Core::Log::buffer().pop(r)) {}
        Core::Log::buffer().takeDropped();
    }

    int takeErrors(const char* text)
    {
        Core::LogRecord r;
        int count = 0;
        while (Core::Log::buffer().pop(r))
            if (r.level == Core::LogLevel::Error && std::strstr(r.text, text)) ++count;
        return count;
    }

    Assets::TextureData validTexture()
    {
        Assets::TextureData t;
        t.width = 2;
        t.height = 2;
        t.pixels.assign(4, 0x00FF0000u);
        return t;
    }

    void testSwitch()
    {
        check(Core::contractAssertsEnabled(), "kontrakt: assert porusenych kontraktu je vychozi zapnuty");
        {
            Core::ScopedContractAssertsOff off;
            check(!Core::contractAssertsEnabled(), "kontrakt: straz testu assert vypne");
            {
                Core::ScopedContractAssertsOff nested;
                check(!Core::contractAssertsEnabled(), "kontrakt: vnorena straz assert necha vypnuty");
            }
            check(!Core::contractAssertsEnabled(), "kontrakt: po vnorene strazi je assert dal vypnuty");
        }
        check(Core::contractAssertsEnabled(), "kontrakt: po zaniku straze assert zase plati");
    }

    void testResourceManager()
    {
        // pred freeze je vse dovolene a nic se nehlasi
        {
            drainLog();
            Assets::ResourceManager res;
            const Assets::MeshHandle mesh = res.meshRegister(Geometry::MeshFactory::CreateTriangle());
            const Assets::MeshInstanceHandle inst = res.meshInstanceRegister(mesh);
            const Assets::TextureHandle tex = res.textureRegister(validTexture());
            check(res.meshIsValid(mesh) && res.meshInstanceIsValid(inst) && res.textureIsValid(tex)
                  && takeErrors("assety") == 0,
                "assety: pred freeze se registruje normalne a bez hlaseni");
        }

        Core::ScopedContractAssertsOff releaseBehaviour;

        // po freeze: kazda registrace i odebrani se odmitne, uloziste se nezmeni
        {
            drainLog();
            Assets::ResourceManager res;
            const Assets::MeshHandle mesh = res.meshRegister(Geometry::MeshFactory::CreateTriangle());
            res.freeze();

            const Assets::MeshHandle lateMesh = res.meshRegister(Geometry::MeshFactory::CreateTriangle());
            const Assets::MeshInstanceHandle lateInst = res.meshInstanceRegister(mesh);
            const Assets::TextureHandle lateTex = res.textureRegister(validTexture());
            res.meshRemove(mesh);

            check(lateMesh == Assets::MESH_HANDLE_INVALID && lateInst == Assets::MESH_INSTANCE_HANDLE_INVALID
                  && lateTex == Assets::TEXTURE_HANDLE_INVALID,
                "assety: registrace po freeze vrati neplatny handle");
            check(res.meshIsValid(mesh), "assety: odebrani po freeze se neprovede (mesh dal plati)");

            int meshes = 0;
            res.meshForEach([&](Assets::MeshHandle, const Geometry::MeshData&) { ++meshes; });
            int textures = 0;
            res.textureForEach([&](Assets::TextureHandle, const Assets::TextureData&) { ++textures; });
            check(meshes == 1 && textures == 0, "assety: po odmitnutych volanich je uloziste beze zmeny");

            check(takeErrors("po startu vykreslovani") == 1,
                "assety: pozdni registrace se nahlasi jednou za uloziste (ctyri volani, jedno hlaseni)");
        }

        // instance neplatneho meshe a neplatna textura: odmitnout i pred freeze
        {
            // data meshe se overuji jednou, pri registraci (MeshData::isValid);
            // vykreslovani na to spoleha a indexy uz nekontroluje
            Core::ScopedContractAssertsOff off;
            Assets::ResourceManager res;
            drainLog();
            const Geometry::MeshData good{
                { Vec4(0.f, 0.f, 0.f, 1.f), Vec4(1.f, 0.f, 0.f, 1.f), Vec4(0.f, 1.f, 0.f, 1.f) },
                { 0, 1, 2 }, { 0.f, 0.f, 1.f, 0.f, 0.f, 1.f } };
            auto refused = [&](auto&& damage) {
                Geometry::MeshData bad = good;
                damage(bad);
                return res.meshRegister(std::move(bad)) == Assets::MESH_HANDLE_INVALID;
            };
            check(refused([](Geometry::MeshData& m) { m.indices[2] = 3; })
                && refused([](Geometry::MeshData& m) { m.indices[0] = 0xFFFFFFFFu; }),
                "assety: mesh s indexem mimo vrcholy se nezaregistruje");
            check(refused([](Geometry::MeshData& m) { m.indices.push_back(0); }),
                "assety: mesh s poctem indexu mimo nasobek tri se nezaregistruje");
            check(refused([](Geometry::MeshData& m) { m.uvs.pop_back(); }),
                "assety: mesh se spatnym poctem UV se nezaregistruje");
            int meshes = 0;
            res.meshForEach([&](Assets::MeshHandle, const Geometry::MeshData&) { ++meshes; });
            check(meshes == 0 && takeErrors("neplatna data meshe") == 1,
                "assety: neplatny mesh v ulozisti nezustane a nahlasi se jednou");

            Geometry::MeshData withoutUv = good;
            withoutUv.uvs.clear();
            check(res.meshIsValid(res.meshRegister(good)) && res.meshIsValid(res.meshRegister(withoutUv))
                && res.meshIsValid(res.meshRegister(Geometry::MeshData{})),
                "assety: platny mesh, mesh bez UV i prazdny mesh se zaregistruji");
        }
        {
            drainLog();
            Assets::ResourceManager res;
            const Assets::MeshHandle mesh = res.meshRegister(Geometry::MeshFactory::CreateTriangle());
            const Assets::MeshHandle stale = mesh;
            res.meshRemove(mesh);

            const Assets::MeshInstanceHandle a = res.meshInstanceRegister(stale);
            const Assets::MeshInstanceHandle b = res.meshInstanceRegister(Assets::MESH_HANDLE_INVALID);
            check(a == Assets::MESH_INSTANCE_HANDLE_INVALID && b == Assets::MESH_INSTANCE_HANDLE_INVALID,
                "assety: instance neplatneho meshe se nezaregistruje");
            check(takeErrors("instance neplatneho meshe") == 1, "assety: instance neplatneho meshe se nahlasi jednou");

            Assets::TextureData empty;
            Assets::TextureData mismatched = validTexture();
            mismatched.pixels.pop_back();
            const Assets::TextureHandle t1 = res.textureRegister(std::move(empty));
            const Assets::TextureHandle t2 = res.textureRegister(std::move(mismatched));
            check(t1 == Assets::TEXTURE_HANDLE_INVALID && t2 == Assets::TEXTURE_HANDLE_INVALID,
                "assety: neplatna data textury se nezaregistruji");
            check(takeErrors("neplatna data textury") == 1, "assety: neplatna textura se nahlasi jednou");

            // druhy se hlasi kazdy zvlast: pozdni registrace po nich se nahlasi taky
            res.freeze();
            res.meshRegister(Geometry::MeshFactory::CreateTriangle());
            check(takeErrors("po startu vykreslovani") == 1, "assety: kazdy druh chyby ma vlastni prvni hlaseni");
        }
    }
}

namespace GLibppTests {

    void runContractTests()
    {
        section("Chyby programatora: vypinac assertu");
        testSwitch();
        section("Chyby programatora: uloziste assetu");
        testResourceManager();
    }

}
