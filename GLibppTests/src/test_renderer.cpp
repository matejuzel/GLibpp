// Vykreslovaci smycka (Renderer::runLoop) a prezenter bez okna (backlog
// Present-2): Renderer o okne nevi, takze ho jde rozbehnout s prezenterem,
// ktery obrazy jen zapisuje.
//
// Zarizeni v testu nekresli. Kazdy snimek dostane cislo a finishFrame vraci
// obraz s cislem PREDCHOZIHO snimku - stejne zpozdeni jako CUDA (Present-1),
// na kterem je videt, ze smycka pred zmenou rozmeru rozpracovany snimek ukaze.
//
// Co tento test NEHLIDA: cekani na obrazovku (vsync) a skutecne okno.

#define NOMINMAX          // jinak makra min/max z windows.h rozbiji std::min/std::max
#include <windows.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "DeviceBase.h"
#include "DeviceTargetBase.h"
#include "DeviceDIB.h"
#include "Renderer.h"
#include "ResourceManager.h"
#include "PresenterGDI.h"

#include "HeapOps.h"
#include "TestRunner.h"

using namespace GLibpp;
using GLibppTests::check;
using Render::PresentImage;
using Render::RenderTargetDescriptor;

namespace RendererTest {

    // co se delo, v poradi: "ukaz <cislo> <sirka>", "ukaz nic", "rozmer <sirka>"
    std::vector<std::string> events;

    class LateDevice;

    class LateTarget : public Render::DeviceTargetBase<LateDevice> {
    public:
        explicit LateTarget(const RenderTargetDescriptor& d) : DeviceTargetBase(d) {}
    };

    class LateDevice : public Render::DeviceBase<LateDevice, LateTarget> {
        template<typename D, typename T>
        friend class Render::DeviceBase;

        TargetRegistry targets;
        uint32_t frames = 0;        // kolik snimku uz skoncilo
        uint32_t number[2] = {};    // "pixely" obrazu: cislo snimku
        PresentImage held;          // uzavreny, jeste nevydany snimek

    public:
        static constexpr const char* kBackendName = "LATE";

    private:
        TargetHandle targetCreateImpl(const RenderTargetDescriptor& d) { return targets.add(d); }

        TargetHandle targetResizeImpl(TargetHandle h, uint32_t width, uint32_t height)
        {
            RenderTargetDescriptor d = targets.get(h).descriptor;
            d.width = width;
            d.height = height;
            targets.reset(h, d);
            if (!Render::isDepthFormat(d.format)) {
                events.push_back("rozmer " + std::to_string(width));
                held = {};   // obraz zanikl s targetem
            }
            return h;
        }

        Target& targetGetImpl(TargetHandle h) { return targets.get(h); }
        bool targetIsValidImpl(TargetHandle h) const noexcept { return targets.isValid(h); }
        void drawMeshImpl(const Context&, Assets::MeshHandle, const Mtx4&, const Core::Color&, bool) {}
        void drawAxisImpl(const Context&, const Mtx4&) {}
        void clearImpl(const Context&) noexcept {}
        Context createContextImpl() noexcept { return Context{}; }

        PresentImage finishFrameImpl(TargetHandle h) noexcept
        {
            const PresentImage previous = held;
            ++frames;
            number[frames % 2] = frames;
            const RenderTargetDescriptor& d = targets.get(h).descriptor;
            held = { &number[frames % 2], d.width, d.height };
            return previous;
        }

        PresentImage pendingFrameImpl() noexcept
        {
            const PresentImage image = held;
            held = {};
            return image;
        }
    };

    struct EmptyState {
        int value = 0;
        friend EmptyState Slerp(const EmptyState& a, const EmptyState&, float) { return a; }
    };

    struct EmptyGame {
        using State = EmptyState;
        size_t drawListCapacity() const { return 1; }
        void buildDrawList(Render::DrawList&, const EmptyState&, const Render::FrameInfo&) const {}
    };

    using Control = Render::RenderLoopControl<LateDevice>;

