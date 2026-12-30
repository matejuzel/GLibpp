#pragma once

#include "CommandQueueD3D12.h"
#include "CompositorWin32.h"
#include "FrameD3D12.h"
#include "Log.h"
#include "PresentPacing.h"
#include "Presenter.h"
#include "WindowWin32.h"

#include <cstdint>
#include <exception>
#include <memory>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>

#pragma comment(lib, "dxgi.lib")

namespace GLibpp::Platform
{

    // Ukazuje v okne snimky backendu Direct3D 12 (Render::FramePresenter, backlog
    // Funkce-5): snimek zustane na karte, zkopiruje se do zadniho bufferu swap
    // chainu a ten se preklopi. Obraz v pameti procesoru (PresentImage::pixels)
    // neukaze; jiny backend k nemu nepatri (Host::choosePresenter).
    //
    // Swap chain v rezimu flip umoznuje promennou obnovovaci frekvenci stejne
    // jako PresenterD3D11. Takt: se zapnutym vsync se v show pocka, az se
    // uvolni misto ve fronte na obrazovku (je dlouha 1, aby se obraz nezpozdoval); kdyz
    // to nejde, ceka waitForDisplay na kompozitor - viz PresentPacing. Bez vsync
    // se neceka.
    //
    // Vlakna: vznik, show i zanik na render vlakne. Okno musi prezit prezenter.
    //
    // Swap chain vznikne az s prvnim snimkem, protoze kartu vybira backend.
    // Selhani je proto vzdy selhani za behu: ohlasi se prvni neuspech rady,
    // na obrazovce zustane predchozi obraz (na zacatku prazdne okno) a novy
    // pokus prijde po kRetryShows snimcich.
    class PresenterD3D12
    {
    public:

        static constexpr const char* kName = "D3D12";
        static constexpr uint32_t kRetryShows = 120;

        explicit PresenterD3D12(const WindowWin32& window) noexcept : window(&window) {}
        explicit PresenterD3D12(const WindowWin32&&) = delete;   // okno musi prezit prezenter

        ~PresenterD3D12()
        {
            release();
        }

        PresenterD3D12(PresenterD3D12&&) noexcept = default;   // presouva ho Renderer do sebe; puvodni zustane prazdny
        PresenterD3D12& operator=(PresenterD3D12&&) = delete;

        void show(const Render::PresentImage& image) noexcept
        {
            if (!image.d3d12)
            {
                return;
            }
            if (!swapChain)
            {
                if (retryIn > 0)
                {
                    --retryIn;
                    return;
                }
                if (!create(*image.d3d12->device, image.width, image.height))
                {
                    return;
                }
            }
            if (image.width != bufferWidth || image.height != bufferHeight)
            {
                // Present minuleho obrazu muze jeste bezet a drzet buffery
                HRESULT result = commands->submitAndWait();
                if (SUCCEEDED(result))
                {
                    result = swapChain->ResizeBuffers(0, image.width, image.height, DXGI_FORMAT_UNKNOWN, swapFlags);
                }
                if (FAILED(result))
                {
                    fail("zmena velikosti swap chainu", result);
                    return;
                }
                bufferWidth = image.width;
                bufferHeight = image.height;
            }
            if (const HRESULT result = copy(*image.d3d12); FAILED(result))
            {
                fail("kopie snimku", result);
                return;
            }

            const UINT syncInterval = pacing.syncInterval();
            // co zbylo po obrazech, na ktere se necekalo
            while (WaitForSingleObject(frameTaken.get(), 0) == WAIT_OBJECT_0) {}
            const UINT flags = (pacing.mayTear() && tearing) ? DXGI_PRESENT_ALLOW_TEARING : 0u;
            const HRESULT result = swapChain->Present(syncInterval, flags);
            if (FAILED(result))
            {
                fail("Present", result);
                return;
            }
            failing = false;
            // zakryte okno obrazovka neprevezme
            const bool waited = syncInterval > 0 && result != DXGI_STATUS_OCCLUDED
                && WaitForSingleObject(frameTaken.get(), kLongestWaitMs) == WAIT_OBJECT_0;
            pacing.presented(waited);
        }

        double refreshHz() const noexcept
        {
            return compositorRefreshHz();
        }

        bool waitForDisplay(uint32_t count) noexcept
        {
            return pacing.alreadyWaited(count) || waitForCompositor(count);
        }

    private:

        static constexpr DWORD kLongestWaitMs = 200;

        struct CloseHandleOf
        {
            void operator()(HANDLE handle) const noexcept
            {
                CloseHandle(handle);
            }
        };

