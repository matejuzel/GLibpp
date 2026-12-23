// Streamovani textur (backlog Streaming-12): fronta mezi dvema vlakny
// (Core::SpscQueue), streamovana mista v ulozisti (ResourceManager),
// cesta pozadavku (Render::TextureStreaming) a obsah mista v zarizeni DIB.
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
#include "DeviceDIB.h"
#include "WindowWin32.h"
#include "Contract.h"
#include "MeshFactory.h"
#include "FragmentShaderId.h"

#include "TestRunner.h"

using GLibppTests::check;

// ---- pocitadlo operaci haldy na tomto vlakne (Chyba-23) ----
// Nahrada globalniho operator new / delete pro cely testovaci exe: pocita
// alokace i uvolneni na vlakne, ktere si pocitani zapnulo (HeapOpsScope).
// Pole new[] / delete[] i sized delete jdou ve vychozi implementaci sem.
namespace {
    thread_local bool tCountHeap = false;
    thread_local long tHeapOps = 0;

    struct HeapOpsScope {
        HeapOpsScope() { tHeapOps = 0; tCountHeap = true; }
        ~HeapOpsScope() { tCountHeap = false; }
        long ops() const { return tHeapOps; }
    };
}

void* operator new(size_t n)
{
    if (tCountHeap) ++tHeapOps;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}

void operator delete(void* p) noexcept
{
    if (p && tCountHeap) ++tHeapOps;
    std::free(p);
}
namespace Assets = GLibpp::Assets;
namespace Core = GLibpp::Core;
namespace Render = GLibpp::Render;
using Assets::TextureHandle;

