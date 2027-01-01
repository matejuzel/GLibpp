// Selhani backendu (backlog Chyba-3, pravidla v CLAUDE.md "Errors and
// reporting"): co slibuje GuardedBackend a FramePipeline, kdyz backend nemuze
// vytvorit target, zmenit jeho rozmer nebo nakreslit.
//
//  - Pri startu (targetCreate, meshRegister, textureRegister) projde
//    vyjimka ven.
//  - Za behu (targetResize, drawMesh, drawMeshBatch) vyjimka ven neprojde:
//    volani vrati neuspech, puvodni target zustane a selhani se nahlasi
//    pres Core::Log - opakovane jen jednou, dalsi az po uspechu.
//  - FramePipeline::resize si pri neuspechu handly neprepise; povedeny target
//    vrati na rozmer nepovedeneho, a kdyz selze i to, zmensi viewport na
//    cast spolecnou obema targetum.
//
// Vetsina se testuje na FALESNEM backendu postavenem na skutecnem
// GuardedBackend: jeho target hodi vyjimku, kdyz se to testu hodi, takze jde
// vyvolat i selhani jen jednoho ze dvou targetu. Ze skutecneho DIB backendu
// pri nemoznem rozmeru opravdu hodi a puvodni target necha byt, overuje
// posledni cast.
//
// Stejny backend slouzi i pro plny draw list (Stabilita-5): test si assert
// porusenych kontraktu vypne (ScopedContractAssertsOff), takze vidi chovani
// z Release - commandy navic se zahodi a zapocitaji a FramePipeline to
// jednou nahlasi.
//
// Pozn.: kdyby vyjimka z noexcept funkce prece jen vysla ven, testovaci
// program skonci (std::terminate) - i to je neuspech.

#define NOMINMAX          // jinak makra min/max z windows.h rozbiji std::min/std::max
#include <windows.h>

#include <cstdint>
#include <cstring>
#include <new>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

#include "HeapOps.h"
#include "RenderTargetDescriptor.h"
#include "Viewport.h"
#include "Color.h"
#include "DrawCommand.h"
#include "DrawListSubmit.h"
#include "DrawingState.h"
#include "GuardedBackend.h"
#include "TextureUpload.h"
#include "RenderTargetBase.h"
#include "ResourceManager.h"
#include "BackendDefaults.h"
#include "GuardedBackendDIB.h"
#include "FramePipeline.h"
#include "LogicSnapshot.h"
#include "Log.h"
#include "Contract.h"
#include "MeshFactory.h"

#include "TestRunner.h"

using namespace GLibpp;
using GLibppTests::check;
using Render::RenderTargetDescriptor;

// ---- falesny backend: selze, kdyz mu to test nakaze ----
namespace BackendFailuresTest
{

    // co ma selhat (nastavuje test, nuluje reset())
    struct FailSwitches
    {
        bool colorTarget = false;   // vznik barevneho targetu
        bool depthTarget = false;   // vznik hloubkoveho targetu
        bool draw = false;          // kresleni
        bool upload = false;        // meshRegister / textureRegister
        bool uploadEnd = false;     // uploadFinish

        // kolik barevnych targetu / kresleni se jeste povede, nez dalsi
        // selze (-1 = bez omezeni)
        int colorTargetsLeft = -1;
        int drawsLeft = -1;

        // hazet vyjimku, ktera neni std::exception
        bool nonStd = false;

        void reset()
        {
            *this = FailSwitches{};
        }
    };
    inline FailSwitches fail;

    [[noreturn]] inline void throwFailure(const char* message)
    {
        if (fail.nonStd)
        {
            throw 42;
        }
        throw std::runtime_error(message);
    }

    // true = tahle operace ma selhat; jinak odecte jednu z povolenych
    inline bool shouldFail(bool always, int& left)
    {
        if (always || left == 0)
        {
            return true;
        }
        if (left > 0)
        {
            --left;
        }
        return false;
    }

    // target nese jen popis; kdyz ma selhat, konstruktor hodi (stejne jako
    // RenderTargetDIB pri nemoznem rozmeru)
    class FailingTarget : public Render::RenderTargetBase
    {
    public:
        bool usable = true;   // false = target bez pameti (jako rozbity target CUDA)

        bool isUsable() const noexcept
        {
            return usable;
        }

        explicit FailingTarget(const RenderTargetDescriptor& d)
            : RenderTargetBase(d)
        {
            if (Render::isDepthFormat(d.format))
            {
                if (fail.depthTarget)
                {
                    throwFailure("testovaci selhani hloubkoveho targetu");
                }
            }
            else if (shouldFail(fail.colorTarget, fail.colorTargetsLeft))
            {
                throwFailure("testovaci selhani barevneho targetu");
            }
        }
    };

    class FailingBackend : public Render::BackendDefaults
    {
        Render::TargetRegistry<FailingTarget> targets;

    public:
        using Target = FailingTarget;
        static constexpr const char* kBackendName = "SELHAVAJICI";

        // co backend udelal; nuluje se se vznikem dalsiho
        static inline int drawnMeshes = 0;   // kolik meshu se opravdu nakreslilo
        static inline int resizes = 0;       // kolikrat engine chtel zmenit rozmer targetu
        static inline int clears = 0;        // kolik commandu Clear se prehralo
        static inline std::vector<uint32_t> batches;   // velikosti davek, jak prisly

        FailingBackend()
        {
            drawnMeshes = resizes = clears = 0;
            batches.clear();
        }

        // stejne jako CUDA: vznik i zmena rozmeru jdou pres StableRegistry
        TargetHandle targetCreate(const RenderTargetDescriptor& d)
        {
            return targets.add(d);
        }

