// Ulozeni snimku (backlog Funkce-48): prevod hloubky na obrazek
// (Render::Screenshot), jmeno souboru a slozka (Host::ScreenshotSaver) a zapis
// PNG (Platform::ImageSaverWin32). Cteni z backendu zkousi BackendScenes.h,
// klavesu F9 test_host_run.cpp.

#include "BackendScenes.h"
#include "ReferenceImage.h"
#include "TestRunner.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "DrawCommand.h"
#include "ImageLoaderWin32.h"
#include "ImageSaverWin32.h"
#include "Mtx4.h"
#include "Screenshot.h"
#include "ScreenshotSaver.h"
#include "SplitView.h"
#include "Utf8Path.h"

using namespace GLibpp;
using GLibppTests::check;

namespace ScreenshotTest
{

    // hloubka 0..1 bodu ve vzdalenosti distance pred kamerou, spoctena projekci
    float depthAt(const Mtx4& projection, float distance)
    {
        const Vec4 p = projection * Vec4(0.0f, 0.0f, -distance, 1.0f);
        return p.z / p.w * 0.5f + 0.5f;
    }

    void testRange()
    {
        const Mtx4 projection = Mtx4::Perspective(1.0f, 1.5f, 0.25f, 4000.0f);
        const Render::DepthRange range = Render::depthRangeOf(projection);
        check(std::fabs(range.nearZ - 0.25f) < 1e-3f && std::fabs(range.farZ - 4000.0f) < 40.0f, "snimek: z projekce vyjde near a far");
        bool exact = true;
        for (const float distance : { 0.3f, 2.0f, 10.0f, 50.0f })
        {
            exact = exact && std::fabs(range.distance(depthAt(projection, distance)) / distance - 1.0f) < 0.01f;
        }
        check(exact, "snimek: z hloubky vyjde vzdalenost");
        check(!Render::depthRangeOf(Mtx4::Identity()).valid(), "snimek: jina nez perspektivni projekce rozsah nema");

        // prvni kresleni do hloubky okna rozhoduje; zrcatko pred nim i panel po nem ne
        const Render::TargetHandle window{ 1, 1 }, mirror{ 2, 1 };
        const Assets::MeshInstance mesh;
        Render::DrawList list(16);
        list.setDepthbuffer(mirror);
        list.setProjection(Mtx4::Perspective(1.0f, 1.0f, 1.0f, 20.0f));
        list.drawMesh(Mtx4::Identity(), mesh);
        list.setDepthbuffer(window);
        list.setProjection(Mtx4::Perspective(1.0f, 1.0f, 2.0f, 50.0f));
        list.drawMesh(Mtx4::Identity(), mesh);
        list.setProjection(Mtx4::Perspective(1.0f, 1.0f, 3.0f, 90.0f));
        list.drawMesh(Mtx4::Identity(), mesh);
        const Render::DepthRange found = Render::depthRangeOf(list.begin(), list.end(), window);
        check(std::fabs(found.nearZ - 2.0f) < 0.01f && std::fabs(found.farZ - 50.0f) < 0.1f, "snimek: plati projekce prvniho kresleni do okna");
        check(!Render::depthRangeOf(list.begin(), list.end(), Render::TargetHandle{ 9, 1 }).valid(), "snimek: bez kresleni do okna rozsah neni");
    }

    void testDepthImage()
    {
        const Mtx4 projection = Mtx4::Perspective(1.0f, 1.0f, 1.0f, 100.0f);
        Render::TargetCopy depth;
        depth.width = 2;
        depth.height = 2;
        depth.depth = { 0.0f, depthAt(projection, 10.0f), 1.0f, depthAt(projection, 31.6228f) };
        const Render::GrayImage image = Render::depthToImage(depth, Render::depthRangeOf(projection));
        const auto is = [](int value, int expected) { return std::abs(value - expected) <= 30; };
        // 10 m je u near 1 a far 100 v pulce logaritmicke stupnice, 31,6 m ve trech ctvrtinach
        check(image.width == 2 && image.height == 2 && image.pixels.size() == 4 && image.pixels[0] == 65535 && is(image.pixels[1], 32768)
                  && image.pixels[2] <= 30 && is(image.pixels[3], 16384),
              "snimek: hloubka jako seda, near bila, far cerna, stupnice logaritmicka");
        const Render::GrayImage plain = Render::depthToImage(depth, {});
        check(plain.pixels[0] == 65535 && plain.pixels[2] == 0, "snimek: bez rozsahu je seda primo z hloubky");
    }

