// Streamovani textur (backlog Streaming-12): fronta mezi dvema vlakny
// (Core::SpscQueue), streamovana mista v ulozisti (ResourceManager),
// cesta pozadavku (Render::TextureStreaming) a obsah mista v zarizeni DIB.
// Testy vychazeji z kontraktu v komentarich u deklaraci.

#include <atomic>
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

#include "TestRunner.h"

using GLibppTests::check;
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

        uint32_t walked = 0, slotsSeen = 0;
        res.textureForEach([&](TextureHandle h, const Assets::TextureData&) { ++walked; check(h == base, "mista: upload walk vidi jen beznou texturu"); });
        res.textureStreamedForEach([&](TextureHandle h) { ++slotsSeen; check(h == slot, "mista: vycet mist vidi prave to misto"); });
        check(walked == 1 && slotsSeen == 1, "mista: upload walk misto preskoci, vycet mist ho vrati");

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
        bool textureStream(TextureHandle h, Render::PreparedTexture&& t) noexcept
        {
            calls.push_back({ 's', h, t.data.width });
            return !failStream;
        }
        void textureEvict(TextureHandle h) noexcept { calls.push_back({ 'e', h, 0 }); }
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
        RecordingDevice dev;

        check(streaming.load(a, "w4") && streaming.isLoadRequested(a) && !streaming.isLoadRequested(b),
            "streaming: load si misto zapamatuje");
        check(streaming.load(a, "w4"), "streaming: stejny load znovu je uspech");
        check(streaming.workOne() && !streaming.workOne(), "streaming: stejny load podruhe se do fronty nepridal (jeden pozadavek)");
        check(streaming.applyResults(dev, 2) == 1 && dev.calls.size() == 1 && dev.calls[0].kind == 's'
              && dev.calls[0].slot == a && dev.calls[0].width == 4,
            "streaming: nactena textura dojde do zarizeni pro sve misto");

        // poradi: load -> release -> load tehoz mista dorazi v tom poradi
        dev.calls.clear();
        check(streaming.release(a) && !streaming.isLoadRequested(a), "streaming: release misto pusti");
        check(streaming.load(a, "w8") && streaming.release(a) && streaming.load(a, "w2"), "streaming: rychle prepinani se prijme");
        while (streaming.workOne()) {}
        streaming.applyResults(dev, 10);
        check(dev.calls.size() == 4 && dev.calls[0].kind == 'e' && dev.calls[1].kind == 's' && dev.calls[1].width == 8
              && dev.calls[2].kind == 'e' && dev.calls[3].kind == 's' && dev.calls[3].width == 2,
            "streaming: pusteni a nacteni dorazi do zarizeni v poradi, v jakem je hra rekla");

        // release mista bez obsahu nic neposle
        dev.calls.clear();
        check(streaming.release(b) && !streaming.workOne(), "streaming: release mista bez obsahu nic neposle");

        // rozpocet snimku: nejvys N nahrani, zbytek pristi snimek
        check(streaming.load(a, "w3") && streaming.load(b, "w5"), "streaming: dve mista naraz");
        while (streaming.workOne()) {}
        dev.calls.clear();
        check(streaming.applyResults(dev, 1) == 1 && dev.calls.size() == 1 && dev.calls[0].slot == a,
            "streaming: za snimek se nahraje nejvys rozpocet");
        check(streaming.applyResults(dev, 1) == 1 && dev.calls.size() == 2 && dev.calls[1].slot == b,
            "streaming: zbytek se nahraje pristi snimek");

        // chyba nacteni: do zarizeni nic, hlasi se (misto zustane bez obsahu)
        dev.calls.clear();
        check(streaming.load(b, "chyba") && streaming.workOne(), "streaming: nepovedene nacteni se zpracuje");
        check(streaming.applyResults(dev, 2) == 0 && dev.calls.empty(), "streaming: nepovedene nacteni do zarizeni nic neposle");

        // neplatny handle: chyba programatora, preskoci se
        Core::ScopedContractAssertsOff off;
        check(!streaming.load(base, "w4") && !streaming.release(base) && !streaming.workOne(),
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

        bool allAccepted = true;
        for (size_t i = 0; i < Render::TextureStreaming::kQueueCapacity; ++i)
            allAccepted = streaming.load(slots[i], "w1") && allAccepted;
        const TextureHandle last = slots.back();
        check(allAccepted && !streaming.load(last, "w1") && !streaming.isLoadRequested(last),
            "streaming: plna fronta load odmitne a misto se nezmeni (hra to zkusi znovu)");
        check(streaming.workOne() && streaming.load(last, "w1") && streaming.isLoadRequested(last),
            "streaming: po uvolneni fronty tentyz load projde");
    }

    // ---- obsah mista v zarizeni DIB ----
    void testDibResidency()
    {
        GLibpp::Platform::WindowWin32 window{ 16, 16, false };   // nestavi se, zarizeni na nej nesaha
        Render::DeviceDIB device{ window };
        Assets::ResourceManager res;
        const TextureHandle base = res.textureRegister(solid(2, 2, 0xFF0000FFu));
        const TextureHandle slot = res.textureRegisterStreamed(base);
        res.textureForEach([&](TextureHandle h, const Assets::TextureData& t) { device.textureRegister(h, t); });

        check(device.textureResident(base) && !device.textureResident(slot),
            "dib: bezna textura je po startu v zarizeni, misto ne");
        check(device.textureStream(slot, Render::prepareTexture(solid(3, 2, 0xFF00FF00u))) && device.textureResident(slot),
            "dib: textureStream da mistu obsah");
        const auto target = device.textureTargetGet(slot);
        check(target != Render::TARGET_INVALID && device.targetGet(target).descriptor.width == 3
              && device.targetGet(target).framebuffer[0] == 0xFF00FF00u,
            "dib: obsah mista ma rozmer a pixely nahrane textury");
        check(device.textureStream(slot, Render::prepareTexture(solid(5, 5, 0xFFFF0000u)))
              && device.targetGet(device.textureTargetGet(slot)).descriptor.width == 5,
            "dib: dalsi textureStream obsah vymeni (i jiny rozmer)");
        device.textureEvict(slot);
        check(!device.textureResident(slot) && device.textureTargetGet(slot) == Render::TARGET_INVALID && device.textureResident(base),
            "dib: textureEvict obsah mista uvolni, bezna textura zustane");
        device.textureEvict(slot);
        check(!device.textureResident(slot), "dib: uvolneni mista bez obsahu nic nedela");
    }

}

namespace GLibppTests {

    void runStreamingTests()
    {
        section("Streamovani textur (Streaming-12)");
        testSpscQueue();
        testResourceSlots();
        testStreamingPath();
        testQueueFull();
        testDibResidency();
    }

}