        TargetHandle targetResize(TargetHandle h, uint32_t width, uint32_t height)
        {
            ++resizes;
            if (!targets.isValid(h) || width == 0 || height == 0)
            {
                return TARGET_INVALID;
            }
            RenderTargetDescriptor d = targets.get(h).descriptor;
            d.width = width;
            d.height = height;
            targets.reset(h, d);
            return h;
        }

        Target& targetGet(TargetHandle h)
        {
            if (!targets.isValid(h))
            {
                throw std::runtime_error("neplatny handle");
            }
            return targets.get(h);
        }

        bool targetIsValid(TargetHandle h) const noexcept
        {
            return targets.isValid(h);
        }

        void drawMesh(const Render::DrawingState&, Assets::MeshHandle, const Mtx4&, const Core::Color&, bool)
        {
            if (shouldFail(fail.draw, fail.drawsLeft))
            {
                throwFailure("testovaci selhani kresleni");
            }
            ++drawnMeshes;
        }

        void drawMeshBatch(const Render::DrawingState& drawingState, Assets::MeshHandle h, const Render::MeshDrawItem* items, uint32_t count, bool wired)
        {
            batches.push_back(count);
            Render::drawMeshesOneByOne(*this, drawingState, h, items, count, wired);
        }

        void drawAxis(const Render::DrawingState&, const Mtx4&) {}

        void uploadFinish()
        {
            if (fail.uploadEnd)
            {
                throw std::bad_alloc();
            }
        }

        void clear(const Render::DrawingState&) noexcept
        {
            ++clears;
        }

        Render::DrawingState createDrawingState() noexcept
        {
            return Render::DrawingState{};
        }

        Render::PresentImage finishFrame(TargetHandle) noexcept
        {
            return {};
        }

        void meshRegister(Assets::MeshHandle, const Geometry::MeshData&)
        {
            if (fail.upload)
            {
                throw std::bad_alloc();
            }
        }

        void textureRegister(Assets::TextureHandle, const Assets::TextureData&)
        {
            if (fail.upload)
            {
                throw std::bad_alloc();
            }
        }
    };

    using GuardedFailingBackend = Render::GuardedBackend<FailingBackend>;

    // ---- kontrakt backendu (koncept RenderBackend, Engine-11) ----
    // Jen povinne metody; zbytek vychozi z BackendDefaults.
    struct SmallTarget : Render::RenderTargetBase
    {
        explicit SmallTarget(const RenderTargetDescriptor& d) : RenderTargetBase(d) {}
    };
    struct SmallBackend : Render::BackendDefaults
    {
        using Target = SmallTarget;
        static constexpr const char* kBackendName = "MALY";

        Render::TargetRegistry<SmallTarget> targets;
        static inline std::vector<bool> stats;               // volani frameStatsEnable
        static inline std::vector<std::string> drawn;        // "<cervena barvy>"

        SmallBackend()
        {
            stats.clear();
            drawn.clear();
        }

        TargetHandle targetCreate(const RenderTargetDescriptor& d)
        {
            return targets.add(d);
        }

        TargetHandle targetResize(TargetHandle, uint32_t, uint32_t)
        {
            return TARGET_INVALID;
        }

        Target& targetGet(TargetHandle h)
        {
            return targets.get(h);
        }

        bool targetIsValid(TargetHandle h) const noexcept
        {
            return targets.isValid(h);
        }

        Render::DrawingState createDrawingState() noexcept
        {
            return {};
        }

        void clear(const Render::DrawingState&) noexcept {}

        void drawMesh(const Render::DrawingState&, Assets::MeshHandle, const Mtx4& m, const Core::Color& c, bool wired)
        {
            drawn.push_back(std::to_string(int(m.data[3])) + "/" + std::to_string(c.r) + (wired ? " drat" : ""));
        }

        void drawMeshBatch(const Render::DrawingState& drawingState, Assets::MeshHandle h, const Render::MeshDrawItem* items, uint32_t count, bool wired)
        {
            Render::drawMeshesOneByOne(*this, drawingState, h, items, count, wired);
        }

        void drawAxis(const Render::DrawingState&, const Mtx4&) {}

        Render::PresentImage finishFrame(TargetHandle) noexcept
        {
            return {};
        }

        void frameStatsEnable(bool on) noexcept
        {
            stats.push_back(on);
        }
    };

    // tri chyby, ktere ma koncept odmitnout
    struct WithoutDraw : SmallBackend
    {
        void drawMesh() = delete;
    };

    struct ThrowingClear : SmallBackend
    {
        void clear(const Render::DrawingState&) {}
    };

    // chybi retired
    struct WrongOptional : SmallBackend
    {
        void textureEvict(Assets::TextureHandle) noexcept {}
    };

    // jmeno, ktere neni zname pri prekladu
    struct RuntimeName : SmallBackend
    {
        static inline const char* kBackendName = "ZA BEHU";
    };

    // backend s vlastnim nahravacem textur: zapojit musi umet, co nahravac vyrobi
    struct SmallStaged
    {
        int id = 0;
    };

    struct SmallUploader
    {
        SmallStaged stage(Render::PreparedTexture&&) noexcept
        {
            return { 7 };
        }
    };

    struct WithoutAttach : SmallBackend
    {
        using TextureUploader = SmallUploader;
    };

    struct UploadingBackend : WithoutAttach
    {
        static inline int attached = 0;

        bool textureAttach(Assets::TextureHandle, SmallStaged&& s)
        {
            attached = s.id;
            return true;
        }
    };

}

namespace BackendFailuresTest
{

    // ---- hra pro FramePipeline: nic nekresli ----
    struct EmptyState
    {
        int value = 0;

        friend EmptyState Slerp(const EmptyState& a, const EmptyState&, float)
        {
            return a;
        }
    };