    void testShadowImage()
    {
        Render::TargetCopy map;
        map.width = 4;
        map.height = 1;
        map.depth = { 0.40f, 0.45f, 0.50f, 1.0f };
        const std::vector<uint16_t> p = Render::shadowMapToImage(map).pixels;
        check(p.size() == 4 && p[0] == 65535 && p[0] > p[1] && p[1] > p[2] && p[2] > 5000 && p[3] == 0,
              "snimek: mapa stinu od bile (nejbliz svetlu) po sedou, prazdno cerne");
        map.depth = { 1.0f, 1.0f, 1.0f, 1.0f };
        check(Render::shadowMapToImage(map).pixels == std::vector<uint16_t>(4, 0), "snimek: prazdna mapa stinu je cerna");
    }

    void testFiles()
    {
        const std::filesystem::path root = GLibppTests::detail::repoRoot() / "work" / L"test-sn\u00edmek";
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
        std::tm when{};
        when.tm_year = 126;
        when.tm_mon = 0;
        when.tm_mday = 5;
        when.tm_hour = 7;
        when.tm_min = 8;
        when.tm_sec = 9;
        const std::filesystem::path first = Host::screenshotPath(root, when);
        check(first == root / "20260105" / "070809", "snimek: slozka podle dne, jmeno podle casu");
        std::filesystem::create_directories(first.parent_path());
        const std::filesystem::path color = first.parent_path() / "070809_barva.png", gray = first.parent_path() / "070809_hloubka.png";

        const std::vector<uint32_t> pixels{ 0xFF102030u, 0x00FFFFFFu, 0xFF000000u, 0xFFFF0000u, 0xFF00FF00u, 0xFF0000FFu };
        Platform::ImageSaverWin32::Save(color, 3, 2, pixels.data());
        const Assets::TextureData read = Platform::ImageLoaderWin32::Load(Core::pathToUtf8(color));
        bool same = read.width == 3 && read.height == 2;
        for (size_t i = 0; i < pixels.size() && same; ++i)
        {
            same = read.pixels[i] == (pixels[i] | 0xFF000000u);
        }
        check(same, "snimek: barevne PNG se precte stejne, bez pruhlednosti");
        check(Host::screenshotPath(root, when).filename() == "070809_2", "snimek: druhy snimek v teze sekunde prvni neprepise");

        const std::vector<uint16_t> grays{ 0, 65535, 32896, 257 };
        Platform::ImageSaverWin32::Save(gray, 2, 2, grays.data());
        std::ifstream in(gray, std::ios::binary);
        std::vector<char> head(26);
        in.read(head.data(), 26);
        // IHDR: sirka, vyska, bitu na kanal, druh 0 = seda
        check(in.good() && head[19] == 2 && head[23] == 2 && head[24] == 16 && head[25] == 0, "snimek: hloubka je PNG se 16 bity sede");
        in.close();
        const Assets::TextureData grayRead = Platform::ImageLoaderWin32::Load(Core::pathToUtf8(gray));
        check(grayRead.pixels.size() == 4 && (grayRead.pixels[0] & 0xFF) == 0 && (grayRead.pixels[1] & 0xFF) == 255, "snimek: seda ma spravne poradi bajtu i radku");

        bool failed = false;
        try
        {
            Platform::ImageSaverWin32::Save(root / "neni" / "a.png", 2, 2, grays.data());
        }
        catch (const std::runtime_error&)
        {
            failed = true;
        }
        check(failed, "snimek: neexistujici slozka vyhodi");

        // relativni slozka: prvni misto, kde uz je jeji prvni cast
        std::filesystem::create_directories(root / "b" / "work");
        const std::vector<std::filesystem::path> places{ root / "a", root / "b", root };
        check(Host::screenshotFolder("work/screens", places, root / "exe") == root / "b" / "work/screens", "snimek: slozka se najde podle existujici work");
        check(Host::screenshotFolder("jina/screens", places, root / "exe") == root / "exe" / "jina/screens", "snimek: jinak je u exe");
        check(Host::screenshotFolder(root, places, root / "exe") == root, "snimek: absolutni slozka plati, jak je");
        std::filesystem::remove_all(root, ignored);
    }

