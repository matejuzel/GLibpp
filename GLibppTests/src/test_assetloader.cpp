// Nacitani assetu ze souboru (Assets::AssetLoader, backlog Registr-5).
//
// 1) Kde se hleda slozka s daty: poradi prohledavanych slozek a findDirectory
//    (prvni, ktera ma i znacku; absolutni; nenalezena rekne vsechna mista).
// 2) Koren: relativni cesty podle nej, absolutni beze zmeny, exists jen soubor.
// 3) mesh a texture: tentyz soubor = tentyz handle a jedno cteni, i kdyz je
//    cesta zapsana jinak; po chybe se nic nezaregistruje a cte se znovu.
// 4) DemoGame::setup se skutecnymi daty z repa a skutecnym dekoderem - cesta,
//    kterou jinak projde jen spustene demo.
//
// Soubory testu vznikaji ve work/test-assety.

#include "TestRunner.h"
#include "ReferenceImage.h"

#include "AssetLoader.h"
#include "DemoGame.h"
#include "ExecutableDirWin32.h"
#include "ImageLoaderWin32.h"
#include "ImageSaverWin32.h"
#include "ResourceManager.h"
#include "SceneReader.h"
#include "Utf8Path.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <atomic>
#include <mutex>
#include <string>
#include <system_error>
#include <vector>

using namespace GLibpp;
using GLibppTests::check;
using Assets::AssetLoader;

namespace
{

    namespace fs = std::filesystem;

    const char* const kTriangle = "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";

