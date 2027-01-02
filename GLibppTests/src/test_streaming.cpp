// Streamovani textur (backlog Streaming-12): fronta mezi dvema vlakny
// (Core::SpscQueue), streamovana mista v ulozisti (ResourceManager),
// cesta pozadavku (Render::TextureStreaming) a obsah mista v backendu DIB.
// Testy vychazeji z kontraktu v komentarich u deklaraci.

#include <atomic>
#include <cstdlib>
#include <new>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "SpscQueue.h"
#include "ResourceManager.h"
#include "TextureStreaming.h"
#include "MeshStreaming.h"
#include "GuardedBackendDIB.h"
#include "Contract.h"
#include "MeshFactory.h"
#include "FragmentShaderId.h"

#include "HeapOps.h"
#include "TestRunner.h"

using GLibppTests::check;
using GLibppTests::HeapOpsScope;

namespace Assets = GLibpp::Assets;
namespace Core = GLibpp::Core;
namespace Render = GLibpp::Render;
using Assets::TextureHandle;

// krok logiky 60 Hz a kolik takovych kroku trva prvni odstup po selhani (2 s)
constexpr double kStep = 1.0 / 60.0;
constexpr uint32_t kRetrySteps = 120;

namespace
{

    Assets::TextureData solid(uint32_t w, uint32_t h, uint32_t argb)
    {
        Assets::TextureData t;
        t.width = w;
        t.height = h;
        t.pixels.assign(size_t(w) * h, argb);
        return t;
    }

    // ---- fronta mezi dvema vlakny ----
    void testSpscQueue()
    {
        {
            Core::SpscQueue<std::string> q(3);
            check(q.capacity() == 3 && q.empty(), "spsc: nova fronta je prazdna a ma zadanou kapacitu");
            std::string out = "beze zmeny";
            check(!q.tryPop(out) && out == "beze zmeny", "spsc: z prazdne fronty se nic nevybere a vystup se nemeni");

            std::string a = "a", b = "b", c = "c", d = "d";
            check(q.tryPush(a) && q.tryPush(b) && q.tryPush(c), "spsc: do kapacity se vklada");
            check(q.full(), "spsc: plna fronta to producentovi rekne");
            check(!q.tryPush(d) && d == "d", "spsc: plna fronta vklad odmitne a prvek necha volajicimu");
            check(q.tryPop(out) && out == "a" && q.tryPop(out) && out == "b", "spsc: vybira se v poradi vkladani");
            check(q.tryPush(d), "spsc: po vyberu je misto znovu");
            check(q.tryPop(out) && out == "c" && q.tryPop(out) && out == "d" && q.empty(),
                "spsc: poradi plati i pres konec pole (kruhove)");
        }
        {
            // presun: vlastnena pamet putuje s prvkem
            Core::SpscQueue<std::unique_ptr<int>> q(2);
            auto p = std::make_unique<int>(42);
            check(q.tryPush(p) && !p, "spsc: vklad prvek presune");
            std::unique_ptr<int> out;
            check(q.tryPop(out) && out && *out == 42, "spsc: vyber vrati presunuty prvek");
        }
        {
            // dve vlakna: zadny prvek se neztrati, nezdvoji ani neprehodi
            constexpr uint32_t kCount = 200000;
            Core::SpscQueue<uint32_t> q(64);
            std::thread producer([&q]()
            {
                for (uint32_t i = 0; i < kCount; )
                {
                    uint32_t v = i;
                    if (q.tryPush(v))
                    {
                        ++i;
                    }
                }
            });
            uint32_t expected = 0;
            bool inOrder = true;
            while (expected < kCount)
            {
                uint32_t v = 0;
                if (q.tryPop(v))
                {
                    if (v != expected)
                    {
                        inOrder = false;
                    }
                    ++expected;
                }
            }
            producer.join();
            check(inOrder && q.empty(), "spsc: mezi dvema vlakny projde vsech 200 000 prvku v poradi");
        }
    }

    // ---- streamovana mista v ulozisti ----
    void testResourceSlots()
    {
        Assets::ResourceManager res;
        const TextureHandle base = res.textureRegister(solid(2, 2, 0xFF112233u));
        const TextureHandle slot = res.textureRegisterStreamed(base);
        check(slot != Assets::TEXTURE_HANDLE_INVALID && res.textureIsStreamed(slot) && !res.textureIsStreamed(base),
            "mista: streamovane misto je platny handle a pozna se, bezna textura ne");
        check(res.textureFallback(slot) == base && res.textureFallback(base) == Assets::TEXTURE_HANDLE_INVALID,
            "mista: misto nese svou nahradni texturu, bezna textura zadnou");

        uint32_t walked = 0;
        res.textureForEach([&](TextureHandle h, const Assets::TextureData&)
        {
            ++walked;
            check(h == base, "mista: upload walk vidi jen beznou texturu");
        });
        check(walked == 1, "mista: upload walk streamovane misto preskoci");

        // chyby programatora: preskoci se (Release cesta)
        Core::ScopedContractAssertsOff off;
        Assets::TextureData dyn = solid(2, 2, 0);
        dyn.dynamic = true;
        const TextureHandle dynamicTex = res.textureRegister(std::move(dyn));
        check(res.textureRegisterStreamed(Assets::TEXTURE_HANDLE_INVALID) == Assets::TEXTURE_HANDLE_INVALID,
            "mista: neplatna nahradni textura se odmitne");
        const TextureHandle better = res.textureRegisterStreamed(slot);
        check(better != Assets::TEXTURE_HANDLE_INVALID && res.textureFallback(better) == slot,
            "mista: nahradni texturou smi byt jine misto (retez kvalit)");
        check(res.textureRegisterStreamed(dynamicTex) == Assets::TEXTURE_HANDLE_INVALID,
            "mista: nahradni textura nesmi byt dynamicka");
        res.freeze();
        check(res.textureRegisterStreamed(base) == Assets::TEXTURE_HANDLE_INVALID,
            "mista: po freeze se misto neregistruje");
    }

