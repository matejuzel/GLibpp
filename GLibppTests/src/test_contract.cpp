// Chyby programatora na hranici API (backlog Stabilita-6; CLAUDE.md, Errors
// and reporting): v Debug assert, v Release se volani preskoci a jednou
// nahlasi. Test si assert vypina (ScopedContractAssertsOff), aby v Debug
// videl chovani z Release.
//
// Tady: samotny vypinac (Core/Contract.h) a uloziste assetu
// (ResourceManager). Prehrani draw listu hlida test_drawlist.cpp, plny draw
// list test_backend_failures.cpp.

#include "TestRunner.h"

#include <cstring>
#include <type_traits>
#include <utility>

#include "Contract.h"
#include "Log.h"
#include "MeshFactory.h"
#include "ResourceManager.h"
#include "TextureData.h"

using namespace GLibpp;

namespace
{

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
        {
            if (r.level == Core::LogLevel::Error && std::strstr(r.text, text))
            {
                ++count;
            }
        }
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
            const Assets::TextureHandle tex = res.textureRegister(validTexture());
            check(res.meshIsValid(mesh) && res.textureIsValid(tex)
                  && takeErrors("assety") == 0,
                "assety: pred freeze se registruje normalne a bez hlaseni");
        }

        Core::ScopedContractAssertsOff releaseBehaviour;

        // po freeze: kazda registrace se odmitne, uloziste se nezmeni
        {
            drainLog();
            Assets::ResourceManager res;
            const Assets::MeshHandle mesh = res.meshRegister(Geometry::MeshFactory::CreateTriangle());
            res.freeze();

            const Assets::MeshHandle lateMesh = res.meshRegister(Geometry::MeshFactory::CreateTriangle());
            const Assets::TextureHandle lateTex = res.textureRegister(validTexture());
            const Assets::MaterialHandle lateMaterial = res.materialRegister(Assets::Material{});

            check(lateMesh == Assets::MESH_HANDLE_INVALID
                  && lateTex == Assets::TEXTURE_HANDLE_INVALID && lateMaterial == Assets::MATERIAL_HANDLE_INVALID,
                "assety: registrace po freeze vrati neplatny handle");
            check(res.meshIsValid(mesh), "assety: mesh registrovany pred freeze po odmitnutych volanich dal plati");

            int meshes = 0;
            res.meshForEach([&](Assets::MeshHandle, const Geometry::MeshData&) { ++meshes; });
            int textures = 0;
            res.textureForEach([&](Assets::TextureHandle, const Assets::TextureData&) { ++textures; });
            check(meshes == 1 && textures == 0, "assety: po odmitnutych volanich je uloziste beze zmeny");

            check(takeErrors("po startu vykreslovani") == 1,
                "assety: pozdni registrace se nahlasi jednou za uloziste (tri volani, jedno hlaseni)");
        }

        // neplatny mesh, material a textura: odmitnout i pred freeze
        {
            // data meshe se overuji jednou, pri registraci (MeshData::isValid);
            // vykreslovani na to spoleha a indexy uz nekontroluje
            Core::ScopedContractAssertsOff off;
            Assets::ResourceManager res;
            drainLog();
            const Geometry::MeshData good{
                { Vec4(0.f, 0.f, 0.f, 1.f), Vec4(1.f, 0.f, 0.f, 1.f), Vec4(0.f, 1.f, 0.f, 1.f) },
                { 0, 1, 2 }, { 0.f, 0.f, 1.f, 0.f, 0.f, 1.f } };
            auto refused = [&](auto&& damage)
            {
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
            // pojmenovana data se nepredaji omylem kopii: musi se napsat std::move, nebo kopie
            using Resources = Assets::ResourceManager;
            static_assert(!std::is_invocable_v<decltype(&Resources::meshRegister), Resources&, Geometry::MeshData&>);
            static_assert(!std::is_invocable_v<decltype(&Resources::textureRegister), Resources&, Assets::TextureData&>);
            check(res.meshIsValid(res.meshRegister(Geometry::MeshData(good))) && res.meshIsValid(res.meshRegister(std::move(withoutUv)))
                && res.meshIsValid(res.meshRegister(Geometry::MeshData{})),
                "assety: platny mesh, mesh bez UV i prazdny mesh se zaregistruji");
        }
        // Material (Registr-2): shader a textura se overi pri registraci -
        // backend podle nich saha do svych tabulek a uz je nekontroluje
        {
            using Id = Assets::FragmentShaderId;
            drainLog();
            Assets::ResourceManager res;
            const Assets::TextureHandle tex = res.textureRegister(validTexture());

            const Assets::MaterialHandle plain = res.materialRegister({ Id::Solid });
            const Assets::MaterialHandle full = res.materialRegister({ Id::TexturedLit, tex, true });
            const Assets::MaterialHandle slot = res.materialRegister({ Id::Textured, res.textureRegisterStreamed(tex) });
            const Assets::Material& m = res.materialGet(full);
            check(res.materialIsValid(plain) && res.materialIsValid(slot) && res.materialIsValid(full)
                  && m.shader == Id::TexturedLit && m.texture == tex && m.wireframe && takeErrors("") == 0,
                "material: bez textury, s texturou i se streamovanym mistem se zaregistruje a drzi, co dostal");

            const Assets::Material& fallback = res.materialGet(Assets::MATERIAL_HANDLE_INVALID);
            check(!res.materialIsValid(Assets::MATERIAL_HANDLE_INVALID) && fallback.shader == Id::Lambert
                  && fallback.texture == Assets::TEXTURE_HANDLE_INVALID && !fallback.wireframe,
                "material: INVALID = vychozi material (plny Lambert bez textury)");

            check(res.materialRegister({ .shader = Id::TexturedLit, .normalMap = Assets::TextureHandle{ 40, 0 } }) == Assets::MATERIAL_HANDLE_INVALID
                  && res.materialRegister({ .shader = Id::TexturedLit, .normalMap = tex, .normalStrength = INFINITY }) == Assets::MATERIAL_HANDLE_INVALID,
                  "material s cizi normalovou mapou nebo nekonecnou silou se odmitne");
            check(res.materialRegister({ .shader = Id::TexturedLit, .normalMap = tex, .parallaxDepth = -0.1f }) == Assets::MATERIAL_HANDLE_INVALID
                  && res.materialRegister({ .shader = Id::TexturedLit, .normalMap = tex, .parallaxDepth = NAN }) == Assets::MATERIAL_HANDLE_INVALID
                  && res.materialRegister({ .shader = Id::TexturedLit, .normalMap = tex, .parallaxDepth = 0.02f }) != Assets::MATERIAL_HANDLE_INVALID,
                  "material se zapornou nebo neplatnou hloubkou povrchu se odmitne");
            const auto displaced = [&](float amount, Assets::TextureHandle map, float tile)
            {
                return res.materialIsValid(res.materialRegister({ .displacement = amount, .displacementMap = map, .displacementTile = tile }));
            };
            const Assets::TextureHandle changing = res.textureRegister({ .width = 1, .height = 1, .pixels = { 0u }, .dynamic = true });
            check(res.textureIsValid(changing) && !displaced(0.5f, changing, 2.0f), "dynamicka mapa vysek se odmitne");
            check(displaced(0.5f, tex, 2.0f) && !displaced(-0.5f, tex, 2.0f) && !displaced(NAN, tex, 2.0f)
                  && !displaced(0.5f, tex, 0.0f) && !displaced(0.5f, tex, INFINITY) && !displaced(0.5f, tex, 1e-40f) && !displaced(0.5f, Assets::TextureHandle{ 40, 0 }, 2.0f),
                  "material se zapornym posunutim, nulovym opakovanim nebo cizi mapou vysek se odmitne");
            using Measured = Assets::Material::MeasuredSurface;
            const auto accepted = [&](const Measured& measured)
            {
                return res.materialIsValid(res.materialRegister({ .measured = measured }));
            };
            const auto sized = [&](float heightRange, float x, float width, float depth)
            {
                return accepted({ .map = tex, .heightRange = heightRange, .x = x, .z = -7.0f, .width = width, .depth = depth });
            };
            check(sized(3.0f, -5.0f, 10.0f, 20.0f) && !sized(3.0f, -5.0f, 0.0f, 20.0f) && !sized(3.0f, -5.0f, 10.0f, 0.0f)
                  && !sized(3.0f, -5.0f, -10.0f, 20.0f) && !sized(3.0f, -5.0f, INFINITY, 20.0f) && !sized(3.0f, NAN, 10.0f, 20.0f)
                  && !sized(3.0f, -5.0f, 10.0f, -20.0f)
                  && !accepted({ .map = tex, .heightRange = 3.0f, .z = NAN, .width = 10.0f, .depth = 20.0f })
                  && !sized(0.0f, -5.0f, 10.0f, 20.0f) && !sized(-3.0f, -5.0f, 10.0f, 20.0f),
                  "namereny povrch chce konecny obdelnik s kladnymi stranami a kladny rozsah");
            check(!accepted({ .heightRange = 3.0f, .width = 10.0f, .depth = 20.0f })
                  && !accepted({ .map = changing, .heightRange = 3.0f, .width = 10.0f, .depth = 20.0f }),
                  "namereny povrch chce platnou mapu, ktera se nemeni");
            check(res.materialRegister({ .shader = Id::TexturedLit, .specular = NAN }) == Assets::MATERIAL_HANDLE_INVALID
                  && res.materialRegister({ .shader = Id::TexturedLit, .shininess = INFINITY }) == Assets::MATERIAL_HANDLE_INVALID,
                  "material s nekonecnym odleskem se odmitne");
            check(res.materialRegister({ .shader = Id::Solid, .softDistance = -0.5f }) == Assets::MATERIAL_HANDLE_INVALID
                  && res.materialRegister({ .shader = Id::Solid, .softDistance = NAN }) == Assets::MATERIAL_HANDLE_INVALID
                  && res.materialRegister({ .shader = Id::Solid, .softDistance = INFINITY }) == Assets::MATERIAL_HANDLE_INVALID
                  && res.materialRegister({ .shader = Id::Solid, .softDistance = 1.5f }) != Assets::MATERIAL_HANDLE_INVALID,
                  "material se zapornym nebo nekonecnym mekkym okrajem se odmitne");
            const auto distorts = [&](float distortion)
            {
                return res.materialRegister({ .shader = Id::TexturedLitColored, .blend = true, .distortion = distortion })
                    != Assets::MATERIAL_HANDLE_INVALID;
            };
            check(distorts(0.0f) && distorts(0.5f) && !distorts(-0.5f) && !distorts(NAN) && !distorts(INFINITY),
                "material se zapornym nebo nekonecnym zkreslenim se odmitne");
            const auto ripples = [&](float scale)
            {
                return res.materialRegister({ .shader = Id::TexturedLitColored, .secondNormalScale = scale }) != Assets::MATERIAL_HANDLE_INVALID;
            };
            check(ripples(0.0f) && ripples(1.7f) && !ripples(-1.0f) && !ripples(NAN) && !ripples(INFINITY),
                "material se zapornym nebo nekonecnym meritkem druhe vrstvy se odmitne");
            const auto fades = [&](float start, float end)
            {
                return res.materialRegister({ .shader = Id::Solid, .nearFadeStart = start, .nearFadeEnd = end })
                    != Assets::MATERIAL_HANDLE_INVALID;
            };
            check(fades(0.0f, 0.0f) && fades(1.0f, 0.0f) && fades(2.0f, 0.5f), "material se ztracenim u kamery se prijme");
            check(!fades(0.0f, 0.5f) && !fades(1.0f, 1.0f) && !fades(1.0f, 2.0f) && !fades(1.0f, -0.5f)
                && !fades(-1.0f, -2.0f) && !fades(NAN, 0.0f) && !fades(1.0f, NAN) && !fades(INFINITY, 0.0f),
                "material s neplatnym ztracenim u kamery se odmitne");
            check(res.materialRegister({ Id::Count }) == Assets::MATERIAL_HANDLE_INVALID
                  && res.materialRegister({ static_cast<Id>(200) }) == Assets::MATERIAL_HANDLE_INVALID
                  && res.materialRegister({ Id::Textured, Assets::TextureHandle{ 40, 0 } }) == Assets::MATERIAL_HANDLE_INVALID,
                "material: shader mimo vycet ani cizi textura se nezaregistruji");
            check(takeErrors("neplatny material") == 1, "material: neplatny material se nahlasi jednou");
        }
        {
            drainLog();
            Assets::ResourceManager res;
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

namespace GLibppTests
{

    void runContractTests()
    {
        section("Chyby programatora: vypinac assertu");
        testSwitch();
        section("Chyby programatora: uloziste assetu");
        testResourceManager();
    }

}
