// Backend OpenGL (backlog Funkce-4), etapa 1: kontext, targety, clear a
// vydani snimku.
//
//  1) Falesny ovladac (FakeGL): misto OpenGL nahradni funkce, ktere si vedou
//     zive objekty a umi selhat na povel. Bezi vsude, i bez grafiky (CI).
//  2) Skutecny ovladac (Platform::ContextWGL), bez viditelneho okna. Kde
//     OpenGL 4.6 neni, se tahle cast PRESKOCI a vypise to.
//
// NEHLIDA: orientaci radku obrazu (jednobarevny obraz ji nema - prijde
// s geometrii) a obraz v okne.

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "ContextWGL.h"
#include "DeviceDIB.h"
#include "DeviceGL.h"
#include "FramePipeline.h"
#include "HostBackends.h"
#include "Log.h"

#include "TestRunner.h"

using namespace GLibpp;
using GLibppTests::check;
using GLibppTests::section;
using Render::PresentImage;
using Render::RenderTargetDescriptor;
namespace gl = Render::gl;

namespace OpenGLTest {

    // ---- falesny ovladac ----
    struct FakeGL {
        static inline std::set<uint32_t> textures, framebuffers;   // zive objekty
        static inline uint32_t nextId = 1;
        static inline uint32_t error = 0;            // ceka na GetError
        static inline bool stuckError = false;       // GetError ji nikdy nesmaze (ztraceny kontext)
        static inline uint32_t storageError = 0;     // nastavi TextureStorage2D
        static inline uint32_t readError = 0;        // nastavi ReadnPixels
        static inline uint32_t status = gl::kFramebufferComplete;
        static inline std::string missing;           // funkce, kterou ovladac nema
        static inline bool contextAlive = false;
        static inline std::vector<std::pair<uint32_t, uint32_t>> clears;   // framebuffer, co se maze
        static inline bool deadCall = false;         // volani bez kontextu

        static void reset()
        {
            textures.clear(); framebuffers.clear(); clears.clear();
            error = storageError = readError = 0;
            stuckError = false;
            status = gl::kFramebufferComplete;
            missing.clear();
            deadCall = false;
        }

        FakeGL() { contextAlive = true; }
        ~FakeGL() { contextAlive = false; }
        FakeGL(const FakeGL&) = delete;
        FakeGL& operator=(const FakeGL&) = delete;

        static void used() { if (!contextAlive) deadCall = true; }

        static uint32_t getError() { const uint32_t e = error; if (!stuckError) error = 0; return e; }
        static const unsigned char* getString(uint32_t) { return nullptr; }
        static void disable(uint32_t) {}
        static void createTextures(uint32_t, int32_t, uint32_t* t) { used(); textures.insert(*t = nextId++); }
        static void textureStorage(uint32_t, int32_t, uint32_t, int32_t, int32_t) { if (storageError) error = storageError; }
        static void deleteTextures(int32_t, const uint32_t* t) { used(); textures.erase(*t); }
        static void createFramebuffers(int32_t, uint32_t* f) { used(); framebuffers.insert(*f = nextId++); }
        static void framebufferTexture(uint32_t, uint32_t, uint32_t, int32_t) {}
        static void framebufferBuffer(uint32_t, uint32_t) {}
        static uint32_t checkStatus(uint32_t, uint32_t) { return status; }
        static void clearFramebuffer(uint32_t f, uint32_t buffer, int32_t, const float*) { clears.push_back({ f, buffer }); }
        static void deleteFramebuffers(int32_t, const uint32_t* f) { used(); framebuffers.erase(*f); }
        static void bindFramebuffer(uint32_t, uint32_t) {}
        static void readPixels(int32_t, int32_t, int32_t, int32_t, uint32_t, uint32_t, int32_t, void*) { if (readError) error = readError; }