    // backend, ktery jen zaznamenava (jako render vlakno ho vidi applyResults)
    struct RecordingBackend
    {
        struct Call
        {
            char kind;
            TextureHandle slot;
            uint32_t width;
        };

        std::vector<Call> calls;
        bool failStream = false;
        bool textureStream(TextureHandle h, Render::PreparedTexture&& t, Render::PreparedTexture* = nullptr) noexcept
        {
            calls.push_back({ 's', h, t.data.width });
            return !failStream;
        }

        void textureEvict(TextureHandle h, Render::PreparedTexture* = nullptr) noexcept
        {
            calls.push_back({ 'e', h, 0 });
        }
    };

    // Backend s vlastnim nahravacem (Streaming-13): nahrani ridi test pres
    // sdileny stav - Pending dokud test nerekne, Failed na pozadani.
    struct UploadControl
    {
        Render::StagedStatus next = Render::StagedStatus::Ready;   // stav nove nahranych
        std::vector<Render::StagedStatus*> live;                      // stavy jeste nezapojenych
        uint32_t staged = 0;
        bool uploaderEnded = false;
        int aliveWhenUploaderEnded = 0;   // kolik nahranych textur nahravac prezilo
    };
    UploadControl* gUpload = nullptr;
    int gAliveStaged = 0;                 // prave existujici obsahy nahranych textur

    struct FakeStagedContent
    {
        Render::StagedStatus status;

        explicit FakeStagedContent(Render::StagedStatus status) noexcept : status(status)
        {
            ++gAliveStaged;
        }

        FakeStagedContent(const FakeStagedContent&) = delete;
        FakeStagedContent& operator=(const FakeStagedContent&) = delete;

        ~FakeStagedContent()
        {
            --gAliveStaged;
        }
    };

    struct FakeStaged
    {
        std::unique_ptr<FakeStagedContent> state;
        uint32_t width = 0;

        Render::StagedStatus status() noexcept
        {
            return state ? state->status : Render::StagedStatus::Failed;
        }

        const char* error() const noexcept
        {
            return "test: nahrani selhalo";
        }
    };

    struct FakeUploader
    {
        FakeUploader() = default;
        FakeUploader(const FakeUploader&) = delete;
        FakeUploader& operator=(const FakeUploader&) = delete;

        ~FakeUploader()
        {
            if (gUpload)
            {
                gUpload->uploaderEnded = true;
                gUpload->aliveWhenUploaderEnded = gAliveStaged;
            }
        }

        FakeStaged stage(Render::PreparedTexture&& t) noexcept
        {
            FakeStaged s{ std::make_unique<FakeStagedContent>(gUpload->next), t.data.width };
            gUpload->live.push_back(&s.state->status);
            ++gUpload->staged;
            return s;
        }
    };

    struct AsyncBackend : RecordingBackend
    {
        using TextureUploader = FakeUploader;
        bool textureAttach(TextureHandle h, FakeStaged&& s) noexcept
        {
            calls.push_back({ 'a', h, s.width });
            return true;
        }
    };

    // nacitani podle cesty: "w<N>" = textura N x N, "chyba" = vyjimka
    Assets::TextureData fakeLoad(const std::string& path)
    {
        if (path == "chyba")
        {
            throw std::runtime_error("soubor neexistuje");
        }
        const uint32_t w = uint32_t(std::stoul(path.substr(1)));
        return solid(w, w, 0xFF00FF00u);
    }