    struct EmptyGame
    {
        using State = EmptyState;

        size_t drawListCapacity() const
        {
            return 4;
        }

        void buildDrawList(Render::DrawList&, const EmptyState&, const Render::FrameInfo&) const {}
    };

    using FailingPipeline = Render::FramePipeline<GuardedFailingBackend, EmptyGame>;

    // ---- hra, ktera vytvori zadany pocet commandu (Clear) ----
    struct CountingGame
    {
        using State = EmptyState;
        static constexpr size_t kCapacity = 4;

        size_t drawListCapacity() const
        {
            return kCapacity;
        }

        int commands = 0;             // kolik commandu vytvori pristi snimek (meni test)
        bool unknownTarget = false;   // snimek navaze target, ktery backend nezna (chyba hry)

        void buildDrawList(Render::DrawList& out, const EmptyState&, const Render::FrameInfo&) const
        {
            if (unknownTarget)
            {
                out.setFramebuffer(GuardedFailingBackend::TargetHandle{ 40, 0 });
            }
            for (int i = 0; i < commands; ++i)
            {
                out.clear(Core::Color::Black());
            }
        }
    };

    // ---- hra, ktera zaplni cely draw list jednim souvislym usekem kresleni ----
    struct BatchGame
    {
        using State = EmptyState;
        static constexpr uint32_t kDraws = 6;

        size_t drawListCapacity() const
        {
            return kDraws + 1;
        }

        Assets::MeshInstance instance;

        void buildDrawList(Render::DrawList& out, const EmptyState&, const Render::FrameInfo& frame) const
        {
            out.setDepthbuffer(frame.depthbuffer);
            for (uint32_t i = 0; i < kDraws; ++i)
            {
                out.drawMesh(Mtx4::Identity(), instance);
            }
        }
    };

    // ---- hra s malym draw listem a velkou statickou sadou ----
    struct StaticSetGame
    {
        using State = EmptyState;
        static constexpr uint32_t kObjects = 50;

        size_t drawListCapacity() const
        {
            return 2;
        }

        Assets::StaticSetHandle set;

        void buildDrawList(Render::DrawList& out, const EmptyState&, const Render::FrameInfo& frame) const
        {
            out.setDepthbuffer(frame.depthbuffer);
            out.drawStatic(set);
        }
    };

    using CountingPipeline = Render::FramePipeline<GuardedFailingBackend, CountingGame>;

    // ---- hlaseni ----

    // vyprazdni globalni buffer hlaseni (v testech ho nikdo necte)
    void drainLog()
    {
        Core::Log::Buffer& buffer = Core::Log::buffer();
        Core::LogRecord r;
        while (buffer.pop(r)) {}
        buffer.takeDropped();
    }

    // Vybere z bufferu vsechna hlaseni a vrati pocet chyb, ktere obsahuji
    // oba texty (druhy muze byt prazdny).
    int takeErrors(const char* operation, const char* reason = "")
    {
        Core::Log::Buffer& buffer = Core::Log::buffer();
        Core::LogRecord r;
        int count = 0;
        while (buffer.pop(r))
        {
            if (r.level == Core::LogLevel::Error && std::strstr(r.text, operation) && std::strstr(r.text, reason))
            {
                ++count;
            }
        }
        return count;
    }

    struct Bench
    {
        GuardedFailingBackend backend;

        Bench()
        {
            fail.reset();
            drainLog();
        }

        ~Bench()
        {
            fail.reset();
        }

        bool hasSize(GuardedFailingBackend::TargetHandle h, uint32_t width, uint32_t height)
        {
            const auto& d = backend.targetGet(h).descriptor;
            return d.width == width && d.height == height;
        }
    };

    // ---- 1) pri startu vyjimka projde ven ----
    void testStartup()
    {
        Bench b;

        fail.colorTarget = true;
        bool threw = false;
        try
        {
            b.backend.targetCreate(RenderTargetDescriptor::FramebufferRGBA32bit(8, 8));
        }
        catch (const std::runtime_error&)
        {
            threw = true;
        }
        check(threw, "start: targetCreate pri selhani vyhodi vyjimku");
        fail.reset();

        Geometry::MeshData mesh = Geometry::MeshFactory::CreateQuad(1.0f);
        Assets::TextureData texture;
        texture.width = 2;
        texture.height = 2;
        texture.pixels.assign(4, 0u);

        fail.upload = true;
        bool meshThrew = false, textureThrew = false;
        try
        {
            b.backend.meshRegister(Assets::MeshHandle{ 0, 1 }, mesh);
        }
        catch (const std::bad_alloc&)
        {
            meshThrew = true;
        }
        try
        {
            b.backend.textureRegister(Assets::TextureHandle{ 0, 1 }, texture);
        }
        catch (const std::bad_alloc&)
        {
            textureThrew = true;
        }
        check(meshThrew, "start: meshRegister pri selhani vyhodi vyjimku");
        check(textureThrew, "start: textureRegister pri selhani vyhodi vyjimku");
    }

