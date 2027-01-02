// Backend Direct3D 12 (backlog Funkce-5): pripojeni ke karte, targety, clear,
// kresleni meshu a os, vydani snimku, ztrata karty a volba pri startu.
//
// Kresli WARP - kreslic Direct3D na procesoru, ktery je soucasti Windows - takze
// testy bezi stejne i na stroji bez karty (CI). Tytez sceny se nakonec porovnaji
// i na skutecne karte; kde neni, ta cast se PRESKOCI a vypise to.

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include "BackendScenes.h"
#include "ContextD3D12.h"
#include "FramePipeline.h"
#include "GuardedBackendD3D12.h"
#include "GuardedBackendDIB.h"
#include "HostBackends.h"
#include "Log.h"
#include "ResourceManager.h"
#include "TestRunner.h"

using namespace GLibpp;
using GLibppTests::check;
using GLibppTests::section;
using Render::PresentImage;
using Render::RenderTargetDescriptor;

namespace D3D12Test
{

    // Prvni chyba, kterou zarizeni vytkla ladici vrstva Direct3D 12 (volitelna
    // soucast Windows). Hlida pravidla, ktera karta mlcky preskoci: stavy textur,
    // zivot zdroju. Vytky se zaroven zapomenou. Bez vrstvy prazdny text.
    bool debugLayer = false;

    std::string takeComplaint(ID3D12Device& device)
    {
        Render::ComPtr<ID3D12InfoQueue> messages;
        if (!debugLayer)
        {
            return {};
        }
        if (FAILED(device.QueryInterface(IID_PPV_ARGS(&messages))))
        {
            return "zarizeni nema frontu hlaseni";
        }
        std::string found;
        for (UINT64 i = 0; found.empty() && i < messages->GetNumStoredMessages(); ++i)
        {
            SIZE_T size = 0;
            messages->GetMessage(i, nullptr, &size);
            std::vector<uint64_t> memory(size / sizeof(uint64_t) + 1);
            auto* const message = reinterpret_cast<D3D12_MESSAGE*>(memory.data());
            if (SUCCEEDED(messages->GetMessage(i, message, &size)) && message->Severity <= D3D12_MESSAGE_SEVERITY_ERROR)
            {
                found = message->pDescription;
            }
        }
        messages->ClearStoredMessages();
        return found;
    }

    // Totez spojeni jako v enginu, jen se k nemu test dostane a pri zaniku
    // vyzvedne, co zarizeni vytkla ladici vrstva.
    template <typename Context>
    struct Watched : Context
    {
        static inline Watched* last = nullptr;
        static inline std::string complaint;

        Watched()
        {
            last = this;
        }

        ~Watched()
        {
            const std::string text = takeComplaint(this->device());
            if (complaint.empty())
            {
                complaint = text;
            }
            if (last == this)
            {
                last = nullptr;
            }
        }
    };
    using Warp = Watched<Platform::ContextD3D12Warp>;
    using GuardedBackendWarp = Render::GuardedBackendD3D12<Warp>;

    template <typename F>
    std::string thrown(F&& f)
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

    bool contains(const std::string& text, const char* part)
    {
        return text.find(part) != std::string::npos;
    }

    // co zatim prislo do logu; kolikrat je v tom text
    int logged(const char* part)
    {
        int count = 0;
        Core::LogRecord record;
        while (Core::Log::buffer().pop(record))
        {
            if (std::strstr(record.text, part))
            {
                ++count;
            }
        }
        return count;
    }

    bool allPixels(const PresentImage& image, uint32_t width, uint32_t height, uint32_t value)
    {
        if (image.empty() || image.width != width || image.height != height)
        {
            return false;
        }
        for (size_t i = 0; i < size_t(width) * height; ++i)
        {
            if (image.pixels[i] != value)
            {
                return false;
            }
        }
        return true;
    }

    // hra, ktera ma jen pozadi
    struct BackgroundState
    {
        friend BackgroundState Slerp(const BackgroundState& a, const BackgroundState&, float)
        {
            return a;
        }
    };
    struct BackgroundGame
    {
        using State = BackgroundState;

        size_t drawListCapacity() const
        {
            return 8;
        }

        void buildDrawList(Render::DrawList& out, const BackgroundState&, const Render::FrameInfo& frame) const
        {
            out.setFramebuffer(frame.framebuffer);
            out.setDepthbuffer(frame.depthbuffer);
            out.setViewport(frame.viewport);
            out.clear(Core::Color(40, 90, 200));
        }
    };

    template <typename Backend>
    std::vector<uint32_t> frameOf()
    {
        Backend backend;
        Assets::ResourceManager resources;
        BackgroundGame game;
        Render::LogicSnapshotBuffer<BackgroundState> states;
        Render::FramePipeline<Backend, BackgroundGame> pipeline(backend, resources, game, states, 60.0, 64, 48, 4);
        const auto samplesOf = [&](Render::TargetHandle h) { return backend.targetGet(h).descriptor.samples; };
        const uint32_t expected = std::is_same_v<Backend, Render::GuardedBackendDIB> ? 1 : 4;   // DIB vyhlazovat neumi
        check(samplesOf(pipeline.frameInfo().framebuffer) == expected && samplesOf(pipeline.frameInfo().depthbuffer) == expected,
              std::string(Backend::kBackendName) + ": krok snimku da obema targetum pozadovany pocet vzorku");
        pipeline.uploadResources();
        if (!pipeline.resize(50, 40))
        {
            return {};
        }
        pipeline.step(0.0);
        const PresentImage image = backend.finishFrame(pipeline.frameInfo().framebuffer);
        if (image.empty())
        {
            return {};
        }
        return std::vector<uint32_t>(image.pixels, image.pixels + size_t(image.width) * image.height);
    }