    // ---- cesta pozadavku ----
    void testStreamingPath()
    {
        Assets::ResourceManager res;
        const TextureHandle base = res.textureRegister(solid(1, 1, 0xFF000000u));
        const TextureHandle a = res.textureRegisterStreamed(base);
        const TextureHandle b = res.textureRegisterStreamed(base);
        Render::TextureStreaming streaming(res, &fakeLoad);
        Render::TextureStreamer<RecordingBackend> streamer(streaming);
        RecordingBackend backend;

        check(streaming.load(a, "w4") && streaming.isLoadRequested(a) && !streaming.isLoadRequested(b),
            "streaming: load si misto zapamatuje");
        check(streaming.load(a, "w4"), "streaming: stejny load znovu je uspech");
        check(streamer.workOne() && !streamer.workOne(), "streaming: stejny load podruhe se do fronty nepridal (jeden pozadavek)");
        check(streamer.applyResults(backend, 2) == 1 && backend.calls.size() == 1 && backend.calls[0].kind == 's'
              && backend.calls[0].slot == a && backend.calls[0].width == 4,
            "streaming: nactena textura dojde do backendu pro sve misto");

        // poradi: load -> release -> load tehoz mista dorazi v tom poradi
        backend.calls.clear();
        check(streaming.release(a) && !streaming.isLoadRequested(a), "streaming: release misto pusti");
        check(streaming.load(a, "w8") && streaming.release(a) && streaming.load(a, "w2"), "streaming: rychle prepinani se prijme");
        while (streamer.workOne()) {}
        streamer.applyResults(backend, 10);
        check(backend.calls.size() == 4 && backend.calls[0].kind == 'e' && backend.calls[1].kind == 's' && backend.calls[1].width == 8
              && backend.calls[2].kind == 'e' && backend.calls[3].kind == 's' && backend.calls[3].width == 2,
            "streaming: pusteni a nacteni dorazi do backendu v poradi, v jakem je hra rekla");

        // release mista bez obsahu nic neposle
        backend.calls.clear();
        check(streaming.release(b) && !streamer.workOne(), "streaming: release mista bez obsahu nic neposle");

        // rozpocet snimku: nejvys N nahrani, zbytek pristi snimek
        check(streaming.load(a, "w3") && streaming.load(b, "w5"), "streaming: dve mista naraz");
        while (streamer.workOne()) {}
        backend.calls.clear();
        check(streamer.applyResults(backend, 1) == 1 && backend.calls.size() == 1 && backend.calls[0].slot == a,
            "streaming: za snimek se nahraje nejvys rozpocet");
        check(streamer.applyResults(backend, 1) == 1 && backend.calls.size() == 2 && backend.calls[1].slot == b,
            "streaming: zbytek se nahraje pristi snimek");

        // chyba nacteni: misto se vyprazdni (i kdyz melo obsah) a logika ho po
        // odstupu znovu prijme k nacteni
        backend.calls.clear();
        check(streaming.load(b, "chyba") && streamer.workOne(), "streaming: nepovedene nacteni se zpracuje");
        check(streamer.applyResults(backend, 2) == 0 && backend.calls.size() == 1 && backend.calls[0].kind == 'e' && backend.calls[0].slot == b,
            "streaming: nepovedene nacteni misto vyprazdni (kresli se nahradni textura)");
        check(streaming.isLoadRequested(b), "streaming: logika o selhani vi az na zacatku dalsiho kroku");
        streaming.beginStep(kStep);
        check(!streaming.isLoadRequested(b), "streaming: po hlaseni o selhani uz misto neni pozadovane");
        check(!streaming.load(b, "w4"), "streaming: hned po selhani se misto nenacita (odstup)");
        for (uint32_t i = 1; i < kRetrySteps; ++i)
        {
            streaming.beginStep(kStep);
        }
        check(!streaming.load(b, "w4"), "streaming: odstup trva kRetrySteps kroku");
        streaming.beginStep(kStep);
        check(streaming.load(b, "w4") && streaming.isLoadRequested(b), "streaming: po odstupu se misto zase nacita (dalsi pokus)");
        while (streamer.workOne()) {}
        streamer.applyResults(backend, 2);

        // selhani starsiho pozadavku nezrusi novejsi, ktery hra mezitim rekla
        check(streaming.release(a) && streaming.load(a, "chyba") && streamer.workOne() && streamer.workOne(),
            "streaming: priprava selhani starsiho pozadavku");
        check(streaming.load(a, "w6"), "streaming: novejsi load tehoz mista");
        streamer.applyResults(backend, 2);   // selhani pozadavku "chyba" dojde logice
        streaming.beginStep(kStep);
        check(streaming.isLoadRequested(a), "streaming: selhani starsiho pozadavku nezrusi novejsi");
        while (streamer.workOne()) {}
        streamer.applyResults(backend, 2);

        // backend texturu nenahraje: misto se vyprazdni a logika se to dozvi
        backend.calls.clear();
        backend.failStream = true;
        check(streaming.release(b) && streaming.load(b, "w7"), "streaming: priprava selhani backendu");
        while (streamer.workOne()) {}
        check(streamer.applyResults(backend, 4) == 0, "streaming: textura, kterou backend nenahral, se do rozpoctu nepocita");
        check(backend.calls.size() == 3 && backend.calls[2].kind == 'e', "streaming: po selhani backendu se misto vyprazdni");
        streaming.beginStep(kStep);
        check(!streaming.isLoadRequested(b), "streaming: selhani backendu dojde logice");
        backend.failStream = false;
        for (uint32_t i = 0; i < kRetrySteps; ++i)
        {
            streaming.beginStep(kStep);
        }

        // rozpocet snimku pocita jen nahrani - pusteni pred nim ho nevycerpa
        backend.calls.clear();
        check(streaming.release(a) && streaming.load(b, "w9"), "streaming: pusteni a nacteni za sebou");
        while (streamer.workOne()) {}
        check(streamer.applyResults(backend, 1) == 1 && backend.calls.size() == 2 && backend.calls[0].kind == 'e' && backend.calls[1].kind == 's',
            "streaming: pusteni se do rozpoctu nepocita");

        // neplatny handle: chyba programatora, preskoci se
        Core::ScopedContractAssertsOff off;
        check(!streaming.load(base, "w4") && !streaming.release(base) && !streamer.workOne(),
            "streaming: bezna textura neni misto - load i release se preskoci");
    }

    void testQueueFull()
    {
        Assets::ResourceManager res;
        const TextureHandle base = res.textureRegister(solid(1, 1, 0));
        std::vector<TextureHandle> slots;
        for (size_t i = 0; i < Render::TextureStreaming::kQueueCapacity + 1; ++i)
        {
            slots.push_back(res.textureRegisterStreamed(base));
        }
        Render::TextureStreaming streaming(res, &fakeLoad);
        Render::TextureStreamer<RecordingBackend> streamer(streaming);

        bool allAccepted = true;
        for (size_t i = 0; i < Render::TextureStreaming::kQueueCapacity; ++i)
        {
            allAccepted = streaming.load(slots[i], "w1") && allAccepted;
        }
        const TextureHandle last = slots.back();
        check(allAccepted && !streaming.load(last, "w1") && !streaming.isLoadRequested(last),
            "streaming: plna fronta load odmitne a misto se nezmeni (hra to zkusi znovu)");
        check(!streaming.release(slots[0]) && streaming.isLoadRequested(slots[0]),
            "streaming: plna fronta release odmitne a misto se nezmeni");
        // hra odmitnute volani opakuje kazdy krok: nesmi kvuli nemu alokovat
        const std::string longPath(100, 'w');
        long refusedOps = -1;
        bool refused = false;
        {
            HeapOpsScope heap;
            refused = !streaming.load(last, longPath) && !streaming.release(slots[0]);
            refusedOps = heap.ops();
        }
        check(refused && refusedOps == 0, "streaming: odmitnuty load a release na halde nic nealokuji");
        check(streamer.workOne() && streaming.load(last, "w1") && streaming.isLoadRequested(last),
            "streaming: po uvolneni fronty tentyz load projde");

        // plna fronta vysledku: pracovni vlakno vysledek podrzi a posle pozdeji
        size_t worked = 0;
        while (streamer.workOne())
        {
            ++worked;
        }
        check(worked == Render::TextureStreaming::kQueueCapacity,
            "streaming: do plne fronty vysledku se vejde jeji kapacita, dalsi vysledek se drzi");
        RecordingBackend backend;
        check(streamer.applyResults(backend, 1000) == Render::TextureStreaming::kQueueCapacity && backend.calls.size() == worked,
            "streaming: render vlakno prevezme vsechny vysledky z plne fronty");
        check(streamer.workOne() && streamer.applyResults(backend, 10) == 1 && backend.calls.back().slot == last,
            "streaming: podrzeny vysledek se posle, jakmile je ve fronte misto - nic se neztrati");
    }