    // ---- 2) zmena rozmeru za behu ----
    void testResize()
    {
        Bench b;
        const auto color = b.backend.targetCreate(RenderTargetDescriptor::FramebufferRGBA32bit(8, 8));

        fail.colorTarget = true;
        const auto failed = b.backend.targetResize(color, 16, 16);
        check(failed == GuardedFailingBackend::TARGET_INVALID, "zmena rozmeru: pri selhani vrati TARGET_INVALID");
        check(b.hasSize(color, 8, 8), "zmena rozmeru: pri selhani zustane puvodni target se svym handlem a rozmerem");
        check(takeErrors("targetResize na 16 x 16", "testovaci selhani barevneho targetu") == 1,
            "zmena rozmeru: selhani se nahlasi jako chyba i s rozmerem a duvodem");

        b.backend.targetResize(color, 24, 24);
        check(takeErrors("") == 0, "zmena rozmeru: opakovane selhani se znovu nehlasi");

        fail.colorTarget = false;
        const auto ok = b.backend.targetResize(color, 16, 16);
        check(ok == color && b.hasSize(color, 16, 16), "zmena rozmeru: po selhani se dalsi pokus povede");
        check(takeErrors("") == 0, "zmena rozmeru: uspech se nehlasi");

        fail.colorTarget = true;
        b.backend.targetResize(color, 32, 32);
        check(takeErrors("targetResize") == 1, "zmena rozmeru: selhani po uspechu se zase nahlasi");
        check(b.hasSize(color, 16, 16), "zmena rozmeru: druhe selhani necha posledni dobry rozmer");

        // vyjimka, ktera neni std::exception, take nesmi ven
        fail.colorTarget = false;
        b.backend.targetResize(color, 8, 8);
        drainLog();
        fail.colorTarget = true;
        fail.nonStd = true;
        const auto unknown = b.backend.targetResize(color, 64, 64);
        check(unknown == GuardedFailingBackend::TARGET_INVALID && b.hasSize(color, 8, 8),
            "zmena rozmeru: i jina nez std vyjimka vrati TARGET_INVALID a target zustane");
        check(takeErrors("targetResize", "neznama vyjimka") == 1, "zmena rozmeru: jina nez std vyjimka se nahlasi");

        // Chyba-20: zmena rozmeru obrazu zachyceni ma vlastni radu hlaseni -
        // selhavajici zachyceni nezakryje selhani okna a naopak
        fail.nonStd = false;
        fail.colorTarget = false;
        b.backend.targetResize(color, 8, 8);
        drainLog();
        fail.colorTarget = true;
        const auto captured = b.backend.captureTargetResize(color, 40, 40);
        check(captured == GuardedFailingBackend::TARGET_INVALID && b.hasSize(color, 8, 8),
            "zachyceni: nepovedena zmena rozmeru obrazu vrati TARGET_INVALID a target zustane");
        check(takeErrors("zachyceni: targetResize na 40 x 40", "testovaci selhani") == 1,
            "zachyceni: selhani zmeny rozmeru obrazu se nahlasi jako zachyceni i s rozmerem");
        b.backend.targetResize(color, 48, 48);
        check(takeErrors("targetResize na 48 x 48") == 1,
            "zachyceni: selhani zmeny velikosti okna se nahlasi i behem rady selhani zachyceni");
        b.backend.captureTargetResize(color, 56, 56);
        b.backend.targetResize(color, 64, 64);
        check(takeErrors("") == 0, "zachyceni: opakovana selhani v obou radach se znovu nehlasi");
    }

    // ---- 3) kresleni za behu ----
    void testDraw()
    {
        Bench b;
        const Render::DrawingState drawingState{};
        const Assets::MeshHandle mesh{ 0, 1 };
        const Render::MeshDrawItem items[3] = {};

        fail.draw = true;
        b.backend.drawMesh(drawingState, mesh, Mtx4::Identity());
        check(takeErrors("drawMesh", "testovaci selhani kresleni") == 1, "kresleni: selhani drawMesh se nahlasi i s duvodem");

        b.backend.drawMeshBatch(drawingState, mesh, items, 3);
        check(takeErrors("") == 0, "kresleni: dalsi selhani v rade (i davky) se nehlasi");

        fail.draw = false;
        b.backend.drawMesh(drawingState, mesh, Mtx4::Identity());
        check(FailingBackend::drawnMeshes == 1, "kresleni: po selhani se dalsi kresleni provede");

        fail.draw = true;
        b.backend.drawMeshBatch(drawingState, mesh, items, 3);
        check(takeErrors("drawMeshBatch") == 1, "kresleni: selhani davky po uspechu se nahlasi");

        // uspesna davka radu selhani ukonci take
        fail.draw = false;
        b.backend.drawMeshBatch(drawingState, mesh, items, 3);
        check(FailingBackend::drawnMeshes == 4, "kresleni: po selhani se davka nakresli cela");
        fail.draw = true;
        b.backend.drawMesh(drawingState, mesh, Mtx4::Identity());
        check(takeErrors("drawMesh") == 1, "kresleni: selhani po uspesne davce se nahlasi");

        // selhani uprostred davky: co se nakreslilo, zustane, zbytek se preskoci
        fail.draw = false;
        b.backend.drawMesh(drawingState, mesh, Mtx4::Identity());
        drainLog();
        const int drawnBefore = FailingBackend::drawnMeshes;
        fail.drawsLeft = 2;
        b.backend.drawMeshBatch(drawingState, mesh, items, 3);
        check(FailingBackend::drawnMeshes == drawnBefore + 2, "kresleni: pri selhani uprostred davky zustane, co uz se nakreslilo");
        check(takeErrors("drawMeshBatch") == 1, "kresleni: selhani uprostred davky se nahlasi");

        // jina nez std vyjimka
        fail.reset();
        b.backend.drawMesh(drawingState, mesh, Mtx4::Identity());
        fail.draw = true;
        fail.nonStd = true;
        b.backend.drawMesh(drawingState, mesh, Mtx4::Identity());
        check(takeErrors("drawMesh", "neznama vyjimka") == 1, "kresleni: jina nez std vyjimka z drawMesh se nahlasi");
        fail.draw = false;
        b.backend.drawMesh(drawingState, mesh, Mtx4::Identity());
        fail.draw = true;
        b.backend.drawMeshBatch(drawingState, mesh, items, 3);
        check(takeErrors("drawMeshBatch", "neznama vyjimka") == 1, "kresleni: jina nez std vyjimka z davky se nahlasi");
        fail.reset();

        // rada selhani kresleni nesmi spolknout hlaseni o zmene rozmeru
        fail.draw = true;
        b.backend.drawMesh(drawingState, mesh, Mtx4::Identity());
        drainLog();
        const auto color = b.backend.targetCreate(RenderTargetDescriptor::FramebufferRGBA32bit(8, 8));
        fail.colorTarget = true;
        b.backend.targetResize(color, 16, 16);
        check(takeErrors("targetResize") == 1, "kresleni a zmena rozmeru: kazda rada selhani se hlasi zvlast");
    }