    // obsah textury se 4 bajty na pixel: test si ho zkopiruje vlastni frontou
    template <typename T>
    std::vector<T> readTexture(ID3D12Resource& texture, D3D12_RESOURCE_STATES state, uint32_t level = 0)
    {
        ID3D12Device& device = Warp::last->device();
        const D3D12_RESOURCE_DESC desc = texture.GetDesc();
        const size_t width = std::max<size_t>(size_t(desc.Width) >> level, 1);
        const uint32_t height = std::max(uint32_t(desc.Height) >> level, 1u);
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
        UINT64 bytes = 0;
        device.GetCopyableFootprints(&desc, level, 1, 0, &layout, nullptr, nullptr, &bytes);
        const D3D12_HEAP_PROPERTIES heap{ .Type = D3D12_HEAP_TYPE_READBACK };
        const D3D12_RESOURCE_DESC bufferDesc{ .Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = bytes, .Height = 1, .DepthOrArraySize = 1,
            .MipLevels = 1, .SampleDesc = { 1, 0 }, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR };
        Render::ComPtr<ID3D12Resource> buffer;
        if (FAILED(device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &bufferDesc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&buffer))))
        {
            return {};
        }

        Render::CommandQueueD3D12 commands(device);
        D3D12_RESOURCE_BARRIER barrier{ .Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION };
        barrier.Transition = { &texture, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, state, D3D12_RESOURCE_STATE_COPY_SOURCE };
        commands.list()->ResourceBarrier(1, &barrier);
        const D3D12_TEXTURE_COPY_LOCATION from{ .pResource = &texture, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = level };
        D3D12_TEXTURE_COPY_LOCATION to{ .pResource = buffer.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };
        to.PlacedFootprint = layout;
        commands.list()->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        commands.list()->ResourceBarrier(1, &barrier);
        void* mapped = nullptr;
        if (FAILED(commands.submitAndWait()) || FAILED(buffer->Map(0, nullptr, &mapped)))
        {
            return {};
        }

        std::vector<T> out(size_t(width) * height);
        for (uint32_t y = 0; y < height; ++y)
        {
            std::memcpy(out.data() + size_t(y) * width, static_cast<const uint8_t*>(mapped) + size_t(y) * layout.Footprint.RowPitch, size_t(width) * sizeof(T));
        }
        buffer->Unmap(0, nullptr);
        return out;
    }

    // hloubka: backend ji sam necte
    std::vector<float> readDepth(const Render::RenderTargetD3D12& target)
    {
        return readTexture<float>(*target.texture.Get(), target.drawState());
    }

    // pred prvnim zarizenim
    bool enableDebugLayer()
    {
        Render::ComPtr<ID3D12Debug> debug;
        if (FAILED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))))
        {
            return false;
        }
        debug->EnableDebugLayer();
        return true;
    }

    // Co od minula vytkla vrstva backendum, zivym i zaniklym.
    std::string complaints()
    {
        std::string text = std::exchange(Warp::complaint, {});
        const std::string live = Warp::last ? takeComplaint(Warp::last->device()) : std::string();
        return text.empty() ? live : text;
    }

    // Bez vrstvy se kontrola nekona (runD3D12Tests to vypise).
    void checkDebugLayer(const char* what)
    {
        if (!debugLayer)
        {
            return;
        }
        const std::string text = complaints();
        check(text.empty(), std::string("d3d12 ladici vrstva nic nevytkla: ") + what + (text.empty() ? "" : " - ") + text);
    }

    void testClear()
    {
        GuardedBackendWarp backend;
        // sirka, ktera karte nevyjde na delku radku: obraz se nesmi zkosit
        const auto color = backend.targetCreate(RenderTargetDescriptor::FramebufferRGBA32bit(37, 21));
        const auto depth = backend.targetCreate(RenderTargetDescriptor::Depthbuffer32F(37, 21));
        const auto texture = backend.targetCreate(RenderTargetDescriptor::Texture(5, 7));

        auto drawingState = backend.createDrawingState();
        drawingState.framebufferHandle = color;
        drawingState.depthbufferHandle = depth;
        drawingState.setViewport({ 3, 3, 4, 4 });   // clear maze cely target, ne viewport

        bool exact = true;
        for (int v = 0; v < 256; ++v)
        {
            drawingState.clearColor = Core::Color(uint8_t(v), uint8_t(255 - v), uint8_t(v * 7), uint8_t(v * 3));
            backend.clear(drawingState);
            exact = exact && allPixels(backend.finishFrame(color), 37, 21, drawingState.clearColor.toRGBA());
        }
        check(exact, "d3d12 clear a vydani snimku: vsech 256 hodnot kazde slozky presne, cely target bez ohledu na viewport");

        const std::vector<float> values = readDepth(backend.targetGet(depth));
        bool farthest = values.size() == 37 * 21;
        for (const float z : values)
        {
            farthest = farthest && z == 1.0f;
        }
        check(farthest, "d3d12 clear: hloubka je vsude nejdal");

        const uint32_t painted = drawingState.clearColor.toRGBA();
        drawingState.clearColor = Core::Color(1, 2, 3);
        backend.clear(backend.createDrawingState());
        drawingState.framebufferHandle = depth;   // hloubka misto barvy a naopak
        drawingState.depthbufferHandle = color;
        backend.clear(drawingState);
        check(allPixels(backend.finishFrame(color), 37, 21, painted), "d3d12 clear: bez targetu nebo s prohozenymi nic a zadna chyba");
        check(backend.finishFrame(depth).empty() && backend.finishFrame(texture).empty()
            && backend.finishFrame(GuardedBackendWarp::TARGET_INVALID).empty(),
            "d3d12 vydani snimku: hloubka, textura ani neplatny handle obraz nedaji");
        checkDebugLayer("clear a vydani snimku");
    }

    // Snimek, ktery zustava na karte (pro PresenterD3D12): tentyz obraz bez pixelu
    // v pameti, i po zmene rozmeru a po dalsim snimku.
    void testFrameOnCard(uint32_t samples)
    {
        {
            Render::GuardedBackendD3D12<Warp, Render::FrameOutputD3D12::Card> backend;
            RenderTargetDescriptor window = RenderTargetDescriptor::FramebufferRGBA32bit(37, 21);
            window.samples = samples;   // na obrazovku jde i s vyhlazenim obraz s jednim vzorkem
            const auto color = backend.targetCreate(window);
            const auto depth = backend.targetCreate(RenderTargetDescriptor::Depthbuffer32F(37, 21));
            const auto texture = backend.targetCreate(RenderTargetDescriptor::Texture(5, 7));
            auto drawingState = backend.createDrawingState();
            drawingState.framebufferHandle = color;

            const auto shows = [&](uint32_t width, uint32_t height, const Core::Color& c)
            {
                drawingState.clearColor = c;
                backend.clear(drawingState);
                const PresentImage image = backend.finishFrame(color);
                if (image.empty() || image.pixels || !image.d3d12 || image.width != width || image.height != height
                    || image.d3d12->device != &Warp::last->device())
                {
                    return false;
                }
                if (image.d3d12->texture->GetDesc().SampleDesc.Count != 1)
                {
                    return false;
                }
                const std::vector<uint32_t> pixels = readTexture<uint32_t>(*image.d3d12->texture, image.d3d12->state);
                bool same = pixels.size() == size_t(width) * height;
                for (const uint32_t p : pixels)
                {
                    same = same && p == c.toRGBA();
                }
                return same;
            };
            check(shows(37, 21, Core::Color(10, 200, 30)) && shows(37, 21, Core::Color(90, 20, 130)),
                "d3d12 snimek na karte: obraz bez pixelu v pameti, kazdy snimek novy");
            check(backend.targetResize(color, 50, 40) == color && shows(50, 40, Core::Color(1, 2, 3)),
                "d3d12 snimek na karte: po zmene rozmeru plati novy");
            check(backend.finishFrame(depth).empty() && backend.finishFrame(texture).empty()
                && backend.finishFrame(Render::TARGET_INVALID).empty(), "d3d12 snimek na karte: hloubka, textura a neplatny handle nic");
        }
        checkDebugLayer("snimek na karte");
    }

    void testResize()
    {
        GuardedBackendWarp backend;
        const auto color = backend.targetCreate(RenderTargetDescriptor::FramebufferRGBA32bit(16, 8));
        auto drawingState = backend.createDrawingState();
        drawingState.framebufferHandle = color;
        drawingState.clearColor = Core::Color(10, 20, 30);

        check(backend.targetResize(color, 40, 30) == color && backend.targetIsValid(color), "d3d12 zmena rozmeru: handle zustava");
        backend.clear(drawingState);
        // zapsane, ale nepredane mazani kresli do targetu, ktery vzapeti zanikne
        backend.targetResize(color, 41, 30);
        backend.targetResize(color, 40, 30);
        backend.clear(drawingState);
        check(allPixels(backend.finishFrame(color), 40, 30, drawingState.clearColor.toRGBA()), "d3d12 zmena rozmeru: kresli se v novem");

        // vic, nez Direct3D 12 dovoli (16384 na stranu)
        check(backend.targetResize(color, 1u << 30, 4) == GuardedBackendWarp::TARGET_INVALID
            && backend.targetResize(color, 0, 4) == GuardedBackendWarp::TARGET_INVALID
            && allPixels(backend.finishFrame(color), 40, 30, drawingState.clearColor.toRGBA()),
            "d3d12 zmena rozmeru: nemozny rozmer selze a target i s obsahem zustane");
        const std::string zero = thrown([&] { (void)backend.targetCreate(RenderTargetDescriptor::Texture(0, 4)); });
        const std::string huge = thrown([&] { (void)backend.targetCreate(RenderTargetDescriptor::Depthbuffer32F(20000, 4)); });
        check(contains(zero, "0 x 4") && contains(huge, "20000 x 4"), "d3d12 vznik targetu: nemozny rozmer vyhodi vyjimku, ve ktere je");
        check(!thrown([&] { (void)backend.targetGet(GuardedBackendWarp::TARGET_INVALID); }).empty(), "d3d12 targetGet: neplatny handle vyhodi vyjimku");
        checkDebugLayer("zmena rozmeru");
    }

    // Prikazy neprojdou, karta ale zije: neuspech se ohlasi a dalsi uz jdou.
    void testQueueRecovers()
    {
        const Platform::ContextD3D12Warp context;
        Render::CommandQueueD3D12 commands(context.device());
        commands.list()->Close();   // seznam nejde zavrit podruhe
        check(FAILED(commands.submitAndWait()), "d3d12 fronta: prikazy, ktere neprosly, jsou neuspech");
        check(commands.list() && SUCCEEDED(commands.submitAndWait()), "d3d12 fronta: po neuspechu se zapisuje a predava dal");
    }

    // Karta neodpovida: cekani ma mez, pak se prohlasi za ztracenou a dalsi volani uz necekaji.
    void testCardDoesNotAnswer()
    {
        {
            const Platform::ContextD3D12Warp context;
            Render::ComPtr<ID3D12Device5> removable;
            if (FAILED(context.device().QueryInterface(IID_PPV_ARGS(&removable))))
            {
                std::printf("PRESKOCENO: tyto Windows neumi ztratu karty vyvolat (ID3D12Device5)\n");
                return;
            }
            Render::CommandQueueD3D12 commands(context.device(), 100);
            Render::CommandQueueD3D12 other(context.device());
            check(SUCCEEDED(commands.submitAndWait()) && SUCCEEDED(context.device().GetDeviceRemovedReason()), "d3d12 fronta: karta, ktera odpovi, zustava");
            Render::ComPtr<ID3D12Fence> never;
            context.device().CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&never));
            commands.queueOnCard().Wait(never.Get(), 1);
            logged("");
            const ULONGLONG start = GetTickCount64();
            const HRESULT result = commands.submitAndWait();
            const ULONGLONG waited = GetTickCount64() - start;
            check(FAILED(result) && waited >= 90 && waited < 5000, "d3d12 fronta: cekani na kartu, ktera neodpovida, skonci neuspechem");
            check(commands.isIdle(), "d3d12 fronta: odebrana karta uz nic neprovadi, pamet jde uvolnit");
            check(FAILED(context.device().GetDeviceRemovedReason()) && logged("karta neodpovedela") == 1, "d3d12 fronta: takova karta se ohlasi a je ztracena");
            check(FAILED(other.submitAndWait()) && FAILED(commands.submitAndWait()) && GetTickCount64() - start < 5000,
                "d3d12 fronta: po ztrate uz neceka zadna fronta");
            logged("");
        }
        complaints();   // o ztracene karte
        check(frameOf<GuardedBackendWarp>().size() == 50 * 40, "d3d12 fronta: novy backend po tom kresli");
    }

    // Snimek nejde precist, karta ale zije (misto pameti pro cteni dostane
    // takovou, do ktere procesor nevidi).
    void testFailedFrame()
    {
        GuardedBackendWarp backend;
        const auto color = backend.targetCreate(RenderTargetDescriptor::FramebufferRGBA32bit(16, 8));
        auto drawingState = backend.createDrawingState();
        drawingState.framebufferHandle = color;
        drawingState.clearColor = Core::Color(10, 20, 30);
        backend.clear(drawingState);

        auto& target = backend.targetGet(color);
        const D3D12_HEAP_PROPERTIES heap{ .Type = D3D12_HEAP_TYPE_DEFAULT };
        const D3D12_RESOURCE_DESC desc = target.download->GetDesc();
        Render::ComPtr<ID3D12Resource> unreadable;
        (void)Warp::last->device().CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&unreadable));
        logged("");
        for (int streak = 0; streak < 2; ++streak)
        {
            target.download.Swap(unreadable);
            bool empty = true;
            for (int i = 0; i < 3; ++i)
            {
                empty = empty && backend.finishFrame(color).empty();
            }
            check(empty && logged("snimek selhal") == 1, "d3d12 snimek, ktery nejde precist, je prazdny a ohlasi se jen prvni z rady");
            target.download.Swap(unreadable);
            check(allPixels(backend.finishFrame(color), 16, 8, drawingState.clearColor.toRGBA()), "d3d12 po nepovedenych snimcich jde dalsi zase precist");
        }
    }

    // Karta za behu zmizi (restart ovladace): snimky zustanou prazdne, ohlasi se
    // to jednou a nic nespadne. Novy backend si pak kartu otevre znovu.
    void testDeviceLost()
    {
        {
            GuardedBackendWarp backend;
            const auto color = backend.targetCreate(RenderTargetDescriptor::FramebufferRGBA32bit(16, 8));
            auto drawingState = backend.createDrawingState();
            drawingState.framebufferHandle = color;
            backend.clear(drawingState);
            const bool before = !backend.finishFrame(color).empty() && !backend.deviceLost();

            Render::ComPtr<ID3D12Device5> removable;
            if (FAILED(Warp::last->device().QueryInterface(IID_PPV_ARGS(&removable))))
            {
                std::printf("PRESKOCENO: tyto Windows neumi ztratu karty vyvolat (ID3D12Device5)\n");
                return;
            }
            Assets::ResourceManager resources;
            const auto cube = resources.meshRegister(Geometry::MeshFactory::CreateCube(1.0f));
            backend.meshRegister(cube, resources.meshGet(cube));
            removable->RemoveDevice();
            check(contains(thrown([&] { backend.uploadFinish(); }), "meshe nejdou nahrat"), "d3d12 ztracena karta: nenahrany mesh je chyba startu");
            logged("");
            bool empty = true;
            for (int i = 0; i < 3; ++i)
            {
                backend.clear(drawingState);
                empty = empty && backend.finishFrame(color).empty();
            }
            check(before && empty, "d3d12 ztracena karta: snimek je prazdny, bezi se dal");
            check(backend.deviceLost(), "d3d12 ztracena karta: backend o ni vi");
            check(logged("snimek selhal") == 1, "d3d12 ztracena karta: ohlasi se jen poprve");
            check(backend.targetResize(color, 20, 20) == GuardedBackendWarp::TARGET_INVALID && backend.targetIsValid(color),
                "d3d12 ztracena karta: zmena rozmeru selze bez vyjimky a target zustane");
            logged("");
        }
        complaints();   // o ztracene karte
        check(frameOf<GuardedBackendWarp>().size() == 50 * 40, "d3d12 po ztracene karte novy backend zase kresli");
    }

    struct NoHlsl : Assets::VertexTransform
    {
        static constexpr const char* kName = "bez HLSL";
        static constexpr const Assets::DxilVertexProgram* kHlsl = nullptr;
    };
    struct BadHlsl : Assets::VertexTransform
    {
        static constexpr const char* kName = "spatne HLSL";
        static constexpr unsigned char kBytes[] = { 1, 2, 3, 4 };
        static constexpr Assets::DxilShader kShader{ "Spatny.hlsl", kBytes, sizeof(kBytes) };
        static constexpr Assets::DxilVertexProgram kProgram{ kShader, kShader };
        static constexpr const Assets::DxilVertexProgram* kHlsl = &kProgram;
    };

    void testDrawing()
    {
        BackendScenes::SceneStage<GuardedBackendWarp> s;
        const auto cube = s.add(Geometry::MeshFactory::CreateCube(1.0f));
        const auto empty = s.add(Geometry::MeshData{});
        const Core::Color orange(200, 120, 40);
        const Mtx4 model = Mtx4::Translation(0.0f, 0.0f, -4.0f);
        const auto picture = [&]
        {
            const PresentImage image = s.backend.finishFrame(s.color);
            return image.empty() ? std::vector<uint32_t>{} : std::vector<uint32_t>(image.pixels, image.pixels + size_t(image.width) * image.height);
        };
        const auto background = picture();

        // targety i mesh jineho druhu, nez maji byt: nekresli se nic
        s.draw(empty, model, orange);
        s.drawingState.framebufferHandle = s.depth;
        s.draw(cube, model, orange);
        s.backend.drawAxis(s.drawingState, model);
        s.drawingState.framebufferHandle = s.color;
        check(!background.empty() && picture() == background, "d3d12 prazdny mesh a hloubka misto barvy: nenakresli se nic");

        // vertex shader, ktery nikdo neohlasil
        s.drawingState.vertexShader = &Assets::kVertexProgram<VertexEarthCurvature>;
        logged("");
        {
            Core::ScopedContractAssertsOff releaseBehaviour;
            for (int i = 0; i < 2; ++i)
            {
                s.draw(cube, model, orange);
            }
        }
        check(picture() == background && logged("nebyl ohlasen") == 1, "d3d12 neohlaseny vertex shader: nekresli se a ohlasi se jednou");
        s.backend.vertexShaderRegister(*s.drawingState.vertexShader);
        s.draw(cube, model, orange);
        const auto drawn = picture();
        check(drawn.size() == background.size() && drawn != background, "d3d12 ohlasenym vertex shaderem se kresli");
        check(contains(thrown([&] { s.backend.vertexShaderRegister(Assets::kVertexProgram<NoHlsl>); }), "'bez HLSL' nema verzi"),
            "d3d12 vertex shader bez HLSL: vyjimka s jeho jmenem");
        checkDebugLayer("kresleni jednotlivosti");
        check(contains(thrown([&] { s.backend.vertexShaderRegister(Assets::kVertexProgram<BadHlsl>); }), "'spatne HLSL'"),
            "d3d12 shader, ktery ovladac neprijme: vyjimka s jeho jmenem");
        complaints();   // tahle se cekala
        s.backend.clear(s.drawingState);
        s.draw(cube, model, orange);
        check(picture() == drawn, "d3d12 po odmitnutem shaderu se kresli dal");

        // vic dat, nez kolik ma blok pameti pro kresleni, a mazani mezi snimky
        s.backend.clear(s.drawingState);
        for (int i = 0; i < 3000; ++i)
        {
            s.draw(cube, Mtx4::Translation(0.0f, 0.0f, 50.0f), orange);   // za kamerou
        }
        s.draw(cube, model, orange);
        check(picture() == drawn, "d3d12 tisice kresleni v jednom snimku: posledni se nakresli spravne");
        check(s.add(Geometry::MeshFactory::CreateCube(2.0f)).index != cube.index && picture() == drawn,
            "d3d12 mesh pridany mezi snimky obraz nezmeni");
        checkDebugLayer("vic bloku pameti");
    }

    Assets::TextureData plainTexture(uint32_t width, uint32_t height, uint32_t color)
    {
        Assets::TextureData data;
        data.width = width;
        data.height = height;
        data.pixels.assign(size_t(width) * height, color);
        return data;
    }

    void testTextures()
    {
        BackendScenes::SceneStage<GuardedBackendWarp> s;
        const auto quad = s.add(Geometry::MeshFactory::CreateQuad(20.0f));   // pres cely obraz
        const auto picture = [&](Assets::TextureHandle h, Assets::FragmentShaderId shader)
        {
            s.drawingState.texture = h;
            s.drawingState.fragmentShader = shader;
            s.backend.clear(s.drawingState);
            s.draw(quad, Mtx4::Translation(0.0f, 0.0f, -5.0f), Core::Color(1, 2, 3));
            const PresentImage image = s.backend.finishFrame(s.color);
            return image.empty() ? std::vector<uint32_t>{} : std::vector<uint32_t>(image.pixels, image.pixels + size_t(image.width) * image.height);
        };
        const size_t count = size_t(BackendScenes::kSceneW) * BackendScenes::kSceneH;
        const auto shows = [&](Assets::TextureHandle h, uint32_t color)
        {
            return picture(h, Assets::FragmentShaderId::Textured) == std::vector<uint32_t>(count, color)
                && picture(h, Assets::FragmentShaderId::TexturedAniso) == std::vector<uint32_t>(count, color);
        };

        const Assets::TextureHandle a{ 0, 0 }, b{ 1, 0 }, c{ 2, 0 };
        s.backend.textureRegister(a, plainTexture(37, 5, 0xFF204080u));   // radek kratsi nez zarovnani karty
        s.backend.textureRegister(b, plainTexture(1, 1, 0x40C01020u));
        check(s.backend.textureResident(a) && s.backend.textureResident(b) && !s.backend.textureResident(c), "d3d12 textura: nahrana je jen zaregistrovana");
        check(shows(a, 0xFF204080u) && shows(b, 0x40C01020u), "d3d12 textura: kazda ma sve barvy i alfu");
        s.backend.textureRegister(a, plainTexture(8, 8, 0xFF11AA33u));
        check(shows(a, 0xFF11AA33u) && shows(b, 0x40C01020u), "d3d12 textura: nova misto stare");

        // v dalce se ctou nejmensi urovne; vsechny musi byt cele i u rozmeru, ktere nejsou nasobkem skupiny shaderu
        Geometry::MeshData dense = Geometry::MeshFactory::CreateQuad(20.0f);
        for (float& uv : dense.uvs)
        {
            uv *= 300.0f;
        }
        const auto distant = s.add(std::move(dense));
        s.backend.textureRegister(a, plainTexture(60, 44, 0xFFC0A080u));
        s.backend.clear(s.drawingState);
        s.drawingState.texture = a;
        s.drawingState.fragmentShader = Assets::FragmentShaderId::TexturedAniso;
        s.draw(distant, Mtx4::Translation(0.0f, 0.0f, -5.0f), Core::Color(1, 2, 3));
        // nahrani textury uprostred snimku zapsane kresleni neztrati
        s.backend.textureRegister(b, plainTexture(4, 4, 0xFF000000u));
        const PresentImage image = s.backend.finishFrame(s.color);
        check(!image.empty() && std::vector<uint32_t>(image.pixels, image.pixels + count) == std::vector<uint32_t>(count, 0xFFC0A080u),
            "d3d12 textura: zmensene urovne jsou cele a nahrani uprostred snimku kresleni neztrati");
        s.backend.textureRegister(a, plainTexture(8, 8, 0xFF11AA33u));
        checkDebugLayer("textury");

        check(contains(thrown([&] { s.backend.textureRegister(a, plainTexture(20000, 1, 0u)); }), "20000 x 1") && shows(a, 0xFF11AA33u),
            "d3d12 textura: moc velka vyhodi vyjimku s rozmerem a puvodni zustane");
        s.backend.textureRegister(c, Assets::TextureData{});
        check(!s.backend.textureResident(c), "d3d12 textura: neplatna data se nenahraji");
        checkDebugLayer("odmitnute textury");
    }

    // Kresli, zachytava a cte jen to, co jde.
    void testTextureTargets()
    {
        BackendScenes::SceneStage<GuardedBackendWarp> s;
        const auto quad = s.add(Geometry::MeshFactory::CreateQuad(20.0f));
        const Assets::TextureHandle a{ 0, 0 };
        Assets::TextureData data = plainTexture(BackendScenes::kSceneW, BackendScenes::kSceneH, 0xFF102030u);
        data.dynamic = true;
        s.backend.textureRegister(a, data);
        const auto image = s.backend.textureTargetGet(a);
        const auto little = s.backend.targetCreate(RenderTargetDescriptor::Texture(4, 4));
        s.drawingState.texture = a;
        s.drawingState.fragmentShader = Assets::FragmentShaderId::Textured;
        const size_t count = data.pixels.size();
        // obsah textury a na obrazovce
        const auto shows = [&](uint32_t color)
        {
            s.drawingState.framebufferHandle = s.color;
            s.draw(quad, Mtx4::Translation(0.0f, 0.0f, -5.0f), Core::Color(1, 2, 3));
            const PresentImage shown = s.backend.finishFrame(s.color);
            s.backend.clear(s.drawingState);
            return !shown.empty() && std::vector<uint32_t>(shown.pixels, shown.pixels + count) == std::vector<uint32_t>(count, color);
        };
        check(s.backend.targetIsValid(image) && shows(0xFF102030u), "d3d12 dynamicka textura: ma target a zacina se svymi daty");

        for (const auto& [from, to] : { std::pair{ image, image }, { image, little }, { s.depth, image }, { s.color, s.depth },
                                        { s.color, GuardedBackendWarp::TARGET_INVALID }, { GuardedBackendWarp::TARGET_INVALID, image } })
        {
            s.backend.targetCopyColor(from, to);
        }
        s.backend.targetCopyDepthGray(s.color, image);
        s.backend.targetCopyDepthGray(s.depth, little);
        s.backend.targetCopyDepthGray(s.depth, s.depth);
        check(shows(0xFF102030u), "d3d12 zachyceni: sam do sebe, jiny rozmer a jiny druh targetu se preskoci");
        s.backend.targetCopyColor(s.color, image);
        check(shows(0xFF101840u), "d3d12 zachyceni: stejne velka barva se zkopiruje");

        // do textury, ktera je zaroven v materialu: kresli se bez ni
        s.drawingState.framebufferHandle = image;
        s.drawingState.depthbufferHandle = GuardedBackendWarp::TARGET_INVALID;
        s.draw(quad, Mtx4::Translation(0.0f, 0.0f, -5.0f), Core::Color(9, 8, 7));
        check(shows(0xFF090807u), "d3d12 textura, do ktere se prave kresli, se zaroven necte");
        checkDebugLayer("kresleni do textury");

        s.drawingState.framebufferHandle = image;
        s.draw(quad, Mtx4::Translation(0.0f, 0.0f, -5.0f), Core::Color(5, 5, 5));   // zapsane, kdyz textura zanika
        s.backend.textureEvict(a);
        check(!s.backend.textureResident(a) && !s.backend.targetIsValid(image) && s.backend.textureTargetGet(a) == GuardedBackendWarp::TARGET_INVALID,
            "d3d12 uvolnena textura nema obsah ani target");
        check(shows(0xFF010203u), "d3d12 po uvolneni textury se kresli barvou instance");
        check(s.backend.textureStream(a, Render::prepareTexture(plainTexture(4, 4, 0xFF445566u)))
            && s.backend.textureTargetGet(a) == GuardedBackendWarp::TARGET_INVALID && shows(0xFF445566u),
            "d3d12 streamovany obsah na miste dynamicke textury: target nema a kresli se");
        checkDebugLayer("uvolneni textury");
    }

    void testStreaming()
    {
        BackendScenes::SceneStage<GuardedBackendWarp> s;
        const Assets::TextureHandle slot{ 3, 0 };
        s.backend.textureReserve(slot);
        check(!s.backend.textureResident(slot), "d3d12 streamovane misto je na zacatku prazdne");
        Render::PreparedTexture retired;
        check(s.backend.textureStream(slot, Render::prepareTexture(plainTexture(4, 4, 1u)), &retired) && s.backend.textureResident(slot)
            && s.backend.textureTargetGet(slot) == GuardedBackendWarp::TARGET_INVALID && retired.data.pixels.size() == 16,
            "d3d12 streamovani: obsah je v miste a pixely se predaji k uvolneni jinam");
        check(s.backend.textureStream(slot, Render::prepareTexture(plainTexture(8, 2, 2u))) && s.backend.textureResident(slot), "d3d12 streamovani: novy obsah jineho rozmeru");
        checkDebugLayer("streamovani");

        logged("");
        Render::PreparedTexture huge;
        huge.data = plainTexture(20000, 1, 0u);
        Render::PreparedTexture again = huge;
        const bool first = s.backend.textureStream(slot, std::move(huge)), second = s.backend.textureStream(slot, std::move(again));
        check(!first && !second && !s.backend.textureResident(slot) && logged("textureStream selhalo") == 1,
            "d3d12 streamovani, ktere nejde: misto zustane prazdne a rada selhani se ohlasi jednou");
        check(!s.backend.textureStream(slot, Render::PreparedTexture{}), "d3d12 streamovani neplatnych dat selze");
        check(s.backend.textureStream(slot, Render::prepareTexture(plainTexture(4, 4, 3u))), "d3d12 streamovani: po selhani to jde znovu");
        s.backend.textureEvict(slot);
        s.backend.textureEvict(slot);
        check(!s.backend.textureResident(slot), "d3d12 uvolneni mista (i opakovane) obsah smaze");
        for (int i = 0; i < 5000; ++i)   // vic nez mist v tabulce
        {
            const bool ok = s.backend.textureStream(slot, Render::prepareTexture(plainTexture(1, 1, 3u)));
            if (i % 50 == 49)
            {
                (void)s.backend.finishFrame(s.color);
            }
            if (!ok)
            {
                check(false, "d3d12 streamovani: mista v tabulce dojdou po " + std::to_string(i));
                break;
            }
        }
        check(s.backend.textureResident(slot), "d3d12 streamovani: mista po starych texturach se vraci");
        logged("");
        checkDebugLayer("streamovani po chybe");
    }

    // Nahravac textur na pracovnim vlakne: backend texturu jen prevezme a kresli z
    // ni totez, jako kdyby ji nahral sam, i z jejich zmensenych urovni.
    void testTextureUploader()
    {
        BackendScenes::SceneStage<GuardedBackendWarp> s;
        // bez Watched: to sleduje jen spojeni backendu, zarizeni i jeho vytky jsou spolecne
        using Uploader = Render::TextureUploaderD3D12<Platform::ContextD3D12Warp>;
        using Staged = Render::StagedTextureD3D12;
        check(std::is_same_v<Render::TextureUploaderOf<GuardedBackendWarp>::type, Render::TextureUploaderD3D12<Warp>> && !std::is_copy_constructible_v<Staged>,
            "d3d12 nahravac: backend ma vlastni a nahrana textura ma jednoho majitele");

        const Assets::MeshHandle quad = s.add(Geometry::MeshFactory::CreateQuad(20.0f));
        // dve cele casti a kousek treti; kazdy pruh radku ma svou barvu, aby se poznala chybejici i posunuta cast
        constexpr uint32_t kWidth = 2047;
        constexpr uint32_t kRowsInPart = Render::TextureContentD3D12::kPartBytes / (kWidth * 4);
        Assets::TextureData data = plainTexture(kWidth, 2 * kRowsInPart + 301, 0u);
        for (uint32_t y = 0; y < data.height; ++y)
        {
            for (uint32_t x = 0; x < kWidth; ++x)
            {
                data.pixels[size_t(y) * kWidth + x] = 0xFF000000u | ((y / 97 * 2654435761u >> 8) ^ (x / 64));
            }
        }
        const Assets::TextureHandle slot{ 3, 0 };
        s.backend.textureReserve(slot);
        s.drawingState.texture = slot;
        s.drawingState.fragmentShader = Assets::FragmentShaderId::TexturedAniso;
        const auto picture = [&]
        {
            s.backend.clear(s.drawingState);
            s.draw(quad, Mtx4::Translation(0.0f, 0.0f, -5.0f) * Mtx4::RotationY(0.9f), Core::Color(1, 2, 3));
            const PresentImage image = s.backend.finishFrame(s.color);
            return std::vector<uint32_t>(image.pixels, image.pixels + size_t(image.width) * image.height);
        };
        const std::vector<uint32_t> empty = picture();
        check(s.backend.textureStream(slot, Render::prepareTexture(data)), "d3d12 nahravac: srovnani - backend nahraje texturu sam");
        const std::vector<uint32_t> expected = picture();
        s.backend.textureEvict(slot);

        Uploader uploader;
        Staged staged;
        check(staged.status() == Render::StagedStatus::Failed, "d3d12 nahravac: prazdny vysledek neni nahrana textura");
        const auto stageOnWorker = [&](Render::PreparedTexture texture)
        {
            std::thread worker([&] { staged = uploader.stage(std::move(texture)); });
            worker.join();
        };
        // mezitim se kresli dal, z jine textury
        const Assets::TextureHandle other{ 4, 0 };
        s.backend.textureRegister(other, plainTexture(64, 64, 0xFF336699u));
        s.drawingState.texture = other;
        const std::vector<uint32_t> otherPicture = picture();
        std::atomic<bool> uploaded = false;
        std::thread worker([&]
        {
            staged = uploader.stage(Render::prepareTexture(data));
            uploaded = true;
        });
        int framesMeanwhile = 0;
        bool sameMeanwhile = true;
        while (!uploaded)
        {
            sameMeanwhile = picture() == otherPicture && sameMeanwhile;
            ++framesMeanwhile;
        }
        worker.join();
        check(framesMeanwhile > 0 && sameMeanwhile, "d3d12 nahravac: behem nahravani se kresli dal a obraz je v poradku");
        s.drawingState.texture = slot;
        check(staged.status() == Render::StagedStatus::Ready && !s.backend.textureResident(slot), "d3d12 nahravac: textura je na karte, do mista ji da az backend");
        // kreslici fronta ji do cteni prevede sama jen ze stavu COMMON; jiny stav tu vytkne ladici vrstva
        check(readTexture<uint32_t>(*staged.content.texture.Get(), D3D12_RESOURCE_STATE_COMMON) == data.pixels,
            "d3d12 nahravac: pixely jsou cele a textura zustala ve stavu COMMON");
        bool levelsMatch = true;
        const Render::PreparedTexture reference = Render::prepareTexture(data);
        for (uint32_t level = 1; level < staged.content.texture->GetDesc().MipLevels; ++level)
        {
            const uint32_t across = std::min(level, reference.levels.levelsU - 1);
            const uint32_t down = std::min(level, reference.levels.levelsV - 1);
            const uint32_t* const from = reference.levels.texels.data() + reference.levels.offsets[size_t(down) * reference.levels.levelsU + across];
            const size_t texels = size_t(std::max(data.width >> level, 1u)) * std::max(data.height >> level, 1u);
            levelsMatch = readTexture<uint32_t>(*staged.content.texture.Get(), D3D12_RESOURCE_STATE_COMMON, level) == std::vector<uint32_t>(from, from + texels) && levelsMatch;
        }
        check(levelsMatch, "d3d12 nahravac: na karte jsou vsechny zmensene urovne, ktere spocital procesor");
        checkDebugLayer("nahrana textura");
        check(s.backend.textureAttach(slot, std::move(staged)) && s.backend.textureResident(slot), "d3d12 nahravac: backend texturu prevezme");
        // zmensene urovne tu pocital procesor a tam karta: jinak zaokrouhluji a u liche strany
        // jinak prumeruji, obraz se proto smi nepatrne lisit (obsah urovni je overeny vyse)
        const auto meanDifference = [](const std::vector<uint32_t>& a, const std::vector<uint32_t>& b)
        {
            double sum = 0.0;
            for (size_t i = 0; i < a.size(); ++i)
            {
                for (uint32_t shift = 0; shift < 24; shift += 8)
                {
                    sum += std::abs(int(a[i] >> shift & 0xFFu) - int(b[i] >> shift & 0xFFu));
                }
            }
            return sum / (3.0 * double(a.size()));
        };
        const std::vector<uint32_t> attached = picture();
        std::printf("d3d12 nahravac: prumerny rozdil od urovni z karty %.2f, od prazdneho mista %.2f\n",
            meanDifference(attached, expected), meanDifference(empty, expected));
        check(meanDifference(empty, expected) > 20.0 && meanDifference(attached, expected) < 3.0, "d3d12 nahravac: z prevzate textury se kresli stejne");
        check(picture() == attached, "d3d12 nahravac: a v dalsim snimku se nic nezmeni");
        checkDebugLayer("nahravac textur");

        logged("");
        Render::PreparedTexture huge;
        huge.data = plainTexture(20000, 1, 0u);
        stageOnWorker(std::move(huge));
        check(staged.status() == Render::StagedStatus::Failed && contains(staged.error(), "20000 x 1"), "d3d12 nahravac: moc velka textura selze a rekne proc");
        check(!s.backend.textureAttach(slot, std::move(staged)) && !s.backend.textureResident(slot) && logged("textureAttach selhalo") == 1,
            "d3d12 nahravac: nepovedena textura se nezapoji a misto zustane prazdne");
        Render::PreparedTexture withoutLevels;
        withoutLevels.data = plainTexture(8, 8, 0u);
        stageOnWorker(std::move(withoutLevels));
        check(staged.status() == Render::StagedStatus::Failed && contains(staged.error(), "zmensene urovne"), "d3d12 nahravac: textura bez zmensenych urovni selze");
        stageOnWorker(Render::PreparedTexture{});
        check(staged.status() == Render::StagedStatus::Failed, "d3d12 nahravac: neplatna data selzou");
        stageOnWorker(Render::prepareTexture(data));
        check(s.backend.textureAttach(slot, std::move(staged)) && picture() == attached, "d3d12 nahravac: po selhani to jde znovu");
        logged("");
        checkDebugLayer("nahravac textur po chybe");
    }

    // Nahravac siti na pracovnim vlakne: kresli se totez jako z meshe registrovaneho pri startu.
    void testMeshUploader()
    {
        BackendScenes::SceneStage<GuardedBackendWarp> s;
        check(Render::StreamsMeshes<GuardedBackendWarp>, "d3d12 site: backend je umi nahravat za behu");
        Geometry::MeshData data = Geometry::MeshFactory::CreateCube(2.0f);
        const Assets::MeshHandle registered = s.add(Geometry::MeshData(data));
        const Assets::MeshHandle slot{ registered.index + 5, 0 };
        s.backend.meshReserve(slot);
        const auto picture = [&](Assets::MeshHandle mesh)
        {
            s.backend.clear(s.drawingState);
            s.draw(mesh, Mtx4::Translation(0.0f, 0.0f, -5.0f) * Mtx4::RotationY(0.9f), Core::Color(200, 120, 40));
            const PresentImage image = s.backend.finishFrame(s.color);
            return std::vector<uint32_t>(image.pixels, image.pixels + size_t(image.width) * image.height);
        };
        const std::vector<uint32_t> expected = picture(registered);
        const std::vector<uint32_t> empty = picture(slot);
        check(expected != empty, "d3d12 site: misto bez obsahu se nekresli");

        Render::MeshUploaderD3D12<Platform::ContextD3D12Warp> uploader;
        std::shared_ptr<Render::MeshD3D12> staged;
        const auto stageOnWorker = [&]()
        {
            std::thread worker([&] { staged = uploader.stage(data); });
            worker.join();
        };
        stageOnWorker();
        check(staged && picture(slot) == empty, "d3d12 site: nahrana sit se do mista dostane az zapojenim");
        check(s.backend.meshAttach(slot, std::move(staged)) && picture(slot) == expected && picture(slot) == expected,
            "d3d12 site: ze zapojene se kresli stejne, i v dalsim snimku");
        checkDebugLayer("nahravac siti");

        // vymena a uvolneni, kdyz uz ji zapsane kresleni pouziva
        stageOnWorker();
        s.backend.clear(s.drawingState);
        s.draw(slot, Mtx4::Translation(0.0f, 0.0f, -5.0f) * Mtx4::RotationY(0.9f), Core::Color(200, 120, 40));
        s.backend.meshEvict(slot);
        const PresentImage image = s.backend.finishFrame(s.color);
        check(std::vector<uint32_t>(image.pixels, image.pixels + size_t(image.width) * image.height) == expected,
            "d3d12 site: uvolneni pocka na kresleni, ktere ji uz pouziva");
        check(picture(slot) == empty, "d3d12 site: uvolnena se nekresli");
        check(s.backend.meshAttach(slot, std::move(staged)) && picture(slot) == expected, "d3d12 site: do uvolneneho mista jde zapojit dalsi");

        logged("");
        check(!s.backend.meshAttach(slot, std::shared_ptr<Render::MeshD3D12>()) && picture(slot) == empty && logged("meshAttach selhalo") == 1,
            "d3d12 site: chybejici sit se nezapoji, misto zustane prazdne a ohlasi se to");
        data.customCount = 1;
        data.custom.assign(data.positions.size(), 0.5f);
        stageOnWorker();
        check(!s.backend.meshAttach(slot, std::move(staged)) && !s.backend.deviceLost(), "d3d12 site: sit s vlastnimi hodnotami vrcholu se odmitne");
        logged("");
        checkDebugLayer("nahravac siti po vymene");
    }

    // Softwarova karta, ktera ma volno, kolik test rekne.
    struct TightMemory : Platform::ContextD3D12Warp
    {
        static inline std::atomic<uint64_t> available = 0;

        uint64_t freeVideoMemory() const noexcept
        {
            return available;
        }
    };

    // Nahravac nesmi pamet karty preplnit: obsah, ktery se nevejde, odmitne a rekne proc.
    void testVideoMemoryGuard()
    {
        const Platform::ContextD3D12Warp context;
        check(context.freeVideoMemory() > 0, "d3d12 pamet karty: volne misto se da zjistit nebo neni zname");
        constexpr uint64_t kSpare = uint64_t(512) << 20;
        const Assets::TextureData picture = plainTexture(1024, 1024, 0xFF102030u);   // 4 MB a zmensene urovne
        const Geometry::MeshData cube = Geometry::MeshFactory::CreateCube(2.0f);
        Render::TextureUploaderD3D12<TightMemory> textures;
        Render::MeshUploaderD3D12<TightMemory> meshes;
        const auto textureFits = [&](uint64_t available)
        {
            TightMemory::available = available;
            return textures.stage(Render::prepareTexture(picture)).status() == Render::StagedStatus::Ready;
        };
        check(!textureFits(kSpare + (uint64_t(5) << 20)) && textureFits(kSpare + (uint64_t(6) << 20)) && textureFits(UINT64_MAX),
            "d3d12 pamet karty: textura se nahraje, jen kdyz se vejde i se zmensenymi urovnemi a zbude rezerva");
        TightMemory::available = uint64_t(100) << 20;
        check(contains(textures.stage(Render::prepareTexture(picture)).error(), "zbyva jen 100 MB"), "d3d12 pamet karty: odmitnuti rekne, kolik zbyva");
        check(contains(thrown([&] { meshes.stage(cube); }), "zbyva jen 100 MB"), "d3d12 pamet karty: totez plati pro site");
        TightMemory::available = kSpare + (uint64_t(1) << 20);
        check(thrown([&] { meshes.stage(cube); }).empty(), "d3d12 pamet karty: kdyz se misto uvolni, sit se nahraje");
    }

    // Nahravace textur a siti maji jednu frontu, ktera umi jen kopirovat.
    void testUploadQueue()
    {
        const Platform::ContextD3D12Warp context;
        std::shared_ptr<Render::UploadQueueD3D12> first = Render::UploadQueueD3D12::of(context.device());
        const std::shared_ptr<Render::UploadQueueD3D12> second = Render::UploadQueueD3D12::of(context.device());
        check(first == second && first->onCard().GetDesc().Type == D3D12_COMMAND_LIST_TYPE_COPY, "d3d12 nahravani: jedna spolecna fronta, jen na kopie");

        // dva nahravace naraz ze dvou vlaken
        Render::TextureUploaderD3D12<Platform::ContextD3D12Warp> textures;
        Render::MeshUploaderD3D12<Platform::ContextD3D12Warp> meshes;
        const Geometry::MeshData cube = Geometry::MeshFactory::CreateCube(2.0f);
        bool texturesDone = true;
        bool meshesDone = true;
        std::thread textureWorker([&]
        {
            for (uint32_t i = 0; i < 20; ++i)
            {
                texturesDone = textures.stage(Render::prepareTexture(plainTexture(300 + i, 200, 0xFF102030u))).status() == Render::StagedStatus::Ready && texturesDone;
            }
        });
        std::thread meshWorker([&]
        {
            for (uint32_t i = 0; i < 60; ++i)
            {
                meshesDone = meshes.stage(cube)->indexCount == cube.indices.size() && meshesDone;
            }
        });
        textureWorker.join();
        meshWorker.join();
        check(texturesDone && meshesDone, "d3d12 nahravani: textury a site se nahravaji ze dvou vlaken naraz");
        const std::string complaint = takeComplaint(context.device());
        check(complaint.empty(), "d3d12 ladici vrstva nic nevytkla: spolecna fronta " + complaint);
    }

    void testFrameStats()
    {
        BackendScenes::SceneStage<GuardedBackendWarp> s;
        const auto cube = s.add(Geometry::MeshFactory::CreateCube(1.0f));
        const Mtx4 model = Mtx4::Translation(0.0f, 0.0f, -4.0f);
        const auto counts = [&]
        {
            const Render::FrameStats f = s.backend.frameStatsTake();
            return std::pair{ f.trianglesSubmitted, f.trianglesDrawn };
        };
        using Pair = std::pair<uint64_t, uint64_t>;
        s.draw(cube, model, Core::Color(1, 2, 3));
        check(counts() == Pair{ 0, 0 }, "d3d12 statistika: vypnuta nic nepocita");
        s.backend.frameStatsEnable(true);
        s.draw(cube, model, Core::Color(1, 2, 3));
        s.draw(cube, Mtx4::Translation(0.0f, 0.0f, 9.0f), Core::Color(1, 2, 3));   // za kamerou
        (void)s.backend.finishFrame(s.color);
        check(counts() == Pair{ 24, 12 } && counts() == Pair{ 0, 0 }, "d3d12 statistika: odeslane, nakreslene a po vydani od nuly");
        s.draw(cube, model, Core::Color(1, 2, 3));
        check(counts() == Pair{ 12, 12 }, "d3d12 statistika: i bez vydaneho snimku");
        s.draw(cube, model, Core::Color(1, 2, 3));
        s.backend.frameStatsEnable(false);
        s.backend.frameStatsEnable(true);
        s.draw(cube, model, Core::Color(1, 2, 3));
        check(counts() == Pair{ 12, 12 }, "d3d12 statistika: nevyzvednute se po novem zapnuti zahodi");
        checkDebugLayer("statistika");
    }

    // mista v tabulce textur
    void testResourceViews()
    {
        const Platform::ContextD3D12Warp context;
        Render::ResourceViewsD3D12 views(context.device());
        using Slot = Render::ResourceViewsD3D12::Slot;
        {
            const Slot a(views), b(views);
            check(a.index > 1 && b.index > 1 && a.index != b.index && views.cpu(a.index).ptr != views.cpu(b.index).ptr
                && views.gpu(a.index).ptr != views.gpu(b.index).ptr, "d3d12 tabulka textur: kazdy ma sve misto a prvni dve jsou volna");
        }
        std::vector<std::unique_ptr<Slot>> all;
        const std::string full = thrown([&]
        {
            for (uint32_t i = 0; i < Render::ResourceViewsD3D12::kSlots; ++i)
            {
                all.push_back(std::make_unique<Slot>(views));
            }
        });
        check(all.size() == Render::ResourceViewsD3D12::kSlots - 2 && contains(full, "vic textur"), "d3d12 tabulka textur: plna vyhodi vyjimku");
        all.pop_back();
        check(thrown([&] { const Slot again(views); }).empty(), "d3d12 tabulka textur: vracene misto jde pouzit znovu");

        // textura, pro jejiz urovne uz neni misto, po sobe nic zapsaneho nenecha
        Render::CommandQueueD3D12 commands(context.device());
        Render::MipmapsD3D12 mipmaps(context.device());
        all.resize(all.size() - 2);   // zbyvaji tri mista, je jich potreba 1 + 2 * 6
        check(contains(thrown([&] { Render::TextureD3D12(context.device(), commands, views, mipmaps, plainTexture(64, 64, 0u)); }), "vic textur")
            && SUCCEEDED(commands.submitAndWait()), "d3d12 textura bez mista pro urovne: vyjimka a prikazy jdou predat dal");
        const std::string complaint = takeComplaint(context.device());
        check(complaint.empty(), "d3d12 ladici vrstva nic nevytkla: textura bez mista pro urovne " + complaint);
    }

    // pamet pro data kresleni po snimku slouzi dalsimu
    void testUploadMemoryReuse()
    {
        BackendScenes::SceneStage<Render::BackendD3D12<Warp, Render::FrameOutputD3D12::Memory>> s;
        const auto cube = s.add(Geometry::MeshFactory::CreateCube(1.0f));
        const auto frame = [&]
        {
            for (int i = 0; i < 3000; ++i)
            {
                s.draw(cube, Mtx4::Translation(0.0f, 0.0f, 50.0f), Core::Color(200, 120, 40));
            }
            s.backend.finishFrame(s.color);
            return s.backend.uploadBlockCount();
        };
        const size_t first = frame();
        check(first > 1 && frame() == first && frame() == first, "d3d12 pamet kresleni: dalsi stejny snimek zadny blok neprida");
    }

    // mista ve spolecnych blocich; ze v nich jsou spravna data, ukaze kresleni
    void testMeshMemory()
    {
        {
            const Platform::ContextD3D12Warp context;
            Render::CommandQueueD3D12 commands(context.device());
            Render::MeshMemoryD3D12 memory(context.device());
            constexpr size_t kBytes = 1000;
            std::vector<D3D12_GPU_VIRTUAL_ADDRESS> places;
            for (int i = 0; i < 1000; ++i)
            {
                const auto piece = memory.place(commands, kBytes, "zkouska");
                std::memset(piece.data, i, kBytes);
                places.push_back(piece.address);
            }
            std::sort(places.begin(), places.end());
            bool apart = true;
            for (size_t i = 0; i < places.size(); ++i)
            {
                const bool clear = i == 0 || places[i] - places[i - 1] >= kBytes;
                apart = apart && clear && places[i] % 16 == 0;
            }
            check(apart, "d3d12 pamet meshu: kousky se neprekryvaji a jsou zarovnane");
            check(memory.cardBlockCount() < 10, "d3d12 pamet meshu: tisic malych meshu se vejde do par bloku");
            check(memory.waitingBytes() == 1000 * kBytes, "d3d12 pamet meshu: vi, kolik ceka v kopiich");
            check(SUCCEEDED(commands.submitAndWait()), "d3d12 pamet meshu: kopie projdou");
            memory.submitted();
            check(memory.waitingBytes() == 0, "d3d12 pamet meshu: po predani nic neceka");
            const auto large = memory.place(commands, size_t(40) << 20, "zkouska");
            std::memset(large.data, 1, size_t(40) << 20);
            const auto after = memory.place(commands, kBytes, "zkouska");
            check(large.data && after.data && SUCCEEDED(commands.submitAndWait()), "d3d12 pamet meshu: mesh vetsi nez blok dostane svuj");
            const std::string complaint = takeComplaint(context.device());
            check(complaint.empty(), "d3d12 ladici vrstva nic nevytkla: pamet meshu " + complaint);
        }

        // Dva meshe nahrane tymz seznamem, ktery je hned kresli, a treti po
        // snimku: jeho misto v bloku na karte a v kopiich se uz lisi, jako po
        // davce pri startu.
        BackendScenes::SceneStage<Render::BackendD3D12<Warp, Render::FrameOutputD3D12::Memory>> s;
        const auto pictureOf = [&](auto mesh)
        {
            s.draw(mesh, Mtx4::Translation(0.0f, 0.0f, -5.0f), Core::Color(200, 120, 40));
            const PresentImage image = s.backend.finishFrame(s.color);
            const auto* const first = image.pixels;
            std::vector<uint32_t> out(first, first + (first ? size_t(image.width) * image.height : 0));
            s.backend.clear(s.drawingState);
            return out;
        };
        const auto tiny = s.add(Geometry::MeshFactory::CreateCube(0.5f));
        const auto large = s.add(Geometry::MeshFactory::CreateCube(2.0f));
        const auto tinyPicture = pictureOf(tiny);
        const auto largePicture = pictureOf(large);
        const auto tinyAgain = s.add(Geometry::MeshFactory::CreateCube(0.5f));
        check(tinyPicture != largePicture && pictureOf(tinyAgain) == tinyPicture && pictureOf(large) == largePicture,
              "d3d12 pamet meshu: kazdy mesh ma v obraze sva data, i nahrany po snimku");
        checkDebugLayer("pamet meshu");
    }

    void testUploadMemory()
    {
        const Platform::ContextD3D12Warp context;
        Render::UploadMemoryD3D12 memory(context.device());
        constexpr size_t kHalf = Render::UploadMemoryD3D12::kBlockBytes / 2;
        const auto a = memory.allocate(100), b = memory.allocate(kHalf), c = memory.allocate(kHalf);
        std::memset(a.data, 1, 100);
        std::memset(b.data, 2, kHalf);
        std::memset(c.data, 3, kHalf);
        check(static_cast<unsigned char*>(a.data)[99] == 1 && static_cast<unsigned char*>(b.data)[kHalf - 1] == 2 && a.address % 256 == 0 && b.address % 256 == 0
            && b.address >= a.address + 100, "d3d12 pamet kresleni: kousky se neprekryvaji a jsou zarovnane");
        memory.reset();
        const auto again = memory.allocate(100);
        const auto second = memory.allocate(kHalf);
        const auto third = memory.allocate(kHalf);
        check(again.data == a.data && second.data == b.data && third.data == c.data, "d3d12 pamet kresleni: dalsi snimek pouzije tytez bloky");
    }

    // Smi se zkouset i skutecna karta? GLIBPP_TESTS_NO_CARD=1 ji vynecha (kdyz je podezreni,
    // ze ji neco zasekne: muze zamrznout cely pocitac).
    bool hasCard()
    {
        char forbidden[2] = {};
        if (GetEnvironmentVariableA("GLIBPP_TESTS_NO_CARD", forbidden, sizeof(forbidden)) > 0)
        {
            std::printf("PRESKOCENO: skutecna karta (GLIBPP_TESTS_NO_CARD)\n");
            return false;
        }
        const std::string missing = thrown([] { Platform::ContextD3D12 probe; });
        if (!missing.empty())
        {
            std::printf("PRESKOCENO: %s\n", missing.c_str());
        }
        return missing.empty();
    }

    void testThreadsAndPipeline()
    {
        const std::vector<uint32_t> expected = frameOf<Render::GuardedBackendDIB>();
        check(expected.size() == 50 * 40 && frameOf<GuardedBackendWarp>() == expected, "d3d12 krok snimku s pozadim da stejny obraz jako DIB");

        // dva backendy kresli soucasne, kazdy na svem vlakne (zarizeni maji spolecne)
        std::atomic<int> good{ 0 };
        const auto work = [&]
        {
            try
            {
                for (int i = 0; i < 20; ++i)
                {
                    if (frameOf<Render::GuardedBackendD3D12<Platform::ContextD3D12Warp>>() == expected)
                    {
                        ++good;
                    }
                }
            }
            catch (...) {}
        };
        std::thread other(work);
        work();
        other.join();
        check(good == 40, "d3d12 dva backendy na dvou vlaknech soucasne: vsechny snimky spravne");

        if (hasCard())
        {
            check(frameOf<Render::GuardedBackendD3D12<Platform::ContextD3D12>>() == expected, "d3d12 na skutecne karte: stejne pozadi jako DIB");
        }
    }

    // Tytez sceny jako na DIB. Co vytkla ladici vrstva, se cte jen od softwarove
    // karty (Warp), volajici to po scenach zkontroluje.
    void testScenes(const char* what, void (*scenes)())
    {
        logged("");
        const std::string failed = thrown(scenes);
        check(failed.empty(), std::string("d3d12 ") + what + ": nic nevyhodi" + (failed.empty() ? failed : ": " + failed));
        check(logged("selhal") == 0, std::string("d3d12 ") + what + ": zadna ohlasena chyba");
    }

    // Kazda skupina muze bezet sama ve svem procesu, vrstvu si proto zapne kazda.
    void begin(const char* name)
    {
        section(name);
        // jen jednou za beh: zapnuti by odebralo zarizeni, ktera uz ziji
        static const bool enabled = enableDebugLayer();
        debugLayer = enabled;
        if (!debugLayer)
        {
            std::printf("PRESKOCENO: ladici vrstva Direct3D 12 neni nainstalovana, jeji kontroly se nekonaji\n");
        }
    }

    void testChoice()
    {
        using namespace GLibpp::Host;
        check(parseBackendRequest("D3D12") == BackendRequest::D3D12, "backend: d3d12 se precte bez ohledu na velikost pismen");
        const BackendChoice choice = chooseBackend(BackendRequest::D3D12, BackendAvailability{});
        check(choice.ok && choice.backend == BackendKind::D3D12 && !choice.automatic && !choice.reason.empty(),
            "backend: vyslovne Direct3D 12 se vybere (jestli na stroji jde, rekne az vznik backendu)");
        check(std::string(backendName(BackendKind::D3D12)) == GuardedBackendWarp::kBackendName, "backend: jmeno D3D12 souhlasi s backendem");
    }
}

