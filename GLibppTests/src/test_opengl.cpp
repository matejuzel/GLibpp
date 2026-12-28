// Backend OpenGL (backlog Funkce-4), etapa 1: kontext, targety, clear a
// vydani snimku.
//
//  1) Falesny ovladac (FakeGL): misto OpenGL nahradni funkce, ktere si vedou
//     zive objekty a umi selhat na povel. Bezi vsude, i bez grafiky (CI).
//  2) Skutecny ovladac (Platform::ContextWGL), bez viditelneho okna. Kde
//     OpenGL 4.6 neni, se tahle cast PRESKOCI a vypise to.
//
//  3) Tytez sceny na OpenGL a na DIB: obrazy se smi lisit jen na hranach a o
//     zaokrouhleni barvy. DIB je meritko - ten hlida test_device.cpp.
//
// NEHLIDA: obraz v okne.

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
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
#include "MeshFactory.h"
#include "ReferenceImage.h"
#include "ResourceManager.h"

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

        // co je pripojene (framebuffer, pripojeni) a co melo posledni kresleni
        static inline std::map<std::pair<uint32_t, uint32_t>, uint32_t> attached;
        static inline uint32_t bound = 0, drawColor = 0, drawDepth = 0;

        static void reset()
        {
            textures.clear(); framebuffers.clear(); clears.clear();
            error = storageError = readError = 0;
            stuckError = false;
            status = gl::kFramebufferComplete;
            missing.clear();
            deadCall = false;
            buffers.clear(); programs.clear(); arrays.clear();
            bufferError = 0; bufferErrorAt = buffersMade = 0;
            attached.clear(); bound = 0;
            compiled = linked = 1; linksBeforeFailure = 1 << 20; vertexBuffers = 8;
            maxBlock = 1 << 27;
        }

        FakeGL() { contextAlive = true; }
        ~FakeGL() { contextAlive = false; }
        FakeGL(const FakeGL&) = delete;
        FakeGL& operator=(const FakeGL&) = delete;

        static void used() { if (!contextAlive) deadCall = true; }

        static uint32_t getError() { const uint32_t e = error; if (!stuckError) error = 0; return e; }
        static const unsigned char* getString(uint32_t) { return nullptr; }
        static void disable(uint32_t) {}
        static void createTextures(uint32_t, int32_t, uint32_t* t) 
        {
            // jako skutecny ovladac: cislo uvolnene textury dostane dalsi nova
            used();
            for (*t = 1000; textures.count(*t); ++*t) {}
            textures.insert(*t);
        }
        static void textureStorage(uint32_t, int32_t, uint32_t, int32_t, int32_t) { if (storageError) error = storageError; }
        static void deleteTextures(int32_t, const uint32_t* t) 
        {
            used();
            textures.erase(*t);
            for (auto& [where, texture] : attached) if (where.first == bound && texture == *t) texture = 0;
        }
        static void createFramebuffers(int32_t, uint32_t* f) { used(); framebuffers.insert(*f = nextId++); }
        static void framebufferTexture(uint32_t f, uint32_t where, uint32_t t, int32_t) { attached[{ f, where }] = t; }
        static void framebufferBuffer(uint32_t, uint32_t) {}
        static uint32_t checkStatus(uint32_t, uint32_t) { return status; }
        static void clearFramebuffer(uint32_t f, uint32_t buffer, int32_t, const float*) { clears.push_back({ f, buffer }); }
        static void deleteFramebuffers(int32_t, const uint32_t* f) { used(); framebuffers.erase(*f); }
        static void bindFramebuffer(uint32_t target, uint32_t f) { if (target == gl::kDrawFramebuffer) bound = f; }
        static void readPixels(int32_t, int32_t, int32_t, int32_t, uint32_t, uint32_t, int32_t, void*) { if (readError) error = readError; }

        // geometrie
        static inline std::set<uint32_t> buffers, programs, arrays;
        static inline uint32_t bufferError = 0;      // nastavi NamedBufferStorage od bufferu cislo bufferErrorAt
        static inline int bufferErrorAt = 0, buffersMade = 0;
        static inline int32_t compiled = 1, linked = 1;
        static inline int linksBeforeFailure = 1 << 20;   // kolik programu se jeste sestavi
        static inline int64_t maxBlock = 1 << 27, vertexBuffers = 8;

        static void capability(uint32_t) {}
        static void getInteger64(uint32_t name, int64_t* v) { *v = name == gl::kMaxVertexShaderStorageBlocks ? vertexBuffers : maxBlock; }
        static void two(uint32_t, uint32_t) {}
        static void rectangle(int32_t, int32_t, int32_t, int32_t) {}
        static void drawArrays(uint32_t, int32_t, int32_t)
        {
            used();
            drawColor = attached[{ bound, gl::kColorAttachment0 }];
            drawDepth = attached[{ bound, gl::kDepthAttachment }];
        }
        static void createBuffers(int32_t, uint32_t* b) { used(); ++buffersMade; buffers.insert(*b = nextId++); }
        static void bufferStorage(uint32_t, int64_t, const void*, uint32_t) { if (bufferError && buffersMade >= bufferErrorAt) error = bufferError; }
        static void three(uint32_t, uint32_t, uint32_t) {}
        static void deleteBuffers(int32_t, const uint32_t* b) { used(); buffers.erase(*b); }
        static void createArrays(int32_t, uint32_t* a) { arrays.insert(*a = nextId++); }
        static void deleteArrays(int32_t, const uint32_t* a) { used(); arrays.erase(*a); }
        static uint32_t createShader(uint32_t) { return nextId++; }
        static void shaderSource(uint32_t, int32_t, const char* const*, const int32_t*) {}
        static void getShader(uint32_t, uint32_t, int32_t* v) { *v = compiled; }
        static void infoLog(uint32_t, int32_t size, int32_t*, char* text) { std::snprintf(text, size_t(size), "zprava prekladace"); }
        static uint32_t createProgram() { programs.insert(nextId); return nextId++; }
        static void getProgram(uint32_t, uint32_t, int32_t* v) { *v = linksBeforeFailure-- > 0 ? linked : 0; }
        static void uniform(uint32_t, int32_t, int32_t, const float*) {}
        static void deleteProgram(uint32_t p) { used(); programs.erase(p); }

        static bool nothingLeft() { return textures.empty() && framebuffers.empty() && buffers.empty() && programs.empty() && arrays.empty(); }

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
            if (is("glEnable")) return reinterpret_cast<void*>(&capability);
            if (is("glGetInteger64v")) return reinterpret_cast<void*>(&getInteger64);
            if (is("glClipControl")) return reinterpret_cast<void*>(&two);
            if (is("glDepthFunc")) return reinterpret_cast<void*>(&capability);
            if (is("glViewport")) return reinterpret_cast<void*>(&rectangle);
            if (is("glScissor")) return reinterpret_cast<void*>(&rectangle);
            if (is("glPolygonMode")) return reinterpret_cast<void*>(&two);
            if (is("glDrawArrays")) return reinterpret_cast<void*>(&drawArrays);
            if (is("glCreateBuffers")) return reinterpret_cast<void*>(&createBuffers);
            if (is("glNamedBufferStorage")) return reinterpret_cast<void*>(&bufferStorage);
            if (is("glBindBufferBase")) return reinterpret_cast<void*>(&three);
            if (is("glDeleteBuffers")) return reinterpret_cast<void*>(&deleteBuffers);
            if (is("glCreateVertexArrays")) return reinterpret_cast<void*>(&createArrays);
            if (is("glBindVertexArray")) return reinterpret_cast<void*>(&capability);
            if (is("glDeleteVertexArrays")) return reinterpret_cast<void*>(&deleteArrays);
            if (is("glCreateShader")) return reinterpret_cast<void*>(&createShader);
            if (is("glShaderSource")) return reinterpret_cast<void*>(&shaderSource);
            if (is("glCompileShader")) return reinterpret_cast<void*>(&capability);
            if (is("glGetShaderiv")) return reinterpret_cast<void*>(&getShader);
            if (is("glGetShaderInfoLog")) return reinterpret_cast<void*>(&infoLog);
            if (is("glDeleteShader")) return reinterpret_cast<void*>(&capability);
            if (is("glCreateProgram")) return reinterpret_cast<void*>(&createProgram);
            if (is("glAttachShader")) return reinterpret_cast<void*>(&two);
            if (is("glLinkProgram")) return reinterpret_cast<void*>(&capability);
            if (is("glGetProgramiv")) return reinterpret_cast<void*>(&getProgram);
            if (is("glGetProgramInfoLog")) return reinterpret_cast<void*>(&infoLog);
            if (is("glUseProgram")) return reinterpret_cast<void*>(&capability);
            if (is("glProgramUniform4fv")) return reinterpret_cast<void*>(&uniform);
            if (is("glDeleteProgram")) return reinterpret_cast<void*>(&deleteProgram);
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

    void testFakeGeometry()
    {
        {
            Assets::ResourceManager resources;
            const auto cube = resources.meshRegister(Geometry::MeshFactory::CreateCube(1.0f));
            const auto empty = resources.meshRegister(Geometry::MeshData{});
            FakeDevice device;
            device.meshRegister(cube, resources.meshGet(cube));
            check(FakeGL::buffers.size() == 2, "mesh ma na GPU polohy a indexy");
            if (resources.meshIsValid(empty)) device.meshRegister(empty, resources.meshGet(empty));
            check(FakeGL::buffers.size() == 2, "mesh bez trojuhelniku se nenahrava a neni to chyba");

            FakeGL::buffersMade = 0; FakeGL::bufferErrorAt = 2; FakeGL::bufferError = gl::kOutOfMemory;   // polohy projdou, indexy ne
            check(contains(thrown([&] { device.meshRegister(cube, resources.meshGet(cube)); }), "pamet") && FakeGL::buffers.size() == 2,
                "mesh, na ktery nestaci pamet: vyjimka, nic nezustane a puvodni plati dal");
            FakeGL::bufferError = 0;
        }
        {
            FakeGL::maxBlock = 100;
            Assets::ResourceManager resources;
            const auto cube = resources.meshRegister(Geometry::MeshFactory::CreateCube(1.0f));
            FakeDevice device;
            check(contains(thrown([&] { device.meshRegister(cube, resources.meshGet(cube)); }), "vetsi") && FakeGL::buffers.empty(),
                "mesh vetsi, nez shader umi cist, je chyba pri startu");
            FakeGL::maxBlock = 1 << 27;
        }

        FakeGL::compiled = FakeGL::linked = 0;
        check(contains(thrown([] { FakeDevice device; }), "preklad: zprava prekladace") && FakeGL::nothingLeft(),
            "shader, ktery nejde prelozit: vyjimka se zpravou ovladace a uklid");
        FakeGL::compiled = 1;
        check(contains(thrown([] { FakeDevice device; }), "sestaveni: zprava prekladace") && FakeGL::nothingLeft(),
            "program, ktery nejde sestavit: vyjimka se zpravou ovladace a uklid");
        FakeGL::linked = 1;
        FakeGL::linksBeforeFailure = 1;
        check(contains(thrown([] { FakeDevice device; }), "'osy'") && FakeGL::nothingLeft(), "druhy program nejde sestavit: uklidi se i prvni");
        FakeGL::linksBeforeFailure = 1 << 20;
        FakeGL::error = 0x0502;
        check(contains(thrown([] { FakeDevice device; }), "priprava kresleni") && FakeGL::nothingLeft(), "chyba pri priprave stavu: vyjimka a uklid");
        FakeGL::vertexBuffers = 0;
        check(contains(thrown([] { FakeDevice device; }), "vertex shaderu") && FakeGL::nothingLeft(), "ovladac bez bufferu ve vertex shaderu: srozumitelna vyjimka");
        FakeGL::vertexBuffers = 8;

        // do ceho se kresli
        {
            Assets::ResourceManager resources;
            const auto cube = resources.meshRegister(Geometry::MeshFactory::CreateCube(1.0f));
            FakeDevice device;
            device.meshRegister(cube, resources.meshGet(cube));
            auto ctx = device.createContext();
            ctx.framebufferHandle = device.targetCreate(RenderTargetDescriptor::FramebufferRGBA32bit(8, 6));
            ctx.depthbufferHandle = device.targetCreate(RenderTargetDescriptor::Depthbuffer32F(8, 6));
            const auto draws = [&](bool withDepth) {
                device.drawMesh(ctx, cube, Mtx4::Identity(), Core::Color(1, 2, 3), false);
                return FakeGL::drawColor == device.targetGet(ctx.framebufferHandle).texture
                    && FakeGL::drawDepth == (withDepth ? device.targetGet(ctx.depthbufferHandle).texture : 0);
            };
            check(draws(true), "kresli se do bindnute barvy a hloubky");

            // dve zmeny bez kresleni mezi nimi: druha textura dostane cislo prvni
            const uint32_t before = device.targetGet(ctx.framebufferHandle).texture;
            for (const uint32_t size : { 20u, 30u }) {
                device.targetResize(ctx.framebufferHandle, size, size);
            }
            check(device.targetGet(ctx.framebufferHandle).texture == before && draws(false),
                "po dvou zmenach rozmeru se kresli do nove textury, i kdyz ma cislo stare; hloubka jineho rozmeru se odpoji");
            device.targetResize(ctx.depthbufferHandle, 30, 30);
            check(draws(true), "hloubka stejneho rozmeru se zase pripoji");
            const auto depth = ctx.depthbufferHandle;
            ctx.depthbufferHandle = FakeDevice::TARGET_INVALID;
            ctx.framebufferHandle = device.targetCreate(RenderTargetDescriptor::Texture(5, 4));
            check(draws(false), "bez hloubky nezustane pripojena predchozi (zmensila by oblast kresleni)");
            ctx.depthbufferHandle = depth;
        }
    }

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
            check(FakeGL::textures.size() == 2 && FakeGL::framebuffers.size() == 3, "kazdy target ma jednu texturu a jeden framebuffer (a jeden ma kresleni)");

            check(device.targetResize(color, 16, 12) == color && FakeGL::textures.size() == 2 && FakeGL::framebuffers.size() == 3,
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
            check(FakeGL::textures.size() == 2 && FakeGL::framebuffers.size() == 3, "nepovedeny target po sobe nic nenecha");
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
        testFakeGeometry();
        check(FakeGL::nothingLeft() && !FakeGL::deadCall,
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

    // ---- tytez sceny na OpenGL a na DIB ----

    using Assets::FragmentShaderId;
    using Geometry::MeshFactory;
    constexpr uint32_t kSceneW = 320, kSceneH = 240;

    template <typename Device>
    struct SceneStage {
        Device device;
        Assets::ResourceManager resources;
        Render::TargetHandle color = device.targetCreate(RenderTargetDescriptor::FramebufferRGBA32bit(kSceneW, kSceneH));
        Render::TargetHandle depth = device.targetCreate(RenderTargetDescriptor::Depthbuffer32F(kSceneW, kSceneH));
        Render::DeviceContext ctx = device.createContext();

        SceneStage()
        {
            ctx.framebufferHandle = color;
            ctx.depthbufferHandle = depth;
            ctx.setViewport({ 0, 0, kSceneW, kSceneH });
            ctx.setProjection(Mtx4::Perspective(0.9f, 4.0f / 3.0f, 0.5f, 60.0f));
            ctx.setView(Mtx4::Identity());
            ctx.clearColor = Core::Color(16, 24, 64);
            device.clear(ctx);
        }

        Assets::MeshHandle add(Geometry::MeshData mesh)
        {
            const Assets::MeshHandle h = resources.meshRegister(std::move(mesh));
            device.meshRegister(h, resources.meshGet(h));
            return h;
        }

        void draw(Assets::MeshHandle h, const Mtx4& model, const Core::Color& c, bool wired = false)
        {
            device.drawMesh(ctx, h, model, c, wired);
        }
    };

    template <typename Device, typename SceneFn>
    GLibppTests::Image pictureOf(SceneFn scene)
    {
        SceneStage<Device> s;
        scene(s);
        GLibppTests::Image out;
        const PresentImage image = s.device.finishFrame(s.color);
        if (image.empty()) return out;
        out.width = image.width; out.height = image.height;
        out.pixels.assign(image.pixels, image.pixels + size_t(image.width) * image.height);
        for (uint32_t& p : out.pixels) p &= GLibppTests::kRgbMask;
        return out;
    }

    bool similar(uint32_t a, uint32_t b)
    {
        for (int shift = 0; shift <= 16; shift += 8)
            if (std::abs(int((a >> shift) & 0xFF) - int((b >> shift) & 0xFF)) > 1) return false;
        return true;
    }

    // Je barva p nekde nejvys radius pixelu od (x, y)?
    bool nearby(const GLibppTests::Image& image, int x, int y, uint32_t p, int radius)
    {
        for (int dy = -radius; dy <= radius; ++dy)
            for (int dx = -radius; dx <= radius; ++dx) {
                const int nx = x + dx, ny = y + dy;
                if (nx >= 0 && ny >= 0 && nx < int(image.width) && ny < int(image.height) && similar(image.at(nx, ny), p)) return true;
            }
        return false;
    }

    // Obrazy se smi lisit o jednu uroven kanalu (zaokrouhleni) a na hrane
    // o radius vedle (jina pravidla ovladace); takovych pixelu nejvys maxEdge.
    // Cary maji radius 2: kde se krizi dve, scitaji se posuny obou.
    template <typename SceneFn>
    void compareWithDib(const char* name, int maxEdge, SceneFn scene, int radius = 1)
    {
        const GLibppTests::Image gl = pictureOf<RealDevice>(scene), dib = pictureOf<Render::DeviceDIB>(scene);
        if (!gl.width || !gl.sameSize(dib)) { check(false, std::string(name) + ": obraz vznikl"); return; }
        int edge = 0, wrong = 0;
        std::set<uint32_t> colors;
        for (int y = 0; y < int(dib.height); ++y)
            for (int x = 0; x < int(dib.width); ++x) {
                colors.insert(dib.at(x, y));
                if (similar(gl.at(x, y), dib.at(x, y))) continue;
                if (nearby(dib, x, y, gl.at(x, y), radius) && nearby(gl, x, y, dib.at(x, y), radius)) ++edge; else ++wrong;
            }
        const bool ok = wrong == 0 && edge <= maxEdge && colors.size() > 1;
        if (!ok) {
            GLibppTests::savePng(GLibppTests::failureDir() / (std::string("opengl-") + name + ".png"), gl);
            GLibppTests::savePng(GLibppTests::failureDir() / (std::string("opengl-") + name + "-dib.png"), dib);
        }
        check(ok, std::string("scena '") + name + "' je jako na DIB (na hrane jinak " + std::to_string(edge)
            + ", spatne " + std::to_string(wrong) + ")");
    }

    void testScenes()
    {
        logged("");   // co nahlasily predchozi testy
        const Core::Color orange(200, 120, 40), blue(40, 90, 220), green(60, 170, 80), white(235, 235, 235);
        const Mtx4 lying = Mtx4::RotationX(-1.5707963f);   // lic k +Z -> lic nahoru

        compareWithDib("osvetleni", 20, [&](auto& s) {
            const auto cube = s.add(MeshFactory::CreateCube(2.0f));
            const auto ball = s.add(MeshFactory::CreateIcosphere(1.0f, 2));
            s.ctx.setView(Mtx4::RotationY(0.3f) * Mtx4::RotationX(0.4f));
            s.draw(cube, Mtx4::Translation(-2.5f, 1.5f, -7.0f) * Mtx4::RotationY(0.7f), orange);   // svetlo od kamery
            s.ctx.lightX = 0.3f; s.ctx.lightY = 0.9f; s.ctx.lightZ = 0.2f;
            s.ctx.lightAmbient = 0.35f;
            s.draw(ball, Mtx4::Translation(1.0f, 0.5f, -6.0f) * Mtx4::Scaling(1.3f), blue);
            s.ctx.fragmentShader = FragmentShaderId::Solid;
            s.draw(cube, Mtx4::Translation(1.5f, -2.0f, -8.0f) * Mtx4::RotationX(0.5f), green);
        });

        compareWithDib("hloubka", 20, [&](auto& s) {
            const auto cube = s.add(MeshFactory::CreateCube(2.0f));
            // pronikajici se telesa; blizsi se kresli driv
            s.draw(cube, Mtx4::Translation(0.0f, 0.0f, -5.0f) * Mtx4::RotationY(0.6f), orange);
            s.draw(cube, Mtx4::Translation(0.7f, 0.4f, -5.6f) * Mtx4::RotationX(0.8f), blue);
            s.draw(cube, Mtx4::Translation(-0.5f, 0.6f, -9.0f), green);
        });

        compareWithDib("bez hloubky", 20, [&](auto& s) {
            const auto cube = s.add(MeshFactory::CreateCube(2.0f));
            s.ctx.fragmentShader = FragmentShaderId::Solid;
            s.draw(cube, Mtx4::Translation(-1.0f, 0.0f, -6.0f), orange);
            s.ctx.depthbufferHandle = RealDevice::TARGET_INVALID;
            s.draw(cube, Mtx4::Translation(0.0f, 0.0f, -8.0f), blue);   // dal, a presto pres
            // hloubka jineho rozmeru se nepouzije a obraz nezmensi
            s.ctx.depthbufferHandle = s.device.targetCreate(RenderTargetDescriptor::Depthbuffer32F(64, 48));
            s.draw(cube, Mtx4::Translation(1.0f, 1.0f, -9.0f), green);
            s.ctx.depthbufferHandle = s.depth;
            s.draw(cube, Mtx4::Translation(0.0f, -1.0f, -7.0f), white);
        });

        compareWithDib("podlaha pres near rovinu", 20, [&](auto& s) {
            const auto floor = s.add(MeshFactory::CreateQuad(80.0f));
            s.draw(floor, Mtx4::Translation(0.0f, -1.0f, 0.0f) * lying, orange);
            s.draw(floor, Mtx4::Translation(3.0f, 0.0f, 0.0f) * Mtx4::RotationY(-1.3f), blue);   // stena vedle kamery
        });

        compareWithDib("teren se zakrivenim", 60, [&](auto& s) {
            const auto terrain = s.add(MeshFactory::CreateGridHeightmap(33, 2.0f, 3.0f, 7u, 16.0f));
            s.ctx.setView(Mtx4::RotationX(0.2f));
            s.ctx.lightX = 0.5f; s.ctx.lightY = 0.6f; s.ctx.lightZ = 0.3f;
            s.ctx.earthBend = 0.004f;
            s.ctx.vertexShader = Assets::VertexShaderId::EarthCurvature;
            s.draw(terrain, Mtx4::Translation(-32.0f, -4.0f, 8.0f) * lying, green);
        });

        compareWithDib("viewport", 60, [&](auto& s) {
            const auto cube = s.add(MeshFactory::CreateCube(2.0f));
            s.ctx.setViewport({ 150, 20, 120, 90 });
            s.draw(cube, Mtx4::Translation(2.3f, 0.5f, -5.0f) * Mtx4::RotationY(0.4f), orange);   // presahuje viewport
            s.draw(cube, Mtx4::Translation(-6.0f, 0.0f, -5.0f), blue);                          // cela vedle: nekresli se
            s.device.drawAxis(s.ctx, Mtx4::Translation(-0.5f, -0.5f, -4.0f) * Mtx4::Scaling(9.0f));   // orizne se viewportem
            s.ctx.setViewport({ 0, 0, kSceneW, kSceneH });
            s.draw(cube, Mtx4::Translation(-2.5f, -1.5f, -7.0f), green);
        });

        compareWithDib("draty a osy", 1300, [&](auto& s) {
            const auto cube = s.add(MeshFactory::CreateCube(2.0f));
            const auto ball = s.add(MeshFactory::CreateIcosphere(1.0f, 1));
            const Mtx4 model = Mtx4::Translation(0.0f, 0.0f, -6.0f) * Mtx4::RotationY(0.5f) * Mtx4::RotationX(0.3f);
            s.draw(cube, model, orange);
            s.ctx.fragmentShader = FragmentShaderId::Solid;
            s.draw(ball, model * Mtx4::Scaling(0.8f), white, true);          // uvnitr krychle, a presto je videt
            s.device.drawAxis(s.ctx, model * Mtx4::Scaling(2.4f));
            s.draw(cube, Mtx4::Translation(4.0f, 0.0f, -6.0f), blue, true);  // trci ze zaberu
            s.draw(cube, Mtx4::Translation(-3.0f, 1.0f, -8.0f), green);      // po dratech se zase plni
        }, 2);

        compareWithDib("po zmene rozmeru", 20, [&](auto& s) {
            const auto cube = s.add(MeshFactory::CreateCube(2.0f));
            s.draw(cube, Mtx4::Translation(0.0f, 0.0f, -5.0f), orange);
            s.device.targetResize(s.color, 200, 160);
            s.device.targetResize(s.depth, 200, 160);
            s.ctx.setViewport({ 0, 0, 200, 160 });
            s.device.clear(s.ctx);
            s.draw(cube, Mtx4::Translation(1.0f, 0.5f, -6.0f), blue);
            s.draw(Assets::MeshHandle{ 77, 0 }, Mtx4::Identity(), white);    // neznamy mesh se preskoci
        });
        check(logged("selhal") == 0, "sceny: ovladac nenahlasil zadnou chybu");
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
            testScenes();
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