    // ---- kontrakt backendu ----
    void testBackendContract()
    {
        constexpr bool minimal = Render::RenderBackend<SmallBackend>, noDraw = Render::RenderBackend<WithoutDraw>,
                       throwing = Render::RenderBackend<ThrowingClear>, wrong = Render::RenderBackend<WrongOptional>;
        check(minimal, "koncept backendu: staci povinne metody, zbytek je vychozi");
        check(!noDraw, "koncept backendu: bez povinne metody neprojde");
        check(!throwing, "koncept backendu: metoda, ktera nesmi hazet, musi byt noexcept");
        check(!wrong, "koncept backendu: nepovinna metoda se spatnymi parametry neprojde (nepouzije se tise vychozi)");

        constexpr bool runtimeName = Render::RenderBackend<RuntimeName>, noAttach = Render::RenderBackend<WithoutAttach>,
                       uploading = Render::RenderBackend<UploadingBackend>;
        check(!runtimeName, "koncept backendu: jmeno musi byt zname pri prekladu");
        check(!noAttach && uploading, "koncept backendu: kdo ma nahravac textur, musi umet nahranou texturu zapojit");

        // obal ma nahravac sveho backendu; bez nej se nahrava pres RAM
        constexpr bool own = std::is_same_v<Render::TextureUploaderOf<Render::GuardedBackend<UploadingBackend>>::type, SmallUploader>,
                       cpu = std::is_same_v<Render::TextureUploaderOf<Render::GuardedBackend<SmallBackend>>::type, Render::CpuTextureUploader>;
        check(own && cpu, "nahravac textur: obal pouzije ten, ktery ma jeho backend");
        Render::GuardedBackend<UploadingBackend> uploader;
        check(uploader.textureAttach({ 3, 0 }, SmallStaged{ 9 }) && UploadingBackend::attached == 9,
            "nahravac textur: nahranou texturu dostane backend");

        Render::GuardedBackend<SmallBackend> backend;
        const auto target = backend.targetCreate(RenderTargetDescriptor::FramebufferRGBA32bit(4, 4));
        const Assets::TextureHandle slot{ 3, 0 };
        check(backend.targetIsValid(target) && backend.pendingFrame().empty() && backend.textureTargetGet(slot) == Render::TARGET_INVALID
            && !backend.textureResident(slot) && backend.frameStatsTake().trianglesSubmitted == 0,
            "vychozi chovani: nic nezbyva, nic nedrzi, nic nepocita");
        drainLog();
        check(!backend.textureStream(slot, {}) && takeErrors("textureStream") == 1, "vychozi chovani: streamovani odmitne a ohlasi se to");

        const Render::MeshDrawItem items[3] = { { Mtx4::Translation(1, 0, 0), Core::Color(10, 0, 0) },
                                                { Mtx4::Translation(2, 0, 0), Core::Color(20, 0, 0) },
                                                { Mtx4::Translation(3, 0, 0), Core::Color(30, 0, 0) } };
        backend.drawMeshBatch(backend.createDrawingState(), { 0, 0 }, items, 3, true);
        check(SmallBackend::drawn == std::vector<std::string>{ "1/10 drat", "2/20 drat", "3/30 drat" },
            "davka po jedne: kazda instance jednou, se svym mistem i barvou");

        backend.frameStatsEnable(false);
        backend.frameStatsEnable(true);
        backend.frameStatsEnable(true);
        backend.frameStatsEnable(false);
        check(SmallBackend::stats == std::vector<bool>{ true, false } && !backend.frameStatsEnabled(),
            "statistika: backend se dozvi jen skutecnou zmenu");
    }