        static void* proc(const char* name) noexcept
        {
            const auto is = [name](const char* other) { return std::strcmp(name, other) == 0; };
            if (missing == name) return nullptr;
            if (is("glGetError")) return reinterpret_cast<void*>(&getError);
            if (is("glGetString")) return reinterpret_cast<void*>(&getString);
            if (is("glDisable")) return reinterpret_cast<void*>(&disable);
            if (is("glCreateTextures")) return reinterpret_cast<void*>(&createTextures);
            if (is("glTextureStorage2D")) return reinterpret_cast<void*>(&textureStorage);
            if (is("glDeleteTextures")) return reinterpret_cast<void*>(&deleteTextures);
            if (is("glCreateFramebuffers")) return reinterpret_cast<void*>(&createFramebuffers);
            if (is("glNamedFramebufferTexture")) return reinterpret_cast<void*>(&framebufferTexture);
            if (is("glNamedFramebufferDrawBuffer") || is("glNamedFramebufferReadBuffer")) return reinterpret_cast<void*>(&framebufferBuffer);
            if (is("glCheckNamedFramebufferStatus")) return reinterpret_cast<void*>(&checkStatus);
            if (is("glClearNamedFramebufferfv")) return reinterpret_cast<void*>(&clearFramebuffer);
            if (is("glDeleteFramebuffers")) return reinterpret_cast<void*>(&deleteFramebuffers);
            if (is("glBindFramebuffer")) return reinterpret_cast<void*>(&bindFramebuffer);
            if (is("glReadnPixels")) return reinterpret_cast<void*>(&readPixels);
            return nullptr;
        }
    };

    using FakeDevice = Render::DeviceGL<FakeGL>;
    using RealDevice = Render::DeviceGL<Platform::ContextWGL>;

    // co zatim prislo do logu; kolikrat je v tom text
    int logged(const char* part)
    {
        int count = 0;
        Core::LogRecord record;
        while (Core::Log::buffer().pop(record)) if (std::strstr(record.text, part)) ++count;
        return count;
    }

    // vyjimka z f, nebo prazdny text
    template <typename F>
    std::string thrown(F&& f)
    {
        try { f(); }
        catch (const std::runtime_error& e) { return e.what(); }
        return {};
    }