    // ---- obsah mista v backendu DIB ----

    // barva stredu obrazu, kdyz se pres cely viewport nakresli quad
    // s texturou h (nearest - presna barva texelu)
    uint32_t drawnPixel(Render::GuardedBackendDIB& backend, TextureHandle h, Assets::MeshHandle quad, uint32_t px, uint32_t py);

    uint32_t drawnCenter(Render::GuardedBackendDIB& backend, TextureHandle h, Assets::MeshHandle quad)
    {
        return drawnPixel(backend, h, quad, 8, 8);
    }

    // barva pixelu (px, py) obrazu 16 x 16 po nakresleni quadu s texturou h
    uint32_t drawnPixel(Render::GuardedBackendDIB& backend, TextureHandle h, Assets::MeshHandle quad, uint32_t px, uint32_t py)
    {
        const auto color = backend.targetCreate(Render::RenderTargetDescriptor::FramebufferRGBA32bit(16, 16));
        const auto depth = backend.targetCreate(Render::RenderTargetDescriptor::Depthbuffer32F(16, 16));
        auto drawingState = backend.createDrawingState();
        drawingState.framebufferHandle = color;
        drawingState.depthbufferHandle = depth;
        drawingState.setViewport({ 0, 0, 16, 16 });
        drawingState.setProjection(Mtx4::Identity());
        drawingState.setView(Mtx4::Identity());
        drawingState.clearColor = Core::Color{ 0, 0, 0, 255 };
        backend.clear(drawingState);
        drawingState.fragmentShader = Assets::FragmentShaderId::Textured;
        drawingState.texture = h;
        backend.drawMesh(drawingState, quad, Mtx4::Identity(), Core::Color{ 255, 255, 255, 255 }, false);
        // targety zaniknou s backendem (verejne API je neodebira)
        const uint32_t c = backend.targetGet(color).framebuffer[py * 16 + px] & 0x00FFFFFFu;
        return c;
    }

    void testDibResidency()
    {
        Render::GuardedBackendDIB backend;
        Assets::ResourceManager res;
        const TextureHandle base = res.textureRegister(solid(2, 2, 0xFF0000FFu));
        const TextureHandle slot = res.textureRegisterStreamed(base);
        const Assets::MeshHandle quad = res.meshRegister(GLibpp::Geometry::MeshFactory::CreateQuad(1.0f));
        backend.meshRegister(quad, res.meshGet(quad));
        res.textureForEach([&](TextureHandle h, const Assets::TextureData& t) { backend.textureRegister(h, t); });
        res.textureStreamedForEach([&](TextureHandle h) { backend.textureReserve(h); });

        check(backend.textureResident(base) && !backend.textureResident(slot),
            "dib: bezna textura je po startu v backendu, misto ne");
        check(backend.textureStream(slot, Render::prepareTexture(solid(3, 2, 0xFF00FF00u))) && backend.textureResident(slot),
            "dib: textureStream da mistu obsah");
        check(drawnCenter(backend, slot, quad) == 0x0000FF00u, "dib: z mista se kresli nahrana textura");

        // nectvercova textura, leva a prava pulka jinak: rozmer mista ridi
        // adresaci v urovnich (prohozena sirka a vyska by cetla jinde)
        {
            Assets::TextureData halves = solid(4, 2, 0xFFFF0000u);
            for (uint32_t y = 0; y < 2; ++y)
            {
                for (uint32_t x = 2; x < 4; ++x)
                {
                    halves.pixels[y * 4 + x] = 0xFF0000FFu;
                }
            }
            backend.textureStream(slot, Render::prepareTexture(std::move(halves)));
            check(drawnPixel(backend, slot, quad, 6, 8) == 0x00FF0000u && drawnPixel(backend, slot, quad, 10, 8) == 0x000000FFu,
                "dib: nectvercove misto se vzorkuje podle sveho rozmeru (leva a prava pulka)");
            backend.textureStream(slot, Render::prepareTexture(solid(3, 2, 0xFF00FF00u)));
        }

        // zapojeni ohlaseneho mista nealokuje ani neuvolnuje; stary obsah
        // dostane volajici (uvolni ho jinde - Chyba-23)
        Render::PreparedTexture next = Render::prepareTexture(solid(5, 5, 0xFFFF0000u));
        Render::PreparedTexture retired;
        long ops = -1;
        bool streamed = false;
        {
            HeapOpsScope heap;
            streamed = backend.textureStream(slot, std::move(next), &retired);
            ops = heap.ops();
        }
        check(streamed && drawnCenter(backend, slot, quad) == 0x00FF0000u,
            "dib: dalsi textureStream obsah vymeni (i jiny rozmer)");
        check(ops == 0, "dib: zapojeni ohlaseneho mista na halde nic nealokuje ani neuvolni");
        check(!retired.levels.empty() && retired.levels.texels[0] == 0xFF00FF00u,
            "dib: vymena obsahu preda stary obsah volajicimu (retired)");

        Render::PreparedTexture evicted;
        {
            HeapOpsScope heap;
            backend.textureEvict(slot, &evicted);
            ops = heap.ops();
        }
        check(ops == 0 && !evicted.levels.empty() && evicted.levels.texels[0] == 0xFFFF0000u,
            "dib: textureEvict s retired preda obsah volajicimu, bez operace haldy");
        check(!backend.textureResident(slot) && drawnCenter(backend, slot, quad) == 0x00FFFFFFu,
            "dib: misto bez obsahu nema co vzorkovat - barva instance (nahradni texturu vaze az prehravani draw listu)");
        check(backend.textureStream(slot, Render::prepareTexture(solid(2, 2, 0xFF00FF00u))) && backend.textureResident(slot),
            "dib: bez retired backend stary obsah uvolni sam");
        backend.textureEvict(slot);
        check(!backend.textureResident(slot) && backend.textureTargetGet(slot) == Render::TARGET_INVALID && backend.textureResident(base),
            "dib: textureEvict obsah mista uvolni, bezna textura zustane");
        backend.textureEvict(slot);
        check(!backend.textureResident(slot), "dib: uvolneni mista bez obsahu nic nedela");
    }

}