    // ---- 4) FramePipeline ----
    void testFramePipeline()
    {
        Bench b;
        Assets::ResourceManager resources;
        const EmptyGame game;
        Render::LogicSnapshotBuffer<EmptyState> states;

        fail.depthTarget = true;
        bool threw = false;
        try
        {
            FailingPipeline p(b.backend, resources, game, states, 60.0, 100, 80);
        }
        catch (const std::runtime_error&)
        {
            threw = true;
        }
        check(threw, "FramePipeline: kdyz target pri startu nevznikne, konstruktor vyhodi vyjimku");
        fail.reset();

        FailingPipeline pipeline(b.backend, resources, game, states, 60.0, 100, 80);
        pipeline.uploadResources();
        const auto before = pipeline.frameInfo();
        drainLog();

        auto viewportIs = [&](uint32_t w, uint32_t h)
        {
            const auto v = pipeline.frameInfo().viewport;
            return v.x == 0 && v.y == 0 && v.width == w && v.height == h;
        };
        auto sameHandles = [&]()
        {
            const auto now = pipeline.frameInfo();
            return now.framebuffer == before.framebuffer && now.depthbuffer == before.depthbuffer;
        };

        // hloubka selze: barva se vrati na rozmer hloubky, vse zustane ve stare velikosti
        fail.depthTarget = true;
        check(!pipeline.resize(200, 160), "FramePipeline: resize pri selhani vrati false");
        check(sameHandles(), "FramePipeline: pri selhani zustanou handly obou targetu");
        if (!sameHandles())
        {
            return;   // dalsi kontroly by cetly neplatne handly
        }
        check(b.hasSize(before.framebuffer, 100, 80) && b.hasSize(before.depthbuffer, 100, 80),
            "FramePipeline: kdyz selze hloubka, barva se vrati na jeji rozmer");
        check(viewportIs(100, 80), "FramePipeline: po selhani hloubky zustane viewport ve stare velikosti");
        check(takeErrors("targetResize") == 1, "FramePipeline: selhani nahlasi backend");

        // barva selze: hloubka se vrati na rozmer barvy
        fail.reset();
        fail.colorTarget = true;
        check(!pipeline.resize(200, 160), "FramePipeline: resize pri selhani barvy vrati false");
        check(b.hasSize(before.framebuffer, 100, 80) && b.hasSize(before.depthbuffer, 100, 80) && viewportIs(100, 80),
            "FramePipeline: kdyz selze barva, hloubka se vrati na jeji rozmer");

        // selze i vraceni: viewport je cast spolecna obema targetum
        fail.reset();
        fail.depthTarget = true;
        fail.colorTargetsLeft = 1;    // zmena barvy se povede, jeji vraceni ne
        check(!pipeline.resize(200, 160), "FramePipeline: resize vrati false, i kdyz selze vraceni");
        check(b.hasSize(before.framebuffer, 200, 160) && b.hasSize(before.depthbuffer, 100, 80),
            "FramePipeline: kdyz selze i vraceni, barva zustane s novym rozmerem");
        check(viewportIs(100, 80), "FramePipeline: kdyz selze i vraceni, viewport je cast spolecna obema (zvetseni)");

        fail.colorTargetsLeft = 1;
        check(!pipeline.resize(50, 120), "FramePipeline: resize vrati false, i kdyz selze vraceni (podruhe)");
        check(viewportIs(50, 80), "FramePipeline: viewport je cast spolecna obema targetum (kazdy rozmer zvlast)");

        // jen jeden target ma pozadovany rozmer: zmena se nesmi preskocit
        fail.reset();
        check(pipeline.resize(50, 120) && b.hasSize(before.framebuffer, 50, 120) && b.hasSize(before.depthbuffer, 50, 120)
            && viewportIs(50, 120), "FramePipeline: kdyz ma rozmer jen barva, hloubka se dorovna");

        // target bez pameti se postavi znovu, i kdyz rozmer uz ma (Chyba-14)
        check(!pipeline.needsResize(50, 120) && !pipeline.needsResize(0, 120) && pipeline.needsResize(50, 121),
            "FramePipeline: needsResize jen pro jiny nenulovy rozmer");
        const int resizesBefore = FailingBackend::resizes;
        check(pipeline.resize(50, 120) && FailingBackend::resizes == resizesBefore,
            "FramePipeline: stejny rozmer se do backendu vubec neposle");
        b.backend.targetGet(before.depthbuffer).usable = false;
        check(pipeline.needsResize(50, 120) && pipeline.resize(50, 120) && b.backend.targetGet(before.depthbuffer).usable,
            "FramePipeline: target bez pameti se postavi znovu i ve stejnem rozmeru");

        // obnova
        check(pipeline.resize(120, 90), "FramePipeline: resize po obnove vrati true");
        check(b.hasSize(before.framebuffer, 120, 90) && b.hasSize(before.depthbuffer, 120, 90) && viewportIs(120, 90),
            "FramePipeline: po obnove maji oba targety i viewport novy rozmer");

        // selzou oba: vsechno zustane
        fail.colorTarget = true;
        fail.depthTarget = true;
        check(!pipeline.resize(300, 300), "FramePipeline: resize vrati false, kdyz selzou oba targety");
        check(sameHandles() && b.hasSize(before.framebuffer, 120, 90) && b.hasSize(before.depthbuffer, 120, 90)
            && viewportIs(120, 90), "FramePipeline: kdyz selzou oba, targety i viewport zustanou");

        // nulovy rozmer se ignoruje a nic nehlasi
        fail.reset();
        drainLog();
        check(!pipeline.resize(0, 90), "FramePipeline: nulovy rozmer vrati false");
        check(viewportIs(120, 90) && takeErrors("") == 0, "FramePipeline: nulovy rozmer nic nezmeni ani nehlasi");

        // nahrani assetu pri startu: vyjimka z backendu projde ven
        Assets::ResourceManager withMesh;
        withMesh.meshRegister(Geometry::MeshFactory::CreateQuad(1.0f));
        FailingPipeline second(b.backend, withMesh, game, states, 60.0, 100, 80);
        fail.upload = true;
        bool uploadThrew = false;
        try
        {
            second.uploadResources();
        }
        catch (const std::bad_alloc&)
        {
            uploadThrew = true;
        }
        check(uploadThrew, "FramePipeline: kdyz backend asset nenahraje, uploadResources vyhodi vyjimku");

        // totez, kdyz se nepovede az dokonceni posledni davky
        fail.reset();
        Assets::ResourceManager finished;
        FailingPipeline third(b.backend, finished, game, states, 60.0, 100, 80);
        fail.uploadEnd = true;
        bool finishThrew = false;
        try
        {
            third.uploadResources();
        }
        catch (const std::bad_alloc&)
        {
            finishThrew = true;
        }
        check(finishThrew, "FramePipeline: kdyz backend nahrani nedokonci, uploadResources vyhodi vyjimku");
    }