void GLibppTests::runD3D12Tests()
{
    D3D12Test::begin("Direct3D 12");
    const std::string failed = D3D12Test::thrown([]
    {
        D3D12Test::testClear();
        D3D12Test::testResize();
        D3D12Test::testFrameOnCard(1);
        D3D12Test::testFrameOnCard(4);
        D3D12Test::testUploadMemory();
        D3D12Test::testResourceViews();
        D3D12Test::testDrawing();
        D3D12Test::testTextures();
        D3D12Test::testTextureTargets();
        D3D12Test::testStreaming();
        D3D12Test::testTextureUploader();
        D3D12Test::testMeshUploader();
        D3D12Test::testFrameStats();
        D3D12Test::testUploadMemoryReuse();
        D3D12Test::testMeshMemory();
        D3D12Test::testQueueRecovers();
        D3D12Test::testCardDoesNotAnswer();
        D3D12Test::testUploadQueue();
        D3D12Test::testVideoMemoryGuard();
        D3D12Test::testFailedFrame();
        D3D12Test::testDeviceLost();
        D3D12Test::testThreadsAndPipeline();
    });
    check(failed.empty(), "d3d12: backend nic nevyhodi" + (failed.empty() ? failed : ": " + failed));
    D3D12Test::logged("");
    D3D12Test::testChoice();
}