namespace GLibppTests
{

    // ---- opakovane selhani: odstup roste, release radu ukonci ----
    void testRetryBackoff()
    {
        Assets::ResourceManager res;
        const TextureHandle base = res.textureRegister(solid(1, 1, 0xFF000000u));
        const TextureHandle a = res.textureRegisterStreamed(base);
        Render::TextureStreaming streaming(res, &fakeLoad);
        Render::TextureStreamer<RecordingBackend> streamer(streaming);
        RecordingBackend backend;
        constexpr uint32_t d = kRetrySteps;

        // kolik kroku po hlaseni o selhani load zase projde
        auto failAndMeasure = [&]()
        {
            check(streaming.load(a, "chyba"), "odstup: load projde");
            while (streamer.workOne()) {}
            streamer.applyResults(backend, 4);
            streaming.beginStep(kStep);
            uint32_t steps = 0;
            while (!streaming.load(a, "chyba") && steps < 100000)
            {
                streaming.beginStep(kStep);
                ++steps;
            }
            return steps;
        };
        const uint32_t first = failAndMeasure();
        const uint32_t second = failAndMeasure();
        check(first == d, "odstup: prvni selhani = kRetrySteps kroku");
        check(second == 2 * d, "odstup: druhe selhani v rade odstup zdvojnasobi");
        while (streamer.workOne()) {}
        streamer.applyResults(backend, 4);
        streaming.beginStep(kStep);
        for (uint32_t i = 0; i < 4 * d; ++i)
        {
            streaming.beginStep(kStep);
        }
        check(streaming.release(a), "odstup: release");
        const uint32_t afterRelease = failAndMeasure();
        check(afterRelease == d, "odstup: release radu selhani ukonci");
    }

    // ---- nahravani mimo render vlakno (Streaming-13) ----
    void testAsyncUpload()
    {
        static_assert(std::is_same_v<Render::TextureUploaderOf<RecordingBackend>::type, Render::CpuTextureUploader>,
            "backend bez nahravace dostane CpuTextureUploader");
        static_assert(std::is_same_v<Render::TextureUploaderOf<AsyncBackend>::type, FakeUploader>,
            "backend s Backend::TextureUploader ho pouzije");

        UploadControl control;
        gUpload = &control;
        Assets::ResourceManager res;
        const TextureHandle base = res.textureRegister(solid(1, 1, 0xFF000000u));
        const TextureHandle a = res.textureRegisterStreamed(base);
        const TextureHandle b = res.textureRegisterStreamed(base);
        Render::TextureStreaming streaming(res, &fakeLoad);
        Render::TextureStreamer<AsyncBackend> streamer(streaming);
        AsyncBackend backend;

        // nahrani bezi (Pending): render vlakno nic nezapoji a neceka
        control.next = Render::StagedStatus::Pending;
        check(streaming.load(a, "w2") && streaming.load(b, "w3"), "nahravani: dva pozadavky");
        while (streamer.workOne()) {}
        check(control.staged == 2, "nahravani: pracovni vlakno nahralo obe textury nahravacem backendu");
        check(streamer.applyResults(backend, 4) == 0 && backend.calls.empty(),
            "nahravani: dokud nahrani bezi, nic se nezapoji (a applyResults se vrati)");

        // druha dobehla drive nez prvni: poradi se drzi, ceka se na prvni
        *control.live[1] = Render::StagedStatus::Ready;
        check(streamer.applyResults(backend, 4) == 0 && backend.calls.empty(),
            "nahravani: pozdejsi vysledek nepredbehne drivejsi, ktery se jeste nahrava");
        *control.live[0] = Render::StagedStatus::Ready;
        check(streamer.applyResults(backend, 4) == 2 && backend.calls.size() == 2
              && backend.calls[0].kind == 'a' && backend.calls[0].slot == a && backend.calls[0].width == 2
              && backend.calls[1].slot == b && backend.calls[1].width == 3,
            "nahravani: hotove nahrani se zapoji (textureAttach) v poradi pozadavku");

        // nepovedene nahrani: misto se vyprazdni a logika se to dozvi
        backend.calls.clear();
        control.live.clear();
        control.next = Render::StagedStatus::Failed;
        check(streaming.release(a) && streaming.load(a, "w5"), "nahravani: priprava selhani");
        while (streamer.workOne()) {}
        check(streamer.applyResults(backend, 4) == 0 && backend.calls.size() == 2 && backend.calls[1].kind == 'e',
            "nahravani: nepovedene nahrani se nezapoji a misto se vyprazdni");
        streaming.beginStep(kStep);
        check(!streaming.isLoadRequested(a), "nahravani: nepovedene nahrani dojde logice");
        gUpload = nullptr;
    }

    // Konec vykreslovani s rozdelanou praci: nahrane textury, ktere backend
    // neprevzal (jedna drzena render stranou, jedna ve fronte), zaniknou pred
    // nahravacem - ten pak muze vratit karte i jejich pamet (TextureUpload.h).
    void testUploaderEndsLast()
    {
        UploadControl control;
        control.next = Render::StagedStatus::Pending;
        gUpload = &control;
        {
            Assets::ResourceManager res;
            const TextureHandle base = res.textureRegister(solid(1, 1, 0xFF000000u));
            const TextureHandle a = res.textureRegisterStreamed(base);
            const TextureHandle b = res.textureRegisterStreamed(base);
            Render::TextureStreaming streaming(res, &fakeLoad);
            Render::TextureStreamer<AsyncBackend> streamer(streaming);
            AsyncBackend backend;
            check(streaming.load(a, "w2") && streaming.load(b, "w3"), "konec nahravani: dva pozadavky");
            while (streamer.workOne()) {}
            streamer.applyResults(backend, 1);
            check(gAliveStaged == 2 && backend.calls.empty(), "konec nahravani: obe nahrane textury jeste cekaji na prevzeti");
        }
        check(control.uploaderEnded && control.aliveWhenUploaderEnded == 0 && gAliveStaged == 0,
            "konec nahravani: neprevzate textury zaniknou pred nahravacem");
        gUpload = nullptr;
    }