        // false = nepovedlo se (ohlaseno); zustane bez swap chainu
        bool create(ID3D12Device& device, uint32_t width, uint32_t height) noexcept
        {
            try
            {
                commands = std::make_unique<Render::CommandQueueD3D12>(device);
            }
            catch (const std::exception& e)
            {
                fail(e.what(), E_FAIL);
                return false;
            }

            Render::ComPtr<IDXGIFactory5> factory;
            HRESULT result = CreateDXGIFactory2(0, IID_PPV_ARGS(&factory));
            if (FAILED(result))
            {
                fail("CreateDXGIFactory2", result);
                return false;
            }
            BOOL allow = FALSE;
            const HRESULT asked = factory->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING,
                &allow, sizeof(allow));
            tearing = SUCCEEDED(asked) && allow;
            swapFlags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
            if (tearing)
            {
                swapFlags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
            }

            DXGI_SWAP_CHAIN_DESC1 desc{};
            desc.Width = width;
            desc.Height = height;
            desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;   // jako snimek, kopie barvy neprevadi
            desc.SampleDesc.Count = 1;
            desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            desc.BufferCount = 2;
            desc.Scaling = DXGI_SCALING_NONE;           // 1 : 1 od leveho horniho rohu, jako GDI
            desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
            desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
            desc.Flags = swapFlags;
            Render::ComPtr<IDXGISwapChain1> chain;
            Render::ComPtr<IDXGISwapChain3> ready;
            result = factory->CreateSwapChainForHwnd(&commands->queueOnCard(), window->getHwnd(), &desc,
                nullptr, nullptr, &chain);
            if (SUCCEEDED(result))
            {
                result = chain.As(&ready);
            }
            if (SUCCEEDED(result))
            {
                result = ready->SetMaximumFrameLatency(1);
            }
            if (FAILED(result))
            {
                fail("vznik swap chainu", result);
                return false;
            }
            factory->MakeWindowAssociation(window->getHwnd(), DXGI_MWA_NO_ALT_ENTER);   // Alt+Enter neni nase vec
            frameTaken.reset(ready->GetFrameLatencyWaitableObject());
            if (!frameTaken)
            {
                fail("cekani na obrazovku", E_FAIL);
                return false;
            }

            swapChain = std::move(ready);
            bufferWidth = width;
            bufferHeight = height;
            Core::Log::info("prezenter D3D12: swap chain flip, trhani obrazu %s",
                            tearing ? "podporovano" : "nepodporovano");
            return true;
        }

        // Po navratu uz karta z textury necte.
        HRESULT copy(const Render::FrameD3D12& frame) noexcept
        {
            Render::ComPtr<ID3D12Resource> back;
            const UINT index = swapChain->GetCurrentBackBufferIndex();
            const HRESULT found = swapChain->GetBuffer(index, IID_PPV_ARGS(&back));
            if (FAILED(found))
            {
                return found;
            }
            if (ID3D12GraphicsCommandList* const list = commands->list())
            {
                Render::transitionD3D12(*list, *frame.texture, frame.state, D3D12_RESOURCE_STATE_COPY_SOURCE);
                Render::transitionD3D12(*list, *back.Get(),
                    D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_DEST);
                list->CopyResource(back.Get(), frame.texture);
                Render::transitionD3D12(*list, *back.Get(),
                    D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PRESENT);
                Render::transitionD3D12(*list, *frame.texture, D3D12_RESOURCE_STATE_COPY_SOURCE, frame.state);
            }
            return commands->submitAndWait();   // bez seznamu je neuspech i to
        }

        // Ohlasi prvni neuspech rady a vsechno pusti; show to pozdeji postavi znovu.
        void fail(const char* what, HRESULT result) noexcept
        {
            if (!failing)
            {
                Core::Log::error("prezenter D3D12: %s: selhalo (0x%08lX); "
                                 "dalsi selhani se nehlasi, dokud se to nepovede",
                                 what, static_cast<unsigned long>(result));
            }
            failing = true;
            retryIn = kRetryShows;
            release();
        }

        // Swap chain smi zaniknout, az karta dokonci posledni Present.
        void release() noexcept
        {
            if (commands)
            {
                commands->submitAndWait();
            }
            frameTaken.reset();
            swapChain.Reset();
            commands.reset();
            bufferWidth = 0;
            bufferHeight = 0;
        }

        const WindowWin32* window;
        PresentPacing pacing;
        std::unique_ptr<Render::CommandQueueD3D12> commands;   // zanika az po swap chainu
        Render::ComPtr<IDXGISwapChain3> swapChain;
        std::unique_ptr<void, CloseHandleOf> frameTaken;       // Windows ji nastavi, kdyz obrazovka obraz prevezme
        uint32_t bufferWidth = 0;
        uint32_t bufferHeight = 0;
        UINT swapFlags = 0;
        bool tearing = false;
        bool failing = false;    // probiha rada neuspechu
        uint32_t retryIn = 0;    // za kolik snimku novy pokus
    };

    static_assert(Render::FramePresenter<PresenterD3D12>);

}