    // zapis, ktery trva, dokud ho test nepusti (nejdyl 2 s)
    struct SlowPlatform
    {
        static inline std::atomic<bool> release{ false };
        static inline std::atomic<int> colors{ 0 };

        static void setThreadPriority(Host::ThreadPriority) {}

        static void saveImage(const std::filesystem::path&, uint32_t, uint32_t, const uint32_t*)
        {
            ++colors;
            for (int i = 0; i < 200 && !release; ++i)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
        }

        static void saveImage(const std::filesystem::path&, uint32_t, uint32_t, const uint16_t*) {}
    };

    void testBusy()
    {
        const auto shot = []
        {
            Render::Screenshot s;
            s.color.width = s.color.height = 1;
            s.color.color = { 0xFFFFFFFFu };
            return s;
        };
        const std::filesystem::path root = GLibppTests::detail::repoRoot() / "work" / "test-snimek-fronta";
        {
            Host::ScreenshotSaver<SlowPlatform> saver(root);
            const auto start = std::chrono::steady_clock::now();
            saver.save(shot());
            saver.save(shot());
            const bool quick = std::chrono::steady_clock::now() - start < std::chrono::seconds(1);
            SlowPlatform::release = true;
            check(quick, "snimek: behem zapisu dalsi snimek neceka");
        }
        check(SlowPlatform::colors == 1, "snimek: behem zapisu se dalsi odmitne a konec na rozepsany pocka");
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
    }

    void testSplitLayout()
    {
        const auto inside = [](const Render::Viewport& in, const Render::Viewport& out)
        {
            return in.width > 0 && in.height > 0 && in.x >= out.x && in.y >= out.y && in.x + in.width <= out.x + out.width && in.y + in.height <= out.y + out.height;
        };
        bool covers = true, fits = true, shape = true;
        for (const auto& [w, h] : { std::pair{ 1280u, 720u }, std::pair{ 1001u, 777u }, std::pair{ 128u, 128u }, std::pair{ 300u, 2000u }, std::pair{ 3840u, 200u } })
        {
            const Render::SplitView v = Render::SplitView::layout(w, h, 4096);
            const Render::Viewport whole{ 0, 0, w, h }, &a = v.depth.area, &b = v.shadows.area;
            covers = covers && v.main.width + a.width == w && v.main.height == h && a.x == v.main.width && b.x == a.x && b.width == a.width
                && a.y == 0 && b.y == a.height && a.height + b.height == h && v.main.width >= 3 * a.width - 3;
            fits = fits && inside(v.main, whole) && inside(v.depth.image, a) && inside(v.shadows.image, b);
            const float wide = v.main.computeAspectRatio(), panel = v.depth.image.computeAspectRatio();
            shape = shape && std::fabs(panel / wide - 1.0f) < 0.1f && v.shadows.image.width == v.shadows.image.height
                && v.depth.source.width == v.main.width && v.shadows.source.width == 4096;
        }
        check(covers, "rozdeleny pohled: hlavni pohled a dva panely pokryji cele okno");
        check(fits, "rozdeleny pohled: obrazky lezi ve svych panelech");
        check(shape, "rozdeleny pohled: obrazky nejsou zkreslene");
        check(Render::SplitView::layout(1280, 720, 0).shadows.image.width == 0, "rozdeleny pohled: bez mapy stinu je jeji panel prazdny");
        bool three = true;
        for (const auto& [w, h] : { std::pair{ 1280u, 720u }, std::pair{ 1001u, 777u }, std::pair{ 128u, 128u }, std::pair{ 3840u, 200u } })
        {
            const Render::SplitView v = Render::SplitView::layout(w, h, 4096, { 0, 0, 3072, 1536 });
            const Render::Viewport &a = v.shadows.area, &b = v.pointShadows.area;
            three = three && a.y == v.depth.area.height && b.y == a.y + a.height && b.y + b.height == h && b.x == a.x && b.width == a.width
                && inside(v.shadows.image, a) && inside(v.pointShadows.image, b) && std::abs(int(v.pointShadows.image.width) - 2 * int(v.pointShadows.image.height)) <= 2 && v.pointShadows.source.width == 3072;
        }
        check(three && Render::SplitView::layout(1280, 720, 4096).pointShadows.area.height == 0, "rozdeleny pohled: s mapou bodovych svetel tri panely pod sebou");
        check(!Render::SplitView::possible(127, 500) && !Render::SplitView::possible(500, 127) && Render::SplitView::possible(128, 128), "rozdeleny pohled: maly obraz se nedeli");
    }