    // Render strana streamovani nad skutecnym DIB (CpuTextureUploader):
    // applyResults - zapojeni, vymena, pusteni - na halde nic nealokuje ani
    // neuvolni; vysledky (dlouha cesta, zbytky textury, stary obsah) uvolni
    // pracovni vlakno (Chyba-23).
    void testRenderSideNoHeap()
    {
        Render::GuardedBackendDIB backend;
        Assets::ResourceManager res;
        const TextureHandle base = res.textureRegister(solid(1, 1, 0xFF000000u));
        const TextureHandle slot = res.textureRegisterStreamed(base);
        res.textureForEach([&](TextureHandle h, const Assets::TextureData& t) { backend.textureRegister(h, t); });
        res.textureStreamedForEach([&](TextureHandle h) { backend.textureReserve(h); });
        Render::TextureStreaming streaming(res, &fakeLoad);
        Render::TextureStreamer<Render::GuardedBackendDIB> streamer(streaming);

        // pocitadlo samo musi pocitat, jinak by kontroly "0 operaci" nic nedokazovaly
        long probe = 0;
        {
            HeapOpsScope heap;
            std::string s(100, 'x');
            s.clear();
            s.shrink_to_fit();
            probe = heap.ops();
        }
        check(probe >= 2, "bez haldy: pocitadlo operaci haldy pocita (alokace i uvolneni)");

        // cesta delsi nez kratky retezec (SSO) - jeji uvolneni by byla operace haldy
        const std::string longA = "w4/dlouha/cesta/k/souboru/aby/se/nevesla/do/sso.jpg";
        const std::string longB = "w8/dlouha/cesta/k/souboru/aby/se/nevesla/do/sso.jpg";
        long ops[3] = { -1, -1, -1 };
        uint32_t applied[3] = {};

        streaming.load(slot, longA);
        streamer.workOne();
        {
            HeapOpsScope heap;
            applied[0] = streamer.applyResults(backend, 4);
            ops[0] = heap.ops();
        }
        streaming.load(slot, longB);
        streamer.workOne();
        {
            HeapOpsScope heap;
            applied[1] = streamer.applyResults(backend, 4);
            ops[1] = heap.ops();
        }
        streaming.release(slot);
        streamer.workOne();
        {
            HeapOpsScope heap;
            applied[2] = streamer.applyResults(backend, 4);
            ops[2] = heap.ops();
        }

        // vracene vysledky (dlouha cesta, obsah vyndany z backendu) uvolni
        // pracovni vlakno, i kdyz nema dalsi pozadavek
        long workerOps = 0;
        bool workerHadWork = true;
        {
            HeapOpsScope heap;
            workerHadWork = streamer.workOne();
            workerOps = heap.ops();
        }
        // prazdny pruchod: v Debug saha na haldu i prazdny retezec, takze
        // "vic nez 0" by nedokazovalo, ze se neco uvolnilo
        long idleOps = 0;
        {
            HeapOpsScope heap;
            streamer.workOne();
            idleOps = heap.ops();
        }
        check(!workerHadWork && workerOps > idleOps, "bez haldy: pracovni vlakno vracene vysledky uvolni (i bez pozadavku)");

        check(applied[0] == 1 && applied[1] == 1 && applied[2] == 0 && !backend.textureResident(slot),
            "bez haldy: nahrani, vymena a pusteni dorazi do backendu");
        check(ops[0] == 0, "bez haldy: zapojeni prvni textury na render strane nic nealokuje ani neuvolni");
        check(ops[1] == 0, "bez haldy: vymena obsahu na render strane nic neuvolni (stary obsah jde pracovnimu vlaknu)");
        check(ops[2] == 0, "bez haldy: pusteni mista na render strane nic neuvolni");
    }

    // ---- site (Streaming-20) ----

    // nahrana sit = pocet jejich vrcholu
    struct FakeMeshUploader
    {
        struct Staged
        {
            size_t vertices = 0;
        };

        Staged stage(const GLibpp::Geometry::MeshData& mesh)
        {
            if (mesh.positions.size() == 5)
            {
                throw std::runtime_error("test: karta sit nevzala");
            }
            return Staged{ mesh.positions.size() };
        }
    };

    struct MeshBackend
    {
        using MeshUploader = FakeMeshUploader;

        struct Call
        {
            char kind;   // a = zapojeni, e = uvolneni
            Assets::MeshHandle slot;
            size_t vertices;
        };
        std::vector<Call> calls;
        bool failAttach = false;

        bool meshAttach(Assets::MeshHandle slot, FakeMeshUploader::Staged&& staged) noexcept
        {
            calls.push_back({ 'a', slot, staged.vertices });
            return !failAttach;
        }

        void meshEvict(Assets::MeshHandle slot) noexcept
        {
            calls.push_back({ 'e', slot, 0 });
        }
    };

    struct BackendWithoutMeshes
    {
    };

    GLibpp::Geometry::MeshData pointsOnly(size_t count)
    {
        GLibpp::Geometry::MeshData mesh;
        mesh.positions.assign(count, Vec4(0.0f, 0.0f, 0.0f, 1.0f));
        return mesh;
    }