void GLibppTests::runD3D12SceneTests()
{
    D3D12Test::begin("Direct3D 12 - sceny");
    D3D12Test::testScenes("sceny", []
    {
        BackendScenes::runDrawingScenes<D3D12Test::GuardedBackendWarp>(12);   // anizotropni filtr i bez zmensenych urovni
    });
    D3D12Test::checkDebugLayer("sceny");
}

void GLibppTests::runD3D12LightTests()
{
    D3D12Test::begin("Direct3D 12 - svetlo a stiny");
    D3D12Test::testScenes("svetlo a stiny", []
    {
        BackendScenes::runLightScenes<D3D12Test::GuardedBackendWarp>();
    });
    D3D12Test::checkDebugLayer("svetlo a stiny");
}

void GLibppTests::runD3D12CardSceneTests()
{
    D3D12Test::begin("Direct3D 12 - sceny na skutecne karte");
    if (D3D12Test::hasCard())
    {
        D3D12Test::testScenes("sceny na karte", []
        {
            BackendScenes::runDrawingScenes<Render::GuardedBackendD3D12<Platform::ContextD3D12>>(12);
        });
    }
}

void GLibppTests::runD3D12CardLightTests()
{
    D3D12Test::begin("Direct3D 12 - svetlo a stiny na skutecne karte");
    if (D3D12Test::hasCard())
    {
        D3D12Test::testScenes("svetlo a stiny na karte", []
        {
            BackendScenes::runLightScenes<Render::GuardedBackendD3D12<Platform::ContextD3D12>>();
        });
    }
}