    // zapise, co ma ukazat; pri zadanem snimku pozada o zmenu rozmeru nebo o konec
    struct RecordingPresenter {
        Control* control;
        uint32_t resizeAt = 0;   // po ukazani tohoto poctu obrazu (i prazdnych), 0 = nikdy
        uint32_t stopAt = 0;
        uint32_t shown = 0;

        void show(const PresentImage& image) noexcept
        {
            events.push_back(image.empty() ? "ukaz nic"
                : "ukaz " + std::to_string(*image.pixels) + " " + std::to_string(image.width));
            ++shown;
            if (shown == resizeAt) control->resizeRequest.set({ 32, 16 });
            if (shown == stopAt) control->running.stop();
        }
    };

    struct Rig {
        Control control;
        Assets::ResourceManager resources;
        EmptyGame game;
        Render::LogicSnapshotBuffer<EmptyState> states;
        Render::RenderSettings settings;

        Rig()
        {
            events.clear();
            settings.vsync = false;
        }

        void run(uint32_t resizeAt, uint32_t stopAt)
        {
            Render::Renderer<LateDevice, EmptyGame, RecordingPresenter> renderer(
                RecordingPresenter{ &control, resizeAt, stopAt }, 64, 48, resources, game, states, 60.0f, settings, control);
            renderer.uploadResources();
            renderer.runLoop();
        }
    };

    // ---- 1) co a v jakem poradi se ukazuje ----
    void testOrder()
    {
        Rig rig;
        rig.run(3, 6);
        const std::vector<std::string> expected = {
            "ukaz nic",              // snimek 1 hotovy, k ukazani jeste nic
            "ukaz 1 64",
            "ukaz 2 64",             // tady prisel pozadavek na zmenu rozmeru
            "ukaz 3 64",             // rozpracovany snimek jeste ve stare velikosti...
            "rozmer 32",             // ...a teprve pak zmena
            "ukaz nic",
            "ukaz 4 32" };
        check(events == expected,
            "smycka: obrazy jdou po snimcich a rozpracovany se ukaze pred zmenou rozmeru");
    }

    void testAfterResize()
    {
        Rig rig;
        rig.run(1, 5);   // 1: nic, 2: rozpracovany 1, rozmer, 3: nic, 4 a 5: obrazy v novem rozmeru
        check(!events.empty() && events.back() == "ukaz 3 32", "smycka: po zmene rozmeru se kresli v novem");
        check(events.size() == 6, "smycka: kazdy snimek ukaze prave jeden obraz, zmena rozmeru jeden navic");
    }

    // ---- 2) konec ----
    void testStop()
    {
        Rig rig;
        rig.run(0, 1);
        check(events.size() == 1, "smycka: po stop() uz dalsi snimek nezacne");

        Rig stopped;
        stopped.control.running.stop();
        stopped.run(0, 1);
        check(events.empty(), "smycka: stop() pred zacatkem = ani jeden snimek");
    }

    // ---- 3) titulek (prijde az po sekunde behu) ----
    void testTitle()
    {
        Rig rig;
        rig.settings.fpsLimit = 100.0;
        rig.settings.appName = "Zkouska";
        std::string title;
        rig.control.postTitle = [&](const char* text) { title = text; rig.control.running.stop(); };
        rig.run(0, 400);   // pojistka: nejvys ~4 s
        check(title.starts_with("Zkouska \u00b7 [LATE] FPS: "), "smycka: titulek jde funkci postTitle a zacina jmenem aplikace a backendem");
    }