    void testMeshSlots()
    {
        Assets::ResourceManager res;
        GLibpp::Geometry::MeshBounds bounds;
        bounds.min = Vec4(-1.0f, -2.0f, -3.0f, 1.0f);
        bounds.max = Vec4(4.0f, 5.0f, 6.0f, 1.0f);
        bounds.bounded = true;
        const Assets::MeshHandle plain = res.meshRegister(pointsOnly(3));
        const Assets::MeshHandle slot = res.meshRegisterStreamed(bounds, []() { return pointsOnly(7); });
        check(res.meshIsValid(slot) && res.meshIsStreamed(slot) && !res.meshIsStreamed(plain) && !res.meshIsStreamed(Assets::MESH_HANDLE_INVALID),
            "site: misto je platny handle a pozna se, bezny mesh ne");
        check(res.meshBounds(slot).bounded && res.meshBounds(slot).max.y == 5.0f && res.meshBounds(slot).min.z == -3.0f,
            "site: misto ma obalku, kterou rekla hra");
        check(res.meshGet(slot).positions.empty() && res.meshSource(slot)().positions.size() == 7,
            "site: misto samo data nema, da je jeho zdroj");
        Core::ScopedContractAssertsOff off;
        check(res.meshRegisterStreamed(bounds, {}) == Assets::MESH_HANDLE_INVALID, "site: misto bez zdroje se odmitne");
        res.freeze();
        check(res.meshRegisterStreamed(bounds, []() { return pointsOnly(1); }) == Assets::MESH_HANDLE_INVALID,
            "site: po startu se misto nezaregistruje");
    }

    void testMeshStreaming()
    {
        Assets::ResourceManager res;
        const Assets::MeshHandle plain = res.meshRegister(pointsOnly(3));
        size_t vertices = 4;
        int reads = 0;
        const Assets::MeshHandle a = res.meshRegisterStreamed({}, [&]()
        {
            ++reads;
            if (vertices == 0)
            {
                throw std::runtime_error("soubor neexistuje");
            }
            return pointsOnly(vertices);
        });
        const Assets::MeshHandle b = res.meshRegisterStreamed({}, []() { return pointsOnly(8); });
        Render::MeshStreaming streaming(res);
        Render::MeshStreamer<MeshBackend> streamer(streaming);
        MeshBackend backend;
        const auto work = [&streamer]()
        {
            while (streamer.workOne()) {}
        };

        check(streaming.load(a) && streaming.load(a) && streaming.isLoadRequested(a) && !streaming.isLoadRequested(b), "site: load si misto zapamatuje");
        check(streamer.workOne() && !streamer.workOne() && reads == 1, "site: opakovany load nic neposle");
        streaming.beginStep(kStep);
        check(!streaming.isReady(a), "site: dokud ji backend neprevzal, neni pripravena");
        check(streamer.applyResults(backend, 4) == 1 && backend.calls.size() == 1 && backend.calls[0].kind == 'a'
              && backend.calls[0].slot == a && backend.calls[0].vertices == 4,
            "site: nactena sit dojde do backendu pro sve misto");
        check(!streaming.isReady(a), "site: logika o pripravenosti vi az od dalsiho kroku");
        streaming.beginStep(kStep);
        check(streaming.isReady(a) && !streaming.isReady(b), "site: zapojena sit je pripravena");

        // pusteni
        backend.calls.clear();
        check(streaming.release(a) && !streaming.isReady(a) && !streaming.isLoadRequested(a), "site: po release hned neni pripravena");
        work();
        check(streamer.applyResults(backend, 4) == 0 && backend.calls.size() == 1 && backend.calls[0].kind == 'e' && backend.calls[0].slot == a,
            "site: pusteni dojde do backendu a mezi zapojeni se nepocita");
        check(streaming.release(b) && !streamer.workOne(), "site: release mista bez obsahu nic neposle");

        // stara zprava nesmi platit pro novejsi pozadavek
        streaming.load(a);
        work();
        streamer.applyResults(backend, 4);
        streaming.release(a);
        streaming.load(a);
        streaming.beginStep(kStep);
        check(!streaming.isReady(a), "site: zprava o starsim nacteni neplati pro novejsi pozadavek");
        work();
        streamer.applyResults(backend, 4);
        streaming.beginStep(kStep);
        check(streaming.isReady(a), "site: po zapojeni novejsiho pripravena je");

        // rozpocet snimku
        streaming.release(a);
        streaming.load(a);
        streaming.load(b);
        work();
        backend.calls.clear();
        check(streamer.applyResults(backend, 1) == 1 && backend.calls.size() == 2 && streamer.applyResults(backend, 1) == 1 && backend.calls.size() == 3,
            "site: za snimek se zapoji nejvys rozpocet, zbytek pristi snimek");
        streaming.beginStep(kStep);

        // selhani zdroje: misto prazdne, dalsi pokus po odstupu
        const auto failOnce = [&](const char* what)
        {
            streaming.release(a);
            streaming.load(a);
            work();
            backend.calls.clear();
            streamer.applyResults(backend, 4);
            check(!backend.calls.empty() && backend.calls.back().kind == 'e' && backend.calls.back().slot == a, std::string("site: ") + what + " necha misto prazdne");
            streaming.beginStep(kStep);
            check(!streaming.isReady(a) && !streaming.isLoadRequested(a) && !streaming.load(a), std::string("site: ") + what + " dojde logice a hned se znovu nezkousi");
            for (uint32_t i = 0; i < kRetrySteps; ++i)
            {
                streaming.beginStep(kStep);
            }
        };
        vertices = 0;
        failOnce("vyjimka zdroje");
        vertices = 5;
        failOnce("selhani nahravace");
        vertices = 4;
        backend.failAttach = true;
        failOnce("odmitnuti backendem");
        backend.failAttach = false;
        check(streaming.load(a), "site: po odstupu se misto zase nacita");
        work();
        streamer.applyResults(backend, 4);
        streaming.beginStep(kStep);
        check(streaming.isReady(a), "site: dalsi pokus se povede");

        // selhani u predchoziho backendu novy nebrzdi
        streaming.release(a);
        vertices = 0;
        streaming.load(a);
        work();
        streamer.applyResults(backend, 4);
        streaming.beginStep(kStep);
        vertices = 4;
        check(!streaming.load(a), "site: priprava odstupu pred vymenou backendu");
        streaming.restart();
        check(streaming.load(a), "site: po vymene backendu odstup po selhani neplati");

        // jiny backend zacina prazdny
        streaming.restart();
        check(!streaming.isReady(a) && streaming.isLoadRequested(a), "site: po vymene backendu neni nic pripravene, prani hry plati");
        streaming.beginStep(kStep);
        Render::MeshStreamer<MeshBackend> second(streaming);
        MeshBackend fresh;
        while (second.workOne()) {}
        second.applyResults(fresh, 8);
        streaming.beginStep(kStep);
        check(fresh.calls.size() == 2 && streaming.isReady(a) && streaming.isReady(b), "site: novy backend dostane, co hra chtela");

        // zdroj s neplatnymi daty
        const auto brokenSource = []()
        {
            GLibpp::Geometry::MeshData broken = pointsOnly(2);
            broken.indices = { 0, 1, 9 };
            return broken;
        };
        Assets::ResourceManager brokenResources;
        const Assets::MeshHandle broken = brokenResources.meshRegisterStreamed({}, brokenSource);
        Render::MeshStreaming brokenStreaming(brokenResources);
        Render::MeshStreamer<MeshBackend> brokenStreamer(brokenStreaming);
        MeshBackend untouched;
        brokenStreaming.load(broken);
        brokenStreamer.workOne();
        brokenStreamer.applyResults(untouched, 4);
        check(untouched.calls.size() == 1 && untouched.calls[0].kind == 'e', "site: neplatna data se do backendu nedostanou");

        // backend, ktery site nahravat neumi
        Render::MeshStreaming unsupported(res);
        Render::MeshStreamer<BackendWithoutMeshes> idle(unsupported);
        BackendWithoutMeshes nothing;
        const int readsBefore = reads;
        check(unsupported.load(a) && idle.workOne() && idle.applyResults(nothing, 4) == 0, "site: backend bez nahravace pozadavek jen odmitne");
        unsupported.beginStep(kStep);
        check(!unsupported.isReady(a) && !unsupported.isLoadRequested(a) && reads == readsBefore, "site: a soubor se kvuli nemu necte");

        Core::ScopedContractAssertsOff off;
        check(!streaming.load(plain) && !streaming.release(plain), "site: bezny mesh neni misto");
    }