namespace {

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
            std::thread producer([&q]() {
                for (uint32_t i = 0; i < kCount; ) {
                    uint32_t v = i;
                    if (q.tryPush(v)) ++i;
                }
            });
            uint32_t expected = 0;
            bool inOrder = true;
            while (expected < kCount) {
                uint32_t v = 0;
                if (q.tryPop(v)) {
                    if (v != expected) inOrder = false;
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
        res.textureForEach([&](TextureHandle h, const Assets::TextureData&) { ++walked; check(h == base, "mista: upload walk vidi jen beznou texturu"); });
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

    // zarizeni, ktere jen zaznamenava (jako render vlakno ho vidi applyResults)
    struct RecordingDevice {
        struct Call { char kind; TextureHandle slot; uint32_t width; };
        std::vector<Call> calls;
        bool failStream = false;
        bool textureStream(TextureHandle h, Render::PreparedTexture&& t, Render::PreparedTexture* = nullptr) noexcept
        {
            calls.push_back({ 's', h, t.data.width });
            return !failStream;
        }
        void textureEvict(TextureHandle h, Render::PreparedTexture* = nullptr) noexcept { calls.push_back({ 'e', h, 0 }); }
    };

    // Zarizeni s vlastnim nahravacem (Streaming-13): nahrani ridi test pres
    // sdileny stav - Pending dokud test nerekne, Failed na pozadani.
    struct UploadControl {
        Render::StagedStatus next = Render::StagedStatus::Ready;   // stav nove nahranych
        std::vector<Render::StagedStatus*> live;                      // stavy jeste nezapojenych
        uint32_t staged = 0;
    };
    UploadControl* gUpload = nullptr;

    struct FakeStaged {
        std::unique_ptr<Render::StagedStatus> state;
        uint32_t width = 0;
        Render::StagedStatus status() noexcept { return state ? *state : Render::StagedStatus::Failed; }
        const char* error() const noexcept { return "test: nahrani selhalo"; }
    };

    struct FakeUploader {
        FakeStaged stage(Render::PreparedTexture&& t) noexcept
        {
            FakeStaged s{ std::make_unique<Render::StagedStatus>(gUpload->next), t.data.width };
            gUpload->live.push_back(s.state.get());
            ++gUpload->staged;
            return s;
        }
    };

    struct AsyncDevice : RecordingDevice {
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
        if (path == "chyba") throw std::runtime_error("soubor neexistuje");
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
        Render::TextureStreamer<RecordingDevice> streamer(streaming);
        RecordingDevice dev;

        check(streaming.load(a, "w4") && streaming.isLoadRequested(a) && !streaming.isLoadRequested(b),
            "streaming: load si misto zapamatuje");
        check(streaming.load(a, "w4"), "streaming: stejny load znovu je uspech");
        check(streamer.workOne() && !streamer.workOne(), "streaming: stejny load podruhe se do fronty nepridal (jeden pozadavek)");
        check(streamer.applyResults(dev, 2) == 1 && dev.calls.size() == 1 && dev.calls[0].kind == 's'
              && dev.calls[0].slot == a && dev.calls[0].width == 4,
            "streaming: nactena textura dojde do zarizeni pro sve misto");

        // poradi: load -> release -> load tehoz mista dorazi v tom poradi
        dev.calls.clear();
        check(streaming.release(a) && !streaming.isLoadRequested(a), "streaming: release misto pusti");
        check(streaming.load(a, "w8") && streaming.release(a) && streaming.load(a, "w2"), "streaming: rychle prepinani se prijme");
        while (streamer.workOne()) {}
        streamer.applyResults(dev, 10);
        check(dev.calls.size() == 4 && dev.calls[0].kind == 'e' && dev.calls[1].kind == 's' && dev.calls[1].width == 8
              && dev.calls[2].kind == 'e' && dev.calls[3].kind == 's' && dev.calls[3].width == 2,
            "streaming: pusteni a nacteni dorazi do zarizeni v poradi, v jakem je hra rekla");

        // release mista bez obsahu nic neposle
        dev.calls.clear();
        check(streaming.release(b) && !streamer.workOne(), "streaming: release mista bez obsahu nic neposle");

        // rozpocet snimku: nejvys N nahrani, zbytek pristi snimek
        check(streaming.load(a, "w3") && streaming.load(b, "w5"), "streaming: dve mista naraz");
        while (streamer.workOne()) {}
        dev.calls.clear();
        check(streamer.applyResults(dev, 1) == 1 && dev.calls.size() == 1 && dev.calls[0].slot == a,
            "streaming: za snimek se nahraje nejvys rozpocet");
        check(streamer.applyResults(dev, 1) == 1 && dev.calls.size() == 2 && dev.calls[1].slot == b,
            "streaming: zbytek se nahraje pristi snimek");

        // chyba nacteni: misto se vyprazdni (i kdyz melo obsah) a logika ho po
        // odstupu znovu prijme k nacteni
        dev.calls.clear();
        check(streaming.load(b, "chyba") && streamer.workOne(), "streaming: nepovedene nacteni se zpracuje");
        check(streamer.applyResults(dev, 2) == 0 && dev.calls.size() == 1 && dev.calls[0].kind == 'e' && dev.calls[0].slot == b,
            "streaming: nepovedene nacteni misto vyprazdni (kresli se nahradni textura)");
        check(streaming.isLoadRequested(b), "streaming: logika o selhani vi az na zacatku dalsiho kroku");
        streaming.beginStep();
        check(!streaming.isLoadRequested(b), "streaming: po hlaseni o selhani uz misto neni pozadovane");
        check(!streaming.load(b, "w4"), "streaming: hned po selhani se misto nenacita (odstup)");
        for (uint32_t i = 1; i < Render::TextureStreaming::kRetryDelaySteps; ++i) streaming.beginStep();
        check(!streaming.load(b, "w4"), "streaming: odstup trva kRetryDelaySteps kroku");
        streaming.beginStep();
        check(streaming.load(b, "w4") && streaming.isLoadRequested(b), "streaming: po odstupu se misto zase nacita (dalsi pokus)");
        while (streamer.workOne()) {}
        streamer.applyResults(dev, 2);

        // selhani starsiho pozadavku nezrusi novejsi, ktery hra mezitim rekla
        check(streaming.release(a) && streaming.load(a, "chyba") && streamer.workOne() && streamer.workOne(),
            "streaming: priprava selhani starsiho pozadavku");
        check(streaming.load(a, "w6"), "streaming: novejsi load tehoz mista");
        streamer.applyResults(dev, 2);   // selhani pozadavku "chyba" dojde logice
        streaming.beginStep();
        check(streaming.isLoadRequested(a), "streaming: selhani starsiho pozadavku nezrusi novejsi");
        while (streamer.workOne()) {}
        streamer.applyResults(dev, 2);

        // zarizeni texturu nenahraje: misto se vyprazdni a logika se to dozvi
        dev.calls.clear();
        dev.failStream = true;
        check(streaming.release(b) && streaming.load(b, "w7"), "streaming: priprava selhani zarizeni");
        while (streamer.workOne()) {}
        check(streamer.applyResults(dev, 4) == 0, "streaming: textura, kterou zarizeni nenahralo, se do rozpoctu nepocita");
        check(dev.calls.size() == 3 && dev.calls[2].kind == 'e', "streaming: po selhani zarizeni se misto vyprazdni");
        streaming.beginStep();
        check(!streaming.isLoadRequested(b), "streaming: selhani zarizeni dojde logice");
        dev.failStream = false;
        for (uint32_t i = 0; i < Render::TextureStreaming::kRetryDelaySteps; ++i) streaming.beginStep();

        // rozpocet snimku pocita jen nahrani - pusteni pred nim ho nevycerpa
        dev.calls.clear();
        check(streaming.release(a) && streaming.load(b, "w9"), "streaming: pusteni a nacteni za sebou");
        while (streamer.workOne()) {}
        check(streamer.applyResults(dev, 1) == 1 && dev.calls.size() == 2 && dev.calls[0].kind == 'e' && dev.calls[1].kind == 's',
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
            slots.push_back(res.textureRegisterStreamed(base));
        Render::TextureStreaming streaming(res, &fakeLoad);
        Render::TextureStreamer<RecordingDevice> streamer(streaming);

        bool allAccepted = true;
        for (size_t i = 0; i < Render::TextureStreaming::kQueueCapacity; ++i)
            allAccepted = streaming.load(slots[i], "w1") && allAccepted;
        const TextureHandle last = slots.back();
        check(allAccepted && !streaming.load(last, "w1") && !streaming.isLoadRequested(last),
            "streaming: plna fronta load odmitne a misto se nezmeni (hra to zkusi znovu)");
        check(!streaming.release(slots[0]) && streaming.isLoadRequested(slots[0]),
            "streaming: plna fronta release odmitne a misto se nezmeni");
        check(streamer.workOne() && streaming.load(last, "w1") && streaming.isLoadRequested(last),
            "streaming: po uvolneni fronty tentyz load projde");

        // plna fronta vysledku: pracovni vlakno vysledek podrzi a posle pozdeji
        size_t worked = 0;
        while (streamer.workOne()) ++worked;
        check(worked == Render::TextureStreaming::kQueueCapacity,
            "streaming: do plne fronty vysledku se vejde jeji kapacita, dalsi vysledek se drzi");
        RecordingDevice dev;
        check(streamer.applyResults(dev, 1000) == Render::TextureStreaming::kQueueCapacity && dev.calls.size() == worked,
            "streaming: render vlakno prevezme vsechny vysledky z plne fronty");
        check(streamer.workOne() && streamer.applyResults(dev, 10) == 1 && dev.calls.back().slot == last,
            "streaming: podrzeny vysledek se posle, jakmile je ve fronte misto - nic se neztrati");
    }

    // ---- obsah mista v zarizeni DIB ----

    // barva stredu obrazu, kdyz se pres cely viewport nakresli quad
    // s texturou h (nearest - presna barva texelu)
    uint32_t drawnPixel(Render::DeviceDIB& device, TextureHandle h, Assets::MeshHandle quad, uint32_t px, uint32_t py);

    uint32_t drawnCenter(Render::DeviceDIB& device, TextureHandle h, Assets::MeshHandle quad)
    {
        return drawnPixel(device, h, quad, 8, 8);
    }

    // barva pixelu (px, py) obrazu 16 x 16 po nakresleni quadu s texturou h
    uint32_t drawnPixel(Render::DeviceDIB& device, TextureHandle h, Assets::MeshHandle quad, uint32_t px, uint32_t py)
    {
        const auto color = device.targetCreate(Render::RenderTargetDescriptor::FramebufferRGBA32bit(16, 16));
        const auto depth = device.targetCreate(Render::RenderTargetDescriptor::Depthbuffer32F(16, 16));
        auto ctx = device.createContext();
        ctx.framebufferHandle = color;
        ctx.depthbufferHandle = depth;
        ctx.setViewport({ 0, 0, 16, 16 });
        ctx.setProjection(Mtx4::Identity());
        ctx.setView(Mtx4::Identity());
        ctx.clearColor = Core::Color{ 0, 0, 0, 255 };
        device.clear(ctx);
        ctx.fragmentShader = Assets::FragmentShaderId::Textured;
        ctx.texture = h;
        device.drawMesh(ctx, quad, Mtx4::Identity(), Core::Color{ 255, 255, 255, 255 }, false);
        // targety zaniknou se zarizenim (verejne API je neodebira)
        const uint32_t c = device.targetGet(color).framebuffer[py * 16 + px] & 0x00FFFFFFu;
        return c;
    }

    void testDibResidency()
    {
        GLibpp::Platform::WindowWin32 window{ 16, 16, false };   // nestavi se, zarizeni na nej nesaha
        Render::DeviceDIB device{ window };
        Assets::ResourceManager res;
        const TextureHandle base = res.textureRegister(solid(2, 2, 0xFF0000FFu));
        const TextureHandle slot = res.textureRegisterStreamed(base);
        const Assets::MeshHandle quad = res.meshRegister(GLibpp::Geometry::MeshFactory::CreateQuad(1.0f));
        device.meshRegister(quad, res.meshGet(quad));
        res.textureForEach([&](TextureHandle h, const Assets::TextureData& t) { device.textureRegister(h, t); });
        res.textureStreamedForEach([&](TextureHandle h) { device.textureReserve(h); });

        check(device.textureResident(base) && !device.textureResident(slot),
            "dib: bezna textura je po startu v zarizeni, misto ne");
        check(device.textureStream(slot, Render::prepareTexture(solid(3, 2, 0xFF00FF00u))) && device.textureResident(slot),
            "dib: textureStream da mistu obsah");
        check(drawnCenter(device, slot, quad) == 0x0000FF00u, "dib: z mista se kresli nahrana textura");

        // nectvercova textura, leva a prava pulka jinak: rozmer mista ridi
        // adresaci v urovnich (prohozena sirka a vyska by cetla jinde)
        {
            Assets::TextureData halves = solid(4, 2, 0xFFFF0000u);
            for (uint32_t y = 0; y < 2; ++y)
                for (uint32_t x = 2; x < 4; ++x) halves.pixels[y * 4 + x] = 0xFF0000FFu;
            device.textureStream(slot, Render::prepareTexture(std::move(halves)));
            check(drawnPixel(device, slot, quad, 6, 8) == 0x00FF0000u && drawnPixel(device, slot, quad, 10, 8) == 0x000000FFu,
                "dib: nectvercove misto se vzorkuje podle sveho rozmeru (leva a prava pulka)");
            device.textureStream(slot, Render::prepareTexture(solid(3, 2, 0xFF00FF00u)));
        }

        // zapojeni ohlaseneho mista nealokuje ani neuvolnuje; stary obsah
        // dostane volajici (uvolni ho jinde - Chyba-23)
        Render::PreparedTexture next = Render::prepareTexture(solid(5, 5, 0xFFFF0000u));
        Render::PreparedTexture retired;
        long ops = -1;
        bool streamed = false;
        {
            HeapOpsScope heap;
            streamed = device.textureStream(slot, std::move(next), &retired);
            ops = heap.ops();
        }
        check(streamed && drawnCenter(device, slot, quad) == 0x00FF0000u,
            "dib: dalsi textureStream obsah vymeni (i jiny rozmer)");
        check(ops == 0, "dib: zapojeni ohlaseneho mista na halde nic nealokuje ani neuvolni");
        check(!retired.levels.empty() && retired.levels.texels[0] == 0xFF00FF00u,
            "dib: vymena obsahu preda stary obsah volajicimu (retired)");

        Render::PreparedTexture evicted;
        {
            HeapOpsScope heap;
            device.textureEvict(slot, &evicted);
            ops = heap.ops();
        }
        check(ops == 0 && !evicted.levels.empty() && evicted.levels.texels[0] == 0xFFFF0000u,
            "dib: textureEvict s retired preda obsah volajicimu, bez operace haldy");
        check(!device.textureResident(slot) && drawnCenter(device, slot, quad) == 0x00FFFFFFu,
            "dib: misto bez obsahu nema co vzorkovat - barva instance (nahradni texturu vaze az prehravani draw listu)");
        check(device.textureStream(slot, Render::prepareTexture(solid(2, 2, 0xFF00FF00u))) && device.textureResident(slot),
            "dib: bez retired zarizeni stary obsah uvolni samo");
        device.textureEvict(slot);
        check(!device.textureResident(slot) && device.textureTargetGet(slot) == Render::TARGET_INVALID && device.textureResident(base),
            "dib: textureEvict obsah mista uvolni, bezna textura zustane");
        device.textureEvict(slot);
        check(!device.textureResident(slot), "dib: uvolneni mista bez obsahu nic nedela");
    }

}

namespace GLibppTests {

    // ---- opakovane selhani: odstup roste, release radu ukonci ----
    void testRetryBackoff()
    {
        Assets::ResourceManager res;
        const TextureHandle base = res.textureRegister(solid(1, 1, 0xFF000000u));
        const TextureHandle a = res.textureRegisterStreamed(base);
        Render::TextureStreaming streaming(res, &fakeLoad);
        Render::TextureStreamer<RecordingDevice> streamer(streaming);
        RecordingDevice dev;
        constexpr uint32_t d = Render::TextureStreaming::kRetryDelaySteps;

        // kolik kroku po hlaseni o selhani load zase projde
        auto failAndMeasure = [&]() {
            check(streaming.load(a, "chyba"), "odstup: load projde");
            while (streamer.workOne()) {}
            streamer.applyResults(dev, 4);
            streaming.beginStep();
            uint32_t steps = 0;
            while (!streaming.load(a, "chyba") && steps < 100000) { streaming.beginStep(); ++steps; }
            return steps;
        };
        const uint32_t first = failAndMeasure();
        const uint32_t second = failAndMeasure();
        check(first == d, "odstup: prvni selhani = kRetryDelaySteps kroku");
        check(second == 2 * d, "odstup: druhe selhani v rade odstup zdvojnasobi");
        while (streamer.workOne()) {}
        streamer.applyResults(dev, 4);
        streaming.beginStep();
        for (uint32_t i = 0; i < 4 * d; ++i) streaming.beginStep();
        check(streaming.release(a), "odstup: release");
        const uint32_t afterRelease = failAndMeasure();
        check(afterRelease == d, "odstup: release radu selhani ukonci");
    }

    // ---- nahravani mimo render vlakno (Streaming-13) ----
    void testAsyncUpload()
    {
        static_assert(std::is_same_v<Render::TextureUploaderOf<RecordingDevice>::type, Render::CpuTextureUploader>,
            "zarizeni bez nahravace dostane CpuTextureUploader");
        static_assert(std::is_same_v<Render::TextureUploaderOf<AsyncDevice>::type, FakeUploader>,
            "zarizeni s Device::TextureUploader ho pouzije");

        UploadControl control;
        gUpload = &control;
        Assets::ResourceManager res;
        const TextureHandle base = res.textureRegister(solid(1, 1, 0xFF000000u));
        const TextureHandle a = res.textureRegisterStreamed(base);
        const TextureHandle b = res.textureRegisterStreamed(base);
        Render::TextureStreaming streaming(res, &fakeLoad);
        Render::TextureStreamer<AsyncDevice> streamer(streaming);
        AsyncDevice dev;

        // nahrani bezi (Pending): render vlakno nic nezapoji a neceka
        control.next = Render::StagedStatus::Pending;
        check(streaming.load(a, "w2") && streaming.load(b, "w3"), "nahravani: dva pozadavky");
        while (streamer.workOne()) {}
        check(control.staged == 2, "nahravani: pracovni vlakno nahralo obe textury nahravacem zarizeni");
        check(streamer.applyResults(dev, 4) == 0 && dev.calls.empty(),
            "nahravani: dokud nahrani bezi, nic se nezapoji (a applyResults se vrati)");

        // druha dobehla drive nez prvni: poradi se drzi, ceka se na prvni
        *control.live[1] = Render::StagedStatus::Ready;
        check(streamer.applyResults(dev, 4) == 0 && dev.calls.empty(),
            "nahravani: pozdejsi vysledek nepredbehne drivejsi, ktery se jeste nahrava");
        *control.live[0] = Render::StagedStatus::Ready;
        check(streamer.applyResults(dev, 4) == 2 && dev.calls.size() == 2
              && dev.calls[0].kind == 'a' && dev.calls[0].slot == a && dev.calls[0].width == 2
              && dev.calls[1].slot == b && dev.calls[1].width == 3,
            "nahravani: hotove nahrani se zapoji (textureAttach) v poradi pozadavku");

        // nepovedene nahrani: misto se vyprazdni a logika se to dozvi
        dev.calls.clear();
        control.live.clear();
        control.next = Render::StagedStatus::Failed;
        check(streaming.release(a) && streaming.load(a, "w5"), "nahravani: priprava selhani");
        while (streamer.workOne()) {}
        check(streamer.applyResults(dev, 4) == 0 && dev.calls.size() == 2 && dev.calls[1].kind == 'e',
            "nahravani: nepovedene nahrani se nezapoji a misto se vyprazdni");
        streaming.beginStep();
        check(!streaming.isLoadRequested(a), "nahravani: nepovedene nahrani dojde logice");
        gUpload = nullptr;
    }

    // Render strana streamovani nad skutecnym DIB (CpuTextureUploader):
    // applyResults - zapojeni, vymena, pusteni - na halde nic nealokuje ani
    // neuvolni; vysledky (dlouha cesta, zbytky textury, stary obsah) uvolni
    // pracovni vlakno (Chyba-23).
    void testRenderSideNoHeap()
    {
        GLibpp::Platform::WindowWin32 window{ 16, 16, false };
        Render::DeviceDIB device{ window };
        Assets::ResourceManager res;
        const TextureHandle base = res.textureRegister(solid(1, 1, 0xFF000000u));
        const TextureHandle slot = res.textureRegisterStreamed(base);
        res.textureForEach([&](TextureHandle h, const Assets::TextureData& t) { device.textureRegister(h, t); });
        res.textureStreamedForEach([&](TextureHandle h) { device.textureReserve(h); });
        Render::TextureStreaming streaming(res, &fakeLoad);
        Render::TextureStreamer<Render::DeviceDIB> streamer(streaming);

        // pocitadlo samo musi pocitat, jinak by kontroly "0 operaci" nic nedokazovaly
        long probe = 0;
        { HeapOpsScope heap; std::string s(100, 'x'); s.clear(); s.shrink_to_fit(); probe = heap.ops(); }
        check(probe >= 2, "bez haldy: pocitadlo operaci haldy pocita (alokace i uvolneni)");

        // cesta delsi nez kratky retezec (SSO) - jeji uvolneni by byla operace haldy
        const std::string longA = "w4/dlouha/cesta/k/souboru/aby/se/nevesla/do/sso.jpg";
        const std::string longB = "w8/dlouha/cesta/k/souboru/aby/se/nevesla/do/sso.jpg";
        long ops[3] = { -1, -1, -1 };
        uint32_t applied[3] = {};

        streaming.load(slot, longA);
        streamer.workOne();
        { HeapOpsScope heap; applied[0] = streamer.applyResults(device, 4); ops[0] = heap.ops(); }
        streaming.load(slot, longB);
        streamer.workOne();
        { HeapOpsScope heap; applied[1] = streamer.applyResults(device, 4); ops[1] = heap.ops(); }
        streaming.release(slot);
        streamer.workOne();
        { HeapOpsScope heap; applied[2] = streamer.applyResults(device, 4); ops[2] = heap.ops(); }

        // vracene vysledky (dlouha cesta, obsah vyndany ze zarizeni) uvolni
        // pracovni vlakno, i kdyz nema dalsi pozadavek
        long workerOps = 0;
        bool workerHadWork = true;
        { HeapOpsScope heap; workerHadWork = streamer.workOne(); workerOps = heap.ops(); }
        // prazdny pruchod: v Debug saha na haldu i prazdny retezec, takze
        // "vic nez 0" by nedokazovalo, ze se neco uvolnilo
        long idleOps = 0;
        { HeapOpsScope heap; streamer.workOne(); idleOps = heap.ops(); }
        check(!workerHadWork && workerOps > idleOps, "bez haldy: pracovni vlakno vracene vysledky uvolni (i bez pozadavku)");

        check(applied[0] == 1 && applied[1] == 1 && applied[2] == 0 && !device.textureResident(slot),
            "bez haldy: nahrani, vymena a pusteni dorazi do zarizeni");
        check(ops[0] == 0, "bez haldy: zapojeni prvni textury na render strane nic nealokuje ani neuvolni");
        check(ops[1] == 0, "bez haldy: vymena obsahu na render strane nic neuvolni (stary obsah jde pracovnimu vlaknu)");
        check(ops[2] == 0, "bez haldy: pusteni mista na render strane nic neuvolni");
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
        testRetryBackoff();

        // ladici odstin v shaderu TexturedLit: bila nemeni nic, kanal se nasobi
        check(Render::ShaderTexturedLit::tintARGB(0xFF8040C0u, 0xFFFFFFFFu) == 0xFF8040C0u, "odstin: bily odstin barvu nemeni");
        check(Render::ShaderTexturedLit::tintARGB(0xFF808080u, 0xFF00FF00u) == 0xFF008000u, "odstin: kanaly se nasobi odstinem (zelena propusti jen G)");
        check(Render::ShaderTexturedLit::tintARGB(0xFF808080u, 0xFF008000u) == 0xFF004000u, "odstin: polovicni odstin kanal zhruba puli");
    }

}