    // ---- 5) plny draw list (chovani z Release, Stabilita-5) ----
    void testDrawListOverflow()
    {
        // plny seznam je chyba hry: v Debug assert, test chce videt Release
        // (samotny vypinac hlida test_contract.cpp)
        Core::ScopedContractAssertsOff releaseBehaviour;

        // samotny seznam: co se nevejde, zahodi a zapocita. Pole commandu je
        // od Engine-1 na halde; zapis za jeho konec by v Debug odhalila halda
        // CRT pri uvolneni (proces by skoncil).
        {
            Render::DrawList list{ 2 };
            list.clear(Core::Color::Black());
            list.setDebugTint(true);
            list.drawAxis(Mtx4::Identity());
            check(list.size() == 2,
                "draw list: prvni command navic se nezapise (velikost zustane)");
            list.clear(Core::Color::White());
            const bool kept = list.size() == 2
                && list.begin()[0].kind == Render::DrawList::Kind::Clear
                && list.begin()[1].kind == Render::DrawList::Kind::SetDebugTint;
            check(kept, "draw list: plny seznam si necha prvni commandy a dalsi nepridava");
            check(list.dropped() == 2, "draw list: zahozene commandy se zapocitaji");
            list.reset();
            check(list.size() == 0 && list.dropped() == 0, "draw list: reset vynuluje i pocet zahozenych");
        }

        // krok snimku: prehraje, co se veslo, a preteceni nahlasi jednou za beh
        Bench b;
        Assets::ResourceManager resources;
        CountingGame game;
        Render::LogicSnapshotBuffer<EmptyState> states;
        CountingPipeline pipeline(b.backend, resources, game, states, 60.0, 16, 16);
        pipeline.uploadResources();
        drainLog();

        game.commands = int(CountingGame::kCapacity);
        pipeline.step(0.0);
        check(FailingBackend::clears == 4 && takeErrors("") == 0, "snimek: plny, ale nepreteceny draw list se nehlasi");

        FailingBackend::clears = 0;
        game.commands = int(CountingGame::kCapacity) + 3;
        pipeline.step(0.0);
        check(FailingBackend::clears == 4, "snimek: z precteneho draw listu se prehraje, co se veslo");
        check(takeErrors("snimek 2", "kapacita 4, zahozeno 3") == 1,
            "snimek: preteceni se nahlasi i s cislem snimku, kapacitou a poctem zahozenych");

        pipeline.step(0.0);
        check(takeErrors("") == 0, "snimek: dalsi preteceni se uz nehlasi");

        game.commands = 1;
        FailingBackend::clears = 0;
        pipeline.step(0.0);
        check(FailingBackend::clears == 1, "snimek: po preteceni se dalsi snimek prehraje cely (seznam se vyprazdni)");

        // chyba hry v draw listu (Stabilita-6), ktera se opakuje kazdy snimek,
        // se za beh nahlasi jednou: krok si pamatuje, co uz prehrani nahlasilo
        drainLog();
        game.commands = 0;
        game.unknownTarget = true;
        for (int frame = 0; frame < 3; ++frame)
        {
            pipeline.step(0.0);
        }
        check(takeErrors("SetFramebuffer s targetem") == 1,
            "snimek: chyba hry opakovana kazdy snimek se nahlasi jednou za beh");
    }

    // ---- 5b) krok snimku da prehrani arenu na cely draw list (Test-13) ----
    // S mensi arenou by obraz vysel stejne, jen by se usek rozpadl na vic davek.
    void testBatchArena()
    {
        Bench b;
        Assets::ResourceManager resources;
        BatchGame game;
        game.instance.mesh = resources.meshRegister(Geometry::MeshFactory::CreateQuad(0.5f));
        Render::LogicSnapshotBuffer<EmptyState> states;
        Render::FramePipeline<GuardedFailingBackend, BatchGame> pipeline(b.backend, resources, game, states, 60.0, 16, 16);
        pipeline.uploadResources();
        pipeline.step(0.0);
        check(FailingBackend::batches == std::vector<uint32_t>{ BatchGame::kDraws } && FailingBackend::drawnMeshes == int(BatchGame::kDraws),
            "snimek: souvisly usek pres cely draw list jde backendu jednou davkou");

        // staticka sada je jeden command, davka z ni ale muze byt vetsi nez cely draw list
        Bench s;
        Assets::ResourceManager baked;
        StaticSetGame setGame;
        const Assets::MeshInstance object{ .mesh = baked.meshRegister(Geometry::MeshFactory::CreateQuad(0.5f)) };
        setGame.set = baked.staticSetRegister(std::vector<Assets::MeshInstance>(StaticSetGame::kObjects, object));
        Render::LogicSnapshotBuffer<EmptyState> setStates;
        Render::FramePipeline<GuardedFailingBackend, StaticSetGame> setPipeline(s.backend, baked, setGame, setStates, 60.0, 16, 16);
        setPipeline.uploadResources();
        setPipeline.step(0.0);
        check(FailingBackend::batches == std::vector<uint32_t>{ StaticSetGame::kObjects },
            "snimek: staticka sada jde backendu jednou davkou, i kdyz je draw list mensi");
    }