    void testMeshQueueFull()
    {
        Assets::ResourceManager res;
        std::vector<Assets::MeshHandle> slots;
        for (size_t i = 0; i < Render::MeshStreaming::kQueueCapacity + 1; ++i)
        {
            slots.push_back(res.meshRegisterStreamed({}, []() { return pointsOnly(1); }));
        }
        Render::MeshStreaming streaming(res);
        bool accepted = true;
        for (size_t i = 0; i < Render::MeshStreaming::kQueueCapacity; ++i)
        {
            accepted = streaming.load(slots[i]) && accepted;
        }
        check(accepted && !streaming.load(slots.back()) && !streaming.isLoadRequested(slots.back()), "site: plna fronta load odmitne a nic nezmeni");
        Render::MeshStreamer<MeshBackend> streamer(streaming);
        MeshBackend backend;
        // logika nestiha prebirat zpravy: zapojeni pocka, zadna zprava se neztrati
        while (streamer.workOne()) {}
        streamer.applyResults(backend, 100000);
        check(streaming.load(slots.back()) && streamer.workOne() && streamer.applyResults(backend, 100000) == 0, "site: s plnou frontou zprav se dalsi sit nezapoji");
        streaming.beginStep(kStep);
        check(streamer.applyResults(backend, 100000) == 1, "site: po uvolneni fronty ano");
        streaming.beginStep(kStep);
        bool ready = true;
        for (const Assets::MeshHandle slot : slots)
        {
            ready = streaming.isReady(slot) && ready;
        }
        check(ready, "site: zadna zprava o zapojeni se neztratila");
    }

    void testTextureReady()
    {
        Assets::ResourceManager res;
        const TextureHandle slot = res.textureRegisterStreamed(res.textureRegister(solid(1, 1, 0)));
        Render::TextureStreaming streaming(res, &fakeLoad);
        Render::TextureStreamer<RecordingBackend> streamer(streaming);
        RecordingBackend backend;
        streaming.load(slot, "w4");
        streamer.workOne();
        streaming.beginStep(kStep);
        check(!streaming.isReady(slot), "pripravenost: nactena textura bez zapojeni pripravena neni");
        streamer.applyResults(backend, 1);
        streaming.beginStep(kStep);
        check(streaming.isReady(slot), "pripravenost: zapojena textura je pripravena");
        streaming.load(slot, "w8");
        check(!streaming.isReady(slot), "pripravenost: jiny obsah se ceka znovu");
        streamer.workOne();
        streamer.applyResults(backend, 1);
        streaming.release(slot);
        streaming.beginStep(kStep);
        check(!streaming.isReady(slot), "pripravenost: pustene misto pripravene neni, ani kdyz zprava dorazi pozdeji");
        streaming.load(slot, "w2");
        while (streamer.workOne()) {}
        streamer.applyResults(backend, 4);
        streaming.beginStep(kStep);
        streaming.restart();
        check(!streaming.isReady(slot), "pripravenost: po vymene backendu neni nic pripravene");
    }

    void runStreamingTests()
    {
        section("Streamovani textur (Streaming-12)");
        testSpscQueue();
        testResourceSlots();
        testStreamingPath();
        testQueueFull();
        testDibResidency();
        testRenderSideNoHeap();
        testAsyncUpload();
        testUploaderEndsLast();
        testRetryBackoff();
        testTextureReady();
        testMeshSlots();
        testMeshStreaming();
        testMeshQueueFull();

        // ladici odstin v shaderu TexturedLit: bila nemeni nic, kanal se nasobi
        check(Render::ShaderTexturedLit::tintARGB(0xFF8040C0u, 0xFFFFFFFFu) == 0xFF8040C0u, "odstin: bily odstin barvu nemeni");
        check(Render::ShaderTexturedLit::tintARGB(0xFF808080u, 0xFF00FF00u) == 0xFF008000u, "odstin: kanaly se nasobi odstinem (zelena propusti jen G)");
        check(Render::ShaderTexturedLit::tintARGB(0xFF808080u, 0xFF008000u) == 0xFF004000u, "odstin: polovicni odstin kanal zhruba puli");
    }

}