    // jeden stisk F9 = jedna zadost; po ztrate fokusu plati dalsi stisk, i kdyz pusteni neprislo
    void testKey()
    {
        Input::InputState input;
        Core::RunState running;
        Core::AtomicMailbox<Render::ResizeRequest> resize;
        std::atomic<bool> request{ false }, split{ false };
        int fullscreenToggles = 0;
        Host::WindowEvents events(input, running, resize, request, split, [&fullscreenToggles]() { ++fullscreenToggles; });
        events.key(Input::KEY_F, true);
        check(!request, "snimek: jina klavesa o nej nezada");
        events.key(Input::KEY_F9, true);
        const bool first = request.exchange(false);
        events.key(Input::KEY_F9, true);
        const bool repeated = request.exchange(false);
        events.key(Input::KEY_F9, false);
        events.key(Input::KEY_F9, true);
        const bool second = request.exchange(false);
        events.focusLost();
        events.key(Input::KEY_F9, true);
        check(first && !repeated && second && request, "snimek: stisk F9 zada jednou, i po ztrate fokusu");

        const bool before = split;
        events.key(Input::KEY_F8, true);
        events.key(Input::KEY_F8, true);
        const bool on = split;
        events.focusLost();
        events.key(Input::KEY_F8, true);
        const bool off = !split;
        events.key(Input::KEY_F8, false);
        check(!before && on && off && !split, "rozdeleny pohled: stisk F8 zapne, dalsi vypne, drzeni nic");

        check(fullscreenToggles == 0, "cela obrazovka: jine klavesy ji neprepinaji");
        events.key(Input::KEY_F11, true);
        events.key(Input::KEY_F11, true);
        check(fullscreenToggles == 1, "cela obrazovka: drzena F11 prepne jednou");
        events.focusLost();
        events.key(Input::KEY_F11, true);
        check(fullscreenToggles == 2, "cela obrazovka: po ztrate fokusu plati dalsi stisk F11");
    }
}

namespace GLibppTests
{

    void runScreenshotTests()
    {
        section("Ulozeni snimku");
        ScreenshotTest::testRange();
        ScreenshotTest::testDepthImage();
        ScreenshotTest::testShadowImage();
        ScreenshotTest::testFiles();
        ScreenshotTest::testBusy();
        ScreenshotTest::testKey();
        BackendScenes::testTargetRead<GLibpp::Render::GuardedBackendDIB>();
        section("Rozdeleny pohled");
        ScreenshotTest::testSplitLayout();
        BackendScenes::testDepthPanel<GLibpp::Render::GuardedBackendDIB>();
        section("Rub ploch");
        BackendScenes::testCullBack<GLibpp::Render::GuardedBackendDIB>();
    }

}