    // ---- 6) skutecny DIB backend ----
    void testGuardedBackendDIB()
    {
        fail.reset();
        drainLog();

        Render::GuardedBackendDIB backend;
        const auto color = backend.targetCreate(RenderTargetDescriptor::FramebufferRGBA32bit(16, 16));
        const auto depth = backend.targetCreate(RenderTargetDescriptor::Depthbuffer32F(16, 16));
        for (uint32_t i = 0; i < 16 * 16; ++i)
        {
            backend.targetGet(color).framebuffer[i] = i;
        }

        // rozmer, ktery nevznikne: pole pixelu i hloubek
        // delsi nez max_size
        constexpr uint32_t kImpossible = 0xFFFFFFFFu;
        const auto c = backend.targetResize(color, kImpossible, kImpossible);
        const auto d = backend.targetResize(depth, kImpossible, kImpossible);
        check(c == Render::GuardedBackendDIB::TARGET_INVALID && d == Render::GuardedBackendDIB::TARGET_INVALID,
            "DIB: nemozny rozmer vrati TARGET_INVALID");

        const auto& colorTarget = backend.targetGet(color);
        const auto& depthTarget = backend.targetGet(depth);
        bool pixelsKept = colorTarget.framebuffer != nullptr;
        for (uint32_t i = 0; pixelsKept && i < 16 * 16; ++i)
        {
            pixelsKept = colorTarget.framebuffer[i] == i;
        }
        check(colorTarget.descriptor.width == 16 && colorTarget.descriptor.height == 16 && pixelsKept,
            "DIB: barevny target zustane s puvodnim rozmerem i obsahem");
        check(depthTarget.descriptor.width == 16 && depthTarget.descriptor.height == 16
            && depthTarget.depthbuffer.size() == 16 * 16,
            "DIB: hloubkovy target zustane s puvodnim rozmerem");
        check(takeErrors("targetResize") == 1, "DIB: selhani se nahlasi (jednou za radu)");

        const auto ok = backend.targetResize(color, 32, 8);
        check(ok == color && backend.targetGet(color).descriptor.width == 32,
            "DIB: po selhani se dalsi zmena rozmeru povede");

        // tazeni okraje okna (Chyba-30): do uz pouzite velikosti bez haldy, a
        // zvetsovani po krocich alokuje jen obcas
        const auto cleared = [&](uint32_t w, uint32_t h)
        {
            const auto& ct = backend.targetGet(color);
            const auto& dt = backend.targetGet(depth);
            bool ok = ct.descriptor.width == w && ct.descriptor.height == h && dt.descriptor.width == w && dt.descriptor.height == h
                && dt.isDepthUsable() && ct.isColorUsable();
            for (uint32_t i = 0; ok && i < w * h; ++i)
            {
                ok = ct.framebuffer[i] == 0 && dt.depthbuffer[i] == 0.0f;
            }
            return ok;
        };
        const auto both = [&](uint32_t w, uint32_t h)
        {
            backend.targetResize(color, w, h);
            backend.targetResize(depth, w, h);
        };
        both(64, 48);
        for (uint32_t i = 0; i < 64 * 48; ++i)
        {
            backend.targetGet(color).framebuffer[i] = 7;
            backend.targetGet(depth).depthbuffer[i] = 7.0f;
        }
        long ops = -1;
        {
            GLibppTests::HeapOpsScope heap;
            both(40, 30);
            both(48, 64);
            ops = heap.ops();
        }
        check(ops == 0 && cleared(48, 64), "DIB: zmena rozmeru v ramci uz pouzite pameti nealokuje a obsah je vynulovany");

        int grown = 0;
        for (uint32_t w = 65; w <= 164; ++w)
        {
            GLibppTests::HeapOpsScope heap;
            both(w, 48);
            if (heap.ops() != 0)
            {
                ++grown;
            }
        }
        check(grown > 0 && grown <= 4 && cleared(164, 48),
            "DIB: zvetsovani po krocich alokuje jen obcas (" + std::to_string(grown) + " ze 100 kroku)");

        // skutecny nedostatek pameti pri zvetseni: rozmer, obsah i ukazatel zustanou
        const size_t used = 164 * 48;
        for (uint32_t i = 0; i < used; ++i)
        {
            backend.targetGet(color).framebuffer[i] = i;
            backend.targetGet(depth).depthbuffer[i] = float(i);
        }
        const uint32_t* memory = backend.targetGet(color).framebuffer;
        drainLog();
        {
            GLibppTests::HeapLimitScope noMemory(4096);
            both(400, 100);
        }
        {
            const auto& ct = backend.targetGet(color);
            const auto& dt = backend.targetGet(depth);
            bool kept = ct.descriptor.width == 164 && ct.descriptor.height == 48 && ct.framebuffer == memory
                && dt.descriptor.width == 164 && dt.descriptor.height == 48 && dt.isDepthUsable();
            for (uint32_t i = 0; kept && i < used; ++i)
            {
                kept = ct.framebuffer[i] == i && dt.depthbuffer[i] == float(i);
            }
            check(kept && takeErrors("targetResize") == 1, "DIB: kdyz pri zvetseni dojde pamet, target zustane vcetne obsahu a nahlasi se to");
        }

        // na rezervu pamet neni, na presny rozmer ano (12000 hodnot; s rezervou pres 15000)
        {
            GLibppTests::HeapLimitScope tight(50000);
            both(200, 60);
        }
        check(cleared(200, 60), "DIB: kdyz pamet nestaci na rezervu, zvetsi se na presny rozmer");
    }

}

namespace GLibppTests
{

    void runBackendFailureTests()
    {
        section("Selhani backendu: start");
        BackendFailuresTest::testStartup();
        section("Selhani backendu: zmena rozmeru za behu");
        BackendFailuresTest::testResize();
        section("Selhani backendu: kresleni za behu");
        BackendFailuresTest::testDraw();
        section("Kontrakt backendu (Engine-11)");
        BackendFailuresTest::testBackendContract();
        section("Selhani backendu: FramePipeline");
        BackendFailuresTest::testFramePipeline();
        section("Plny draw list (chovani z Release)");
        BackendFailuresTest::testDrawListOverflow();
        section("Arena davek");
        BackendFailuresTest::testBatchArena();
        section("Selhani backendu: skutecne DIB");
        BackendFailuresTest::testGuardedBackendDIB();
    }

}