    void write(const fs::path& file, const std::string& text)
    {
        fs::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary) << text;
    }

    // Cista slozka testu: a/data (bez znacky), b/data a c/data se znackou.
    fs::path prepareFiles()
    {
        const fs::path dir = GLibppTests::detail::repoRoot() / "work" / "test-assety";
        std::error_code ignored;   // zamceny soubor z minuleho behu nema shodit vsechny testy
        fs::remove_all(dir, ignored);
        write(dir / "a" / "data" / "jine.txt", "");
        write(dir / "b" / "data" / "scena.txt", "");
        write(dir / "b" / "data" / "sub" / "m.obj", kTriangle);
        write(dir / "b" / "data" / "sub" / "n.obj", kTriangle);
        write(dir / "b" / "data" / "vadny.obj", "f 1 2 3\n");
        write(dir / "c" / "data" / "scena.txt", "");
        return dir;
    }

    std::string utf8(const fs::path& p)
    {
        return Core::pathToUtf8(p);
    }

    // Dekoder bez disku: pocita volani, pamatuje si cestu, umi selhat.
    struct FakeImages
    {
        int calls = 0;
        std::string lastPath;
        bool fail = false;

        AssetLoader::ImageLoad load()
        {
            return [this](const std::string& path)
            {
                ++calls;
                lastPath = path;
                if (fail)
                {
                    throw std::runtime_error("vadny obrazek: " + path);
                }
                Assets::TextureData t;
                t.width = t.height = 1;
                t.pixels = { 0xFF112233u };
                return t;
            };
        }
    };

    template <typename F>
    std::string messageOf(F&& f)
    {
        try
        {
            f();
        }
        catch (const std::runtime_error& e)
        {
            return e.what();
        }
        return {};
    }

    size_t meshCount(const Assets::ResourceManager& resources)
    {
        size_t n = 0;
        resources.meshForEach([&n](Assets::MeshHandle, const Geometry::MeshData&) { ++n; });
        return n;
    }

    void testSearchDirectories()
    {
        const auto dirs = AssetLoader::defaultSearchDirectories("C:/repo/GLibpp", "C:/repo/x64/Debug");
        const std::vector<fs::path> expected{ "C:/repo/GLibpp", "C:/repo", "C:/repo/x64/Debug", "C:/repo/x64", "C:/" };
        check(dirs == expected, "nacitani: hleda se v pracovni slozce, nad ni, u exe a tri slozky nad nim; kazda jednou");

        const auto noExe = AssetLoader::defaultSearchDirectories("C:/repo", {});
        check(noExe == std::vector<fs::path>{ "C:/repo", "C:/" }, "nacitani: bez slozky exe zbude pracovni slozka a nadrazena");

        check(fs::exists(Platform::executableDirectory() / "GLibppTests.exe"), "nacitani: slozka exe je ta, kde program lezi");
    }

    void testFindDirectory(const fs::path& dir)
    {
        Assets::ResourceManager resources;
        AssetLoader loader(resources, {}, { dir / "a", dir / "b", dir / "c" });

        check(loader.findDirectory("data", "scena.txt") == utf8(dir / "b" / "data"),
            "nacitani: slozka bez znacky se preskoci a plati prvni, ktera ji ma");
        check(loader.findDirectory("data", "") == utf8(dir / "a" / "data"), "nacitani: bez znacky staci, ze slozka existuje");
        check(loader.findDirectory(utf8(dir / "c" / "data"), "scena.txt") == utf8(dir / "c" / "data"),
            "nacitani: absolutni slozka se vezme, jak je");

        const std::string missing = messageOf([&] { (void)loader.findDirectory("data", "neni.txt"); });
        check(missing.find("neni.txt") != std::string::npos
            && missing.find(utf8(dir / "a" / "data")) != std::string::npos
            && missing.find(utf8(dir / "c" / "data")) != std::string::npos,
            "nacitani: nenalezena slozka vyhodi vyjimku se znackou a vsemi prohledanymi misty");
        check(!messageOf([&] { (void)loader.findDirectory(utf8(dir / "a" / "data"), "scena.txt"); }).empty(),
            "nacitani: absolutni slozka bez znacky se odmitne");
    }

    void testRoot(const fs::path& dir)
    {
        Assets::ResourceManager resources;
        AssetLoader loader(resources, {}, { dir / "a", dir / "b" });
        check(loader.path("x.txt") == utf8(dir / "a" / "x.txt"), "nacitani: pred setRoot je korenem prvni prohledavana slozka");

        loader.setRoot("data", "scena.txt");
        check(loader.path("sub/m.obj") == utf8(dir / "b" / "data" / "sub" / "m.obj"), "nacitani: path je cela cesta od korene");
        const std::string absolute = utf8(dir / "c" / "data" / "scena.txt");
        check(loader.path(absolute) == absolute, "nacitani: absolutni cesta se ke koreni nepridava");
        check(loader.exists("sub/m.obj") && !loader.exists("sub/x.obj") && !loader.exists("sub"),
            "nacitani: exists rozlisi soubor, chybejici soubor a slozku");

        check(!messageOf([&] { loader.setRoot("data", "neni.txt"); }).empty() && loader.exists("sub/m.obj"),
            "nacitani: nepovedeny setRoot vyhodi vyjimku a koren zustane puvodni");
    }

    void testMesh(const fs::path& dir)
    {
        Assets::ResourceManager resources;
        AssetLoader loader(resources, {}, { dir / "b" });
        loader.setRoot("data", "scena.txt");

        const Assets::MeshHandle m = loader.mesh("sub/m.obj");
        check(resources.meshIsValid(m) && resources.meshGet(m).positions.size() == 3, "nacitani: mesh se nacte a zaregistruje");
        check(loader.mesh("sub/../sub\\m.obj") == m && loader.mesh(utf8(dir / "b" / "data" / "sub" / "m.obj")) == m && meshCount(resources) == 1,
            "nacitani: tentyz soubor (i jinak zapsany) vrati tentyz mesh a nezaregistruje dalsi");
        check(loader.mesh("sub/n.obj") != m, "nacitani: jiny soubor je jiny mesh");
        {
            Assets::ResourceManager own;
            AssetLoader centered(own, {}, { dir / "b" / "data" });
            const Assets::MeshHandle plain = centered.mesh("sub/m.obj");
            const auto first = centered.centeredMesh("sub/m.obj");
            const auto again = centered.centeredMesh("sub/m.obj");
            const Vec4 was = own.meshGet(plain).positions.front();
            const Vec4 now = own.meshGet(first.mesh).positions.front();
            check(first.mesh != plain && first.mesh == again.mesh && first.center.x == again.center.x,
                "nacitani: vystredeny mesh je jiny nez puvodni a nacte se jednou");
            check(now.x + first.center.x == was.x && now.y + first.center.y == was.y && now.z + first.center.z == was.z,
                "nacitani: vystredeny mesh posunuty o center lezi, kde puvodni");
        }

        const std::string missing = messageOf([&] { (void)loader.mesh("sub/neni.obj"); });
        const std::string broken = messageOf([&] { (void)loader.mesh("vadny.obj"); });
        check(missing.find(utf8(dir / "b" / "data" / "sub" / "neni.obj")) != std::string::npos
            && broken.find(utf8(dir / "b" / "data" / "vadny.obj")) != std::string::npos && meshCount(resources) == 2,
            "nacitani: chybejici i vadny model hlasi celou cestu a nic nezaregistruji");
    }

    void testTexture(const fs::path& dir)
    {
        Assets::ResourceManager resources;
        FakeImages images;
        AssetLoader loader(resources, images.load(), { dir / "b" });
        loader.setRoot("data", "scena.txt");

        images.fail = true;
        check(!messageOf([&] { (void)loader.texture("a.png"); }).empty(), "nacitani: chyba dekoderu projde ven");
        images.fail = false;

        const Assets::TextureHandle a = loader.texture("a.png");
        check(resources.textureIsValid(a) && images.calls == 2, "nacitani: po chybe se obrazek cte znovu");
        check(images.lastPath == utf8(dir / "b" / "data" / "a.png"), "nacitani: dekoder dostane celou cestu");
        check(loader.texture("./a.png") == a && images.calls == 2, "nacitani: tataz textura se nacte jen jednou");

        const Assets::TextureHandle bumps = loader.normalMapFromHeight("a.png", 0.1f);
        check(bumps != a && resources.textureIsValid(bumps) && images.calls == 3 && loader.normalMapFromHeight("a.png", 0.1f) == bumps && images.calls == 3
            && loader.normalMapFromHeight("a.png", 0.2f) != bumps, "nacitani: normalova mapa se vyrobi jednou pro soubor a hloubku");

        // diakritika v ceste (UTF-8, Chyba-11): "\u017elut\u00e1.png"
        const std::string accented = "\xC5\xBElut\xC3\xA1.png";
        const Assets::TextureHandle b = loader.texture(accented);
        check(b != a && images.lastPath == utf8(dir / "b" / "data") + "\\" + accented, "nacitani: cesta s diakritikou zustane v UTF-8");
    }

    // soubory prectene dopredu: totez, jen driv
    void testPrepare(const fs::path& dir)
    {
        for (const uint32_t threads : { 1u, 4u })
        {
            GLibpp::Core::TaskSystem tasks(threads);
            Assets::ResourceManager resources;
            std::mutex mutex;
            std::vector<std::string> read;
            bool fail = false;
            const auto image = [&](const std::string& path)
            {
                std::lock_guard lock(mutex);
                read.push_back(path);
                if (fail)
                {
                    throw std::runtime_error("vadny obrazek: " + path);
                }
                Assets::TextureData t;
                t.width = 1;
                t.height = 1;
                t.pixels = { path.ends_with("a.png") ? 0xFF0000AAu : 0xFF0000BBu };
                return t;
            };
            AssetLoader loader(resources, image, { dir / "b" });
            loader.setRoot("data", "scena.txt");
            const std::string label = " (vlaken " + std::to_string(threads) + ")";

            const std::string none = messageOf([&]
            {
                loader.prepare({ "sub/m.obj", "sub/neni.obj", "vadny.obj" }, { "a.png", "./a.png", "b.png" }, tasks);
            });
            check(none.empty() && meshCount(resources) == 0, "nacitani dopredu: nic neregistruje a vadny soubor preskoci" + label);
            check(read.size() == 2, "nacitani dopredu: tentyz obrazek cte jednou" + label);

            const Assets::TextureHandle b = loader.texture("b.png");
            const Assets::TextureHandle a = loader.texture("a.png");
            check(read.size() == 2 && resources.textureGet(a).pixels[0] == 0xFF0000AAu && resources.textureGet(b).pixels[0] == 0xFF0000BBu,
                "nacitani dopredu: texture vezme hotova data sveho souboru" + label);
            const Assets::MeshHandle m = loader.mesh("sub/m.obj");
            check(resources.meshIsValid(m) && resources.meshGet(m).positions.size() == 3, "nacitani dopredu: mesh je cely" + label);
            check(messageOf([&] { (void)loader.mesh("sub/neni.obj"); }).find("neni.obj") != std::string::npos,
                "nacitani dopredu: chybejici soubor ohlasi az ten, kdo ho chce" + label);

            loader.prepare({}, { "a.png" }, tasks);
            check(read.size() == 2, "nacitani dopredu: zaregistrovany soubor se uz necte" + label);

            fail = true;
            loader.prepare({}, { "c.png" }, tasks);
            fail = false;
            check(resources.textureIsValid(loader.texture("c.png")) && read.size() == 4,
                "nacitani dopredu: co se neprecetlo, zkusi se znovu" + label);

            loader.prepare({}, { "vysky.png" }, tasks);
            check(resources.textureIsValid(loader.normalMapFromHeight("vysky.png", 0.1f)) && read.size() == 5,
                "nacitani dopredu: normalova mapa pouzije hotovy obrazek" + label);
            check(resources.textureIsValid(loader.normalMapFromHeight("vysky.png", 0.2f)) && read.size() == 6,
                "nacitani dopredu: hotova data se vydaji jednou, dalsi zajemce cte znovu" + label);
        }
    }

    // skutecny dekoder z vice vlaken naraz
    void testDecoderOnThreads(const fs::path& dir)
    {
        constexpr uint32_t kSide = 48;
        constexpr size_t kImages = 8;
        std::vector<std::string> files;
        for (size_t i = 0; i < kImages; ++i)
        {
            const fs::path file = dir / ("soubezne" + std::to_string(i) + ".png");
            const std::vector<uint32_t> pixels(size_t(kSide) * kSide, 0xFF102030u + uint32_t(i));
            Platform::ImageSaverWin32::Save(file, kSide, kSide, pixels.data());
            files.push_back(utf8(file));
        }
        GLibpp::Core::TaskSystem tasks(8);
        std::atomic<int> good{ 0 };
        constexpr size_t kLoads = 400;
        tasks.parallelFor(kLoads, 1, [&](size_t begin, size_t end)
        {
            for (size_t i = begin; i < end; ++i)
            {
                const Assets::TextureData image = Platform::ImageLoaderWin32::Load(files[i % kImages]);
                const std::vector<uint32_t> expected(size_t(kSide) * kSide, 0xFF102030u + uint32_t(i % kImages));
                if (image.width == kSide && image.pixels == expected)
                {
                    ++good;
                }
            }
        });
        check(good == int(kLoads), "nacitani: dekoder obrazku jde volat z vice vlaken naraz");
    }

    void testDemoSetup()
    {
        Assets::ResourceManager resources;
        AssetLoader loader(resources, [](const std::string& path) { return Platform::ImageLoaderWin32::Load(path); },
            { GLibppTests::detail::repoRoot() });
        GLibpp::Core::TaskSystem tasks(1);
        Host::SetupContext context{ resources, 64, 48, loader, tasks };
        DemoGame game;
        game.world = WorldParams::ForScale(8);   // nejvetsi svet: cela scena
        game.panelShader = Assets::FragmentShaderId::Solid;
        game.capturePanelShader = Assets::FragmentShaderId::UvDebug;
        const auto scene = std::make_unique<Scene>();

        game.fogAtStart = FogMode::Ground;
        const std::string error = messageOf([&] { game.setup(context, *scene); });
        check(scene->fog == FogMode::Ground, "demo: zacne s mlhou z nastaveni");
        check(error.empty(), "demo: setup nacte data z repa " + error);
        if (!error.empty())
        {
            return;
        }

        const Vec4 away = scene->followPosition - scene->camera.position;
        check(std::fabs(away.x) + std::fabs(away.y) + std::fabs(away.z) == 0.0f, "demo: sledovani zacina tam, kde kamera po setup stoji");

        const DemoGame::Objects& r = game.objects;

        // materialy (Registr-2): cim se co kresli
        auto materialOf = [&](const Assets::MeshInstance& i) { return resources.materialGet(i.material); };
        const Assets::Material terrain = materialOf(r.gridWave), panel = materialOf(r.texPanel);
        const Assets::Material mirror = materialOf(r.fbPanel), depth = materialOf(r.depthPanel);
        check(resources.textureIsValid(panel.texture) && resources.textureGet(panel.texture).width > 1
            && resources.textureIsValid(terrain.texture) && !(panel.texture == terrain.texture),
            "demo: panel s obrazkem i teren maji svou texturu");
        check(terrain.shader == Assets::FragmentShaderId::TexturedLit && panel.shader == game.panelShader,
            "demo: teren se kresli osvetlenym shaderem, panel s obrazkem shaderem panelu z nastaveni");
        check(mirror.texture == r.fbTexture && mirror.shader == game.capturePanelShader && resources.textureIsValid(r.fbTexture),
            "demo: zrcadlo pouziva texturu zachyceneho obrazu a shader capture panelu z nastaveni");
        check(depth.texture == r.depthTexture && depth.shader == game.capturePanelShader && !(r.depthTexture == r.fbTexture),
            "demo: panel hloubky pouziva texturu zachycene hloubky a shader capture panelu z nastaveni");
        check(materialOf(r.fbPanelFrame).wireframe && !mirror.wireframe && !terrain.wireframe,
            "demo: ram zrcadla je drateny, panely a teren plne");
        bool drawable = true;
        for (const Assets::MeshInstance& i : { r.gridWave, r.icosphere, r.icrBeam, r.texPanel,
                                               r.fbPanel, r.depthPanel, r.fbPanelFrame })
        {
            drawable = drawable && resources.meshIsValid(i.mesh);
        }
        check(drawable, "demo: kazdy objekt ma mesh z uloziste");

        // auto: model musi sedet s rozmery, podle kterych jezdi (Car.h) - jinak
        // by se kolo valilo jinou rychlosti, nez jede auto, nebo by nesedelo
        // v podbehu
        {
            const Car car;
            const auto& p = car.model.params;
            const auto close = [](float a, float b) { return std::fabs(a - b) < 2e-3f; };

            float radius = 0.0f, base = 0.0f, track = 0.0f;
            std::ifstream file(Core::pathFromUtf8(loader.findDirectory("data", "models/auto-lak.obj") + "/models/auto-lak.obj"));
            for (std::string line; std::getline(file, line) && line.starts_with('#');)
            {
                (void)sscanf_s(line.c_str(), "# kola: polomer %f rozvor %f rozchod %f", &radius, &base, &track);
            }
            check(close(radius, p.wheelRadius) && close(base, p.wheelBase) && close(track, p.wheelTrack),
                "demo: polomer kola, rozvor a rozchod jsou z modelu auta");

            // meze vsech dilu dohromady a prumerne x vrcholu
            struct Bounds
            {
                Vec4 low{ 1e9f, 1e9f, 1e9f, 1.0f }, high{ -1e9f, -1e9f, -1e9f, 1.0f };
                float meanX = 0.0f;
            };
            bool painted = true;
            const auto bounds = [&](const auto& parts)
            {
                Bounds b;
                size_t n = 0;
                for (const Assets::MeshInstance& i : parts)
                {
                    if (!resources.meshIsValid(i.mesh))
                    {
                        painted = false;
                        continue;
                    }
                    painted = painted && resources.materialGet(i.material).shader == Assets::FragmentShaderId::SmoothLambert
                        && !resources.meshGet(i.mesh).normals.empty();
                    for (const Vec4& v : resources.meshGet(i.mesh).positions)
                    {
                        const Vec4 q = i.localTransform * v;
                        b.low = Vec4((std::min)(b.low.x, q.x), (std::min)(b.low.y, q.y), (std::min)(b.low.z, q.z), 1.0f);
                        b.high = Vec4((std::max)(b.high.x, q.x), (std::max)(b.high.y, q.y), (std::max)(b.high.z, q.z), 1.0f);
                        b.meanX += q.x;
                        ++n;
                    }
                }
                b.meanX /= float((std::max)(n, size_t(1)));
                return b;
            };
            const Bounds left = bounds(r.wheelLeft), right = bounds(r.wheelRight), body = bounds(r.carBody);
            check(painted, "demo: dily auta maji mesh s normalami a hladke osvetleni");
            // zjednoduseni site smi obvod kola posunout nejvys o par milimetru
            bool round = true;
            for (const Bounds& w : { left, right })
            {
                for (const float extent : { -w.low.y, w.high.y, -w.low.z, w.high.z })
                {
                    round = round && std::fabs(extent - p.wheelRadius) < 0.01f;
                }
            }
            check(round, "demo: kolo ma stred v pocatku a polomer, se kterym pocita jizda");
            check(left.meanX > 0.01f && right.meanX < -0.01f, "demo: kola maji vnejsi stranu ven, leva i prava");
            check(body.low.y > -p.wheelRadius && body.low.z < -p.wheelRadius && body.high.z > p.wheelBase + p.wheelRadius
                && std::fabs(body.low.x + body.high.x) < 0.01f && body.high.x > p.wheelTrack * 0.5f + left.high.x,
                "demo: karoserie stoji nad zemi, saha pred i za kola a kola z ni netrci");
        }

        // stojici objekty: ze sceny data/auto.json, podle meshe
        check(resources.staticSetIsValid(r.staticObjects), "demo: sloupy, kostel a scenerie jsou zapecena sada");
        if (!resources.staticSetIsValid(r.staticObjects))
        {
            return;
        }
        const Assets::StaticSet& set = resources.staticSetGet(r.staticObjects);
        const Assets::MeshHandle columnMesh = loader.mesh("models/sloup.obj"), churchMesh = loader.mesh("models/kostel.obj");
        size_t columns = 0, churches = 0, others = 0;
        bool plain = true;
        int smoothRuns = 0;
        for (const Assets::StaticSet::Run& run : set.runs)
        {
            size_t n = 0;
            for (uint32_t p = 0; p < run.partCount; ++p)
            {
                n += set.parts[run.firstPart + p].count;
            }
            (run.mesh == columnMesh ? columns : (run.mesh == churchMesh ? churches : others)) += n;
            const Assets::Material material = resources.materialGet(run.material);
            const bool smooth = !resources.meshGet(run.mesh).normals.empty();   // koule scenerie
            smoothRuns += smooth;
            plain = plain && !material.wireframe
                && material.shader == (smooth ? Assets::FragmentShaderId::SmoothLambert : Assets::FragmentShaderId::Lambert);
        }
        check(columns == 80 && churches == 1 && others > 300,
            "demo: ve velkem svete stoji cela alej, kostel a rozesete koule a kvadry ze sceny");
        check(plain && smoothRuns == 1, "demo: stojici objekty se kresli plne osvetlenym Lambertem, koule hladkym");
        check(set.runs.size() == 4, "demo: stojici objekty jsou ctyri davky - sloupy, kostel, koule a kvadry");

        const size_t before = meshCount(resources);
        (void)loader.mesh("models/sloup.obj");
        (void)loader.mesh("models/kostel.obj");
        check(meshCount(resources) == before, "demo: sloup i kostel uz setup nacetl");
    }

    // Vlastnosti povrchu z popisu sceny (SceneDescription.h); cislo mimo meze je chyba.
    void testSceneMaterial(const fs::path& dir)
    {
        const fs::path file = dir / "povrch.json";
        const auto read = [&](const std::string& members)
        {
            write(file, "{ \"version\": 1, \"materials\": { \"skala\": {" + members + "} } }");
            return Assets::readScene(file).materials.at(0);
        };
        const auto refused = [&](const std::string& members)
        {
            try
            {
                read(members);
                return false;
            }
            catch (const std::runtime_error&)
            {
                return true;
            }
        };
        const Assets::SceneMaterial given = read("\"normalMap\": \"n.png\", \"parallax\": 0.25, \"displacement\": 0.5, "
                                                 "\"displacementMap\": \"v.png\", \"displacementTile\": 3");
        check(given.normalMap.ends_with("n.png") && given.parallaxDepth == 0.25f && given.displacement == 0.5f
              && given.displacementMap.ends_with("v.png") && given.displacementTile == 3.0f, "scena: hloubka a posunuti povrchu se prectou");
        const Assets::SceneMaterial plain = read("");
        check(plain.parallaxDepth == 0.0f && plain.displacement == 0.0f && plain.displacementMap.empty() && plain.displacementTile == 1.0f,
            "scena: bez nich je povrch rovny");
        check(refused("\"parallax\": 1.5") && refused("\"parallax\": -0.1") && refused("\"displacement\": -1") && refused("\"displacementTile\": 0"),
            "scena: hloubka, posunuti a opakovani mimo meze se odmitnou");
    }

}

namespace GLibppTests
{

    void runAssetLoaderTests()
    {
        section("Nacitani assetu ze souboru");
        const fs::path dir = prepareFiles();
        testSearchDirectories();
        testFindDirectory(dir);
        testRoot(dir);
        testMesh(dir);
        testTexture(dir);
        testPrepare(dir);
        testDecoderOnThreads(dir);
        testDemoSetup();
        testSceneMaterial(dir);
    }

}