    // ---- 3b) smycka za behu nesaha na haldu (Chyba-22, Chyba-27) ----
    // Pocita se od 3. snimku po titulek vcetne: hodiny, krok snimku, statistika
    // FPS i text titulku.
    void testLoopNoHeap()
    {
        struct QuietPresenter {
            Control* control;
            std::optional<GLibppTests::HeapOpsScope>* heap;
            uint32_t* shown;
            void show(const PresentImage&) noexcept
            {
                if (++*shown == 3) heap->emplace();
                if (*shown == 4000) control->running.stop();   // pojistka
            }
        };

        Rig rig;
        rig.settings.fpsLimit = 200.0;
        std::optional<GLibppTests::HeapOpsScope> heap;
        uint32_t shown = 0;
        long ops = -1;
        rig.control.postTitle = [&](const char*) {
            if (heap) ops = heap->ops();
            rig.control.running.stop();
        };
        {
            Render::Renderer<LateDevice, EmptyGame, QuietPresenter> renderer(
                QuietPresenter{ &rig.control, &heap, &shown }, 64, 48, rig.resources, rig.game, rig.states, 60.0f, rig.settings, rig.control);
            renderer.uploadResources();
            renderer.runLoop();
            heap.reset();
        }
        check(shown > 20 && ops == 0, "smycka: za behu se nedotkne haldy (snimku " + std::to_string(shown)
            + ", operaci haldy " + std::to_string(ops) + ")");
    }

    // ---- 4) finishFrame zarizeni DIB ----
    void testFinishFrameDIB()
    {
        Render::DeviceDIB device;
        const auto color = device.targetCreate(RenderTargetDescriptor::FramebufferRGBA32bit(8, 4));
        const auto depth = device.targetCreate(RenderTargetDescriptor::Depthbuffer32F(8, 4));
        const auto texture = device.targetCreate(RenderTargetDescriptor::Texture(8, 4));

        const PresentImage image = device.finishFrame(color);
        check(image.pixels == device.targetGet(color).framebuffer && image.width == 8 && image.height == 4,
            "DIB: finishFrame vrati prave nakresleny obraz");
        check(device.pendingFrame().empty(), "DIB: zadny snimek nezustava rozpracovany");
        check(device.finishFrame(depth).empty() && device.finishFrame(texture).empty()
            && device.finishFrame(Render::TARGET_INVALID).empty(),
            "DIB: hloubka, textura ani neplatny handle se neukazuji");
    }

    // ---- 5) prezenter GDI: do bitmapy v pameti misto okna ----
    void testPresenterGDI()
    {
        constexpr int kW = 5, kH = 3;
        std::vector<uint32_t> pixels;
        for (uint32_t i = 0; i < kW * kH; ++i) pixels.push_back(0xFF000000u | (0x102030u + i * 0x050301u));

        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = kW + 1;
        info.bmiHeader.biHeight = -(kH + 1);
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        const HDC dc = CreateCompatibleDC(nullptr);
        const HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        check(dc && bitmap && bits, "prezenter GDI: bitmapa pro test vznikla");
        if (!dc || !bitmap || !bits) return;
        const HGDIOBJ old = SelectObject(dc, bitmap);

        check(Platform::PresenterGDI::draw(dc, { pixels.data(), kW, kH }), "prezenter GDI: nakresleni se povede");
        GdiFlush();

        const uint32_t* result = static_cast<const uint32_t*>(bits);
        bool same = true, outside = true;
        for (int y = 0; y <= kH; ++y)
            for (int x = 0; x <= kW; ++x) {
                const uint32_t got = result[y * (kW + 1) + x] & 0xFFFFFFu;
                if (x < kW && y < kH) same = same && got == (pixels[size_t(y) * kW + x] & 0xFFFFFFu);
                else outside = outside && got == 0;
            }
        check(same, "prezenter GDI: obraz je pixel za pixelem stejny (barvy i poradi radku)");
        check(outside, "prezenter GDI: mimo obraz se nic nezmeni");

        SelectObject(dc, old);
        DeleteObject(bitmap);
        DeleteDC(dc);

        check(!Platform::PresenterGDI::draw(nullptr, { pixels.data(), kW, kH }), "prezenter GDI: odmitnute kresleni se pozna");
    }

}

namespace GLibppTests {

    void runRendererTests()
    {
        section("Vykreslovaci smycka bez okna");
        RendererTest::testOrder();
        RendererTest::testAfterResize();
        RendererTest::testStop();
        RendererTest::testTitle();
        RendererTest::testLoopNoHeap();
        section("Hotovy obraz a prezenter");
        RendererTest::testFinishFrameDIB();
        RendererTest::testPresenterGDI();
    }

}