    bool contains(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

    void testFakeDriver()
    {
        section("OpenGL - selhani ovladace (falesny ovladac)");
        logged("");

        FakeGL::reset();
        FakeGL::missing = "glReadnPixels";
        check(contains(thrown([] { FakeDevice device; }), "glReadnPixels") && !FakeGL::contextAlive,
            "chybejici funkce ovladace: vznik zarizeni vyhodi jeji jmeno a kontext zanikne");

        FakeGL::reset();
        {
            FakeDevice device;
            const auto color = device.targetCreate(RenderTargetDescriptor::FramebufferRGBA32bit(8, 6));
            const auto depth = device.targetCreate(RenderTargetDescriptor::Depthbuffer32F(8, 6));
            check(FakeGL::textures.size() == 2 && FakeGL::framebuffers.size() == 2, "kazdy target ma jednu texturu a jeden framebuffer");

            check(device.targetResize(color, 16, 12) == color && FakeGL::textures.size() == 2 && FakeGL::framebuffers.size() == 2,
                "zmena rozmeru stary target uvolni");

            // nedostatek pameti: start hazi, beh vrati neuspech a necha puvodni
            const uint32_t before = device.targetGet(color).texture;
            FakeGL::storageError = gl::kOutOfMemory;
            const std::string start = thrown([&] { (void)device.targetCreate(RenderTargetDescriptor::Texture(4, 4)); });
            check(contains(start, "pameti") && contains(start, "4 x 4"), "target, na ktery nestaci pamet, pri startu vyhodi vyjimku s rozmerem");
            check(device.targetResize(color, 32, 24) == FakeDevice::TARGET_INVALID
                && device.targetGet(color).texture == before && device.targetGet(color).descriptor.width == 16
                && FakeGL::textures.contains(before),
                "nepovedena zmena rozmeru za behu necha puvodni target cely");
            check(FakeGL::textures.size() == 2 && FakeGL::framebuffers.size() == 2, "nepovedeny target po sobe nic nenecha");
            FakeGL::storageError = 0;

            FakeGL::status = 0x8CD6;
            check(!thrown([&] { (void)device.targetCreate(RenderTargetDescriptor::Texture(4, 4)); }).empty()
                && FakeGL::textures.size() == 2, "neuplny framebuffer je chyba a nic po nem nezustane");
            FakeGL::status = gl::kFramebufferComplete;

            FakeGL::error = 0x0502;   // zbyla chyba odjinud
            check(thrown([&] { (void)device.targetCreate(RenderTargetDescriptor::Texture(4, 4)); }).empty(),
                "chyba, ktera zbyla od jineho volani, se nepricte novemu targetu");
            check(device.finishFrame(color).empty() && logged("snimek selhal") == 1,
                "chyba kresleni pred vznikem targetu se neztrati: ohlasi ji konec snimku");
            FakeGL::error = 0x0502;
            check(device.targetResize(color, 20, 10) == color && device.finishFrame(color).empty(),
                "chyba kresleni pred zmenou rozmeru zmene nevadi a neztrati se");

            // clear: kazdy target jen tim, co je
            auto ctx = device.createContext();
            ctx.framebufferHandle = color;
            ctx.depthbufferHandle = depth;
            const uint32_t colorFbo = device.targetGet(color).framebuffer, depthFbo = device.targetGet(depth).framebuffer;
            FakeGL::clears.clear();
            device.clear(ctx);
            using Clears = std::vector<std::pair<uint32_t, uint32_t>>;
            check(FakeGL::clears == Clears{ { depthFbo, gl::kDepth }, { colorFbo, gl::kColor } }, "clear smaze hloubku i barvu, kazdou jednou");
            std::swap(ctx.framebufferHandle, ctx.depthbufferHandle);
            FakeGL::clears.clear();
            device.clear(ctx);
            check(FakeGL::clears.empty(), "clear: target spatneho druhu se preskoci");

            // streamovana textura: prevzata (jinak by se nacitala porad znovu), ale nekresli se
            Render::PreparedTexture incoming, retired;
            incoming.data.width = 3;
            check(device.textureStream(Assets::TextureHandle{ 0, 0 }, std::move(incoming), &retired)
                && retired.data.width == 3 && !device.textureResident(Assets::TextureHandle{ 0, 0 }),
                "streamovany obsah se prevezme a preda k uvolneni, kresli se dal nahradni");

            // snimek: chyba = prazdny obraz, hlasi se jen zacatek rady
            check(!device.finishFrame(color).empty(), "snimek bez chyby vyda obraz");
            logged("");
            FakeGL::readError = 0x0505;
            bool empty = true;
            for (int i = 0; i < 3; ++i) empty = empty && device.finishFrame(color).empty();
            check(empty && logged("snimek selhal") == 1, "nepovedeny snimek je prazdny a rada selhani se ohlasi jednou");
            FakeGL::readError = 0;
            const bool recovered = !device.finishFrame(color).empty();
            FakeGL::error = 0x0502;   // chyba nekde v kresleni pred koncem snimku
            check(recovered && device.finishFrame(color).empty() && logged("snimek selhal") == 1,
                "po uspechu se dalsi selhani ohlasi znovu, i kdyz vzniklo uz pri kresleni");

            FakeGL::error = gl::kContextLost;
            FakeGL::stuckError = true;
            check(device.finishFrame(color).empty(), "ztraceny kontext, ktery hlasi chybu porad, snimek nezacykli");
            FakeGL::stuckError = false;
            FakeGL::error = 0;
        }
        check(FakeGL::textures.empty() && FakeGL::framebuffers.empty() && !FakeGL::deadCall,
            "zarizeni po sobe uklidi vsechny objekty driv, nez zanikne kontext");
        logged("");
    }

    // ---- skutecny ovladac ----

    bool allPixels(const PresentImage& image, uint32_t width, uint32_t height, uint32_t color)
    {
        if (image.empty() || image.width != width || image.height != height) return false;
        for (size_t i = 0; i < size_t(width) * height; ++i) if (image.pixels[i] != color) return false;
        return true;
    }

    // obsah hloubky; zarizeni ho samo necte, test si nacte vlastni tabulku funkci
    std::vector<float> readDepth(RealDevice& device, Render::TargetHandle h)
    {
        void (*readPixels)(int32_t, int32_t, int32_t, int32_t, uint32_t, uint32_t, void*) = nullptr;
        readPixels = reinterpret_cast<decltype(readPixels)>(Platform::ContextWGL::proc("glReadPixels"));
        const auto api = Render::GLApi::load(&Platform::ContextWGL::proc);
        const auto& target = device.targetGet(h);
        std::vector<float> depth(size_t(target.descriptor.width) * target.descriptor.height, -5.0f);
        api.BindFramebuffer(gl::kReadFramebuffer, target.framebuffer);
        readPixels(0, 0, int32_t(target.descriptor.width), int32_t(target.descriptor.height), gl::kDepthComponent, gl::kFloat, depth.data());
        return api.takeError() == gl::kNoError ? depth : std::vector<float>{};
    }

    void testClear()
    {
        RealDevice device;
        const auto color = device.targetCreate(RenderTargetDescriptor::FramebufferRGBA32bit(37, 21));
        const auto depth = device.targetCreate(RenderTargetDescriptor::Depthbuffer32F(37, 21));
        const auto texture = device.targetCreate(RenderTargetDescriptor::Texture(5, 7));

        auto ctx = device.createContext();
        ctx.framebufferHandle = color;
        ctx.depthbufferHandle = depth;
        ctx.setViewport({ 3, 3, 4, 4 });   // clear maze cely target, ne viewport

        bool exact = true;
        for (int v = 0; v < 256; ++v) {
            ctx.clearColor = Core::Color(uint8_t(v), uint8_t(255 - v), uint8_t(v * 7), uint8_t(v * 3));
            device.clear(ctx);
            exact = exact && allPixels(device.finishFrame(color), 37, 21, ctx.clearColor.toRGBA());
        }
        check(exact, "clear a vydani snimku: vsech 256 hodnot kazde slozky presne, cely target bez ohledu na viewport");

        bool farthest = true;
        const std::vector<float> values = readDepth(device, depth);
        for (const float z : values) farthest = farthest && z == 1.0f;
        check(farthest && values.size() == 37 * 21, "clear: hloubka je vsude +1 (nejdal)");

        device.clear(device.createContext());
        check(!device.finishFrame(color).empty(), "clear: bez targetu nic a zadna chyba");
        check(device.finishFrame(depth).empty() && device.finishFrame(texture).empty()
            && device.finishFrame(RealDevice::TARGET_INVALID).empty(),
            "vydani snimku: hloubka, textura ani neplatny handle obraz nedaji");
    }

    void testResize()
    {
        RealDevice device;
        const auto color = device.targetCreate(RenderTargetDescriptor::FramebufferRGBA32bit(16, 8));
        auto ctx = device.createContext();
        ctx.framebufferHandle = color;
        ctx.clearColor = Core::Color(10, 20, 30);

        check(device.targetResize(color, 40, 30) == color && device.targetIsValid(color), "zmena rozmeru: handle zustava");
        device.clear(ctx);
        check(allPixels(device.finishFrame(color), 40, 30, ctx.clearColor.toRGBA()), "zmena rozmeru: kresli se v novem");

        // vic, nez kterykoli ovladac dovoli
        check(device.targetResize(color, 1u << 30, 4) == RealDevice::TARGET_INVALID
            && device.targetResize(color, 0, 4) == RealDevice::TARGET_INVALID
            && allPixels(device.finishFrame(color), 40, 30, ctx.clearColor.toRGBA()),
            "zmena rozmeru: nemozny rozmer selze a target i s obsahem zustane");
        check(!thrown([&] { (void)device.targetCreate(RenderTargetDescriptor::Texture(0, 4)); }).empty(),
            "vznik targetu: nulovy rozmer vyhodi vyjimku");
        check(!thrown([&] { (void)device.targetGet(RealDevice::TARGET_INVALID); }).empty(), "targetGet: neplatny handle vyhodi vyjimku");
    }

    // tataz hra na obou backendech
    struct ClearState {
        int value = 0;
        friend ClearState Slerp(const ClearState& a, const ClearState&, float) { return a; }
    };
    struct ClearGame {
        using State = ClearState;
        size_t drawListCapacity() const { return 4; }
        void buildDrawList(Render::DrawList& out, const ClearState&, const Render::FrameInfo& frame) const
        {
            out.setFramebuffer(frame.framebuffer);
            out.setDepthbuffer(frame.depthbuffer);
            out.clear(Core::Color(90, 120, 200));
        }
    };

    template <typename Device>
    std::vector<uint32_t> frameOf()
    {
        Device device;
        Assets::ResourceManager resources;
        ClearGame game;
        Render::LogicSnapshotBuffer<ClearState> states;
        Render::FramePipeline<Device, ClearGame> pipeline(device, resources, game, states, 60.0, 64, 48);
        pipeline.uploadResources();
        if (!pipeline.resize(50, 40)) return {};
        pipeline.step(0.0);
        const PresentImage image = device.finishFrame(pipeline.frameInfo().framebuffer);
        if (image.empty()) return {};
        return std::vector<uint32_t>(image.pixels, image.pixels + size_t(image.width) * image.height);
    }

    void testThreadsAndPipeline()
    {
        const std::vector<uint32_t> expected = frameOf<Render::DeviceDIB>();
        check(expected.size() == 50 * 40 && frameOf<RealDevice>() == expected,
            "krok snimku s pozadim da stejny obraz jako DIB");

        // render vlakno zarizeni vytvori, pouzije i znici; na jinem vlakne mezitim zije dalsi
        const auto here = std::make_unique<RealDevice>();
        const auto color = here->targetCreate(RenderTargetDescriptor::FramebufferRGBA32bit(9, 9));
        std::vector<uint32_t> there;
        std::thread([&] { try { there = frameOf<RealDevice>(); } catch (...) {} }).join();
        auto ctx = here->createContext();
        ctx.framebufferHandle = color;
        ctx.clearColor = Core::Color(7, 8, 9);
        here->clear(ctx);
        check(there == expected && allPixels(here->finishFrame(color), 9, 9, ctx.clearColor.toRGBA()),
            "zarizeni na jinem vlakne funguje a nerusi zarizeni na tomhle");
    }

    void testRealDriver()
    {
        section("OpenGL - skutecny ovladac");
        // dva kontexty na vlakne: zanik neaktivniho necha aktivni byt
        const std::string missing = thrown([] {
            auto first = std::make_unique<Platform::ContextWGL>();
            Platform::ContextWGL second;
            const HGLRC active = wglGetCurrentContext();
            first.reset();
            check(active && wglGetCurrentContext() == active, "zanik kontextu, ktery neni aktivni, aktivni nevypne");
        });
        if (!missing.empty()) {
            std::printf("PRESKOCENO: %s\n", missing.c_str());
            return;
        }
        const std::string failed = thrown([] {
            testClear();
            testResize();
            testThreadsAndPipeline();
        });
        check(failed.empty(), "zarizeni na skutecnem ovladaci nic nevyhodi" + (failed.empty() ? failed : ": " + failed));
        logged("");
    }

    void testChoice()
    {
        section("OpenGL - volba pri startu");
        using namespace GLibpp::Host;
        check(parseBackendRequest("OpenGL") == BackendRequest::OpenGL, "backend: opengl se precte bez ohledu na velikost pismen");
        const BackendChoice choice = chooseBackend(BackendRequest::OpenGL, BackendAvailability{});
        check(choice.ok && choice.backend == Backend::OpenGL && !choice.automatic && !choice.reason.empty(),
            "backend: vyslovne OpenGL se vybere (jestli na stroji jde, rekne az vznik zarizeni)");
        check(std::string(backendName(Backend::OpenGL)) == RealDevice::kBackendName, "backend: jmeno OpenGL souhlasi se zarizenim");
    }
}

void GLibppTests::runOpenGLTests()
{
    OpenGLTest::testFakeDriver();
    OpenGLTest::testRealDriver();
    OpenGLTest::testChoice();
}
