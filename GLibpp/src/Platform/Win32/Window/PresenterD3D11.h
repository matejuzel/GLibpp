#pragma once

#include "CompositorWin32.h"
#include "Log.h"
#include "PresentPacing.h"
#include "Presenter.h"
#include "WindowWin32.h"

#include <cstdint>
#include <iterator>
#include <stdexcept>
#include <string>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_5.h>
#include <wrl/client.h>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")

namespace GLibpp::Platform
{

    // Zarizeni D3D11 na hardwarovem adapteru s BGRA. device a context mohou byt
    // nullptr: pak je to jen zkouska, jestli by slo vytvorit.
    inline HRESULT createHardwareDeviceD3D11(ID3D11Device** device, ID3D11DeviceContext** context) noexcept
    {
        const D3D_FEATURE_LEVEL levels[] = {
            D3D_FEATURE_LEVEL_11_0,
            D3D_FEATURE_LEVEL_10_1,
            D3D_FEATURE_LEVEL_10_0,
        };
        return D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                 levels, static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION,
                                 device, nullptr, context);
    }

    // Jde na tomhle stroji vytvorit zarizeni D3D11, ktere PresenterD3D11
    // potrebuje (hardwarovy adapter, BGRA)? Zkouska bez vytvoreni zarizeni;
    // nacte d3d11.dll. problem = staticky text, kdyz ne. Libovolne vlakno.
    inline bool presenterD3D11Available(const char** problem = nullptr) noexcept
    {
        if (FAILED(createHardwareDeviceD3D11(nullptr, nullptr)))
        {
            if (problem)
            {
                *problem = "D3D11CreateDevice odmitlo hardwarovy adapter s BGRA";
            }
            return false;
        }
        return true;
    }

    // Ukazuje obrazy v okne pres Direct3D 11 (Render::FramePresenter, backlog
    // Present-2), stejne pro vsechny backendy krome Direct3D 12, ktery ma svuj
    // (PresenterD3D12): obraz z pameti se nahraje do
    // zadniho bufferu swap chainu a ten se preklopi.
    //
    // Proc: swap chain v rezimu flip (DXGI_SWAP_EFFECT_FLIP_DISCARD) je
    // jedina cesta k promenne obnovovaci frekvenci (G-Sync / FreeSync) - panel
    // ukaze snimek, jakmile je hotovy, takze snimek o neco delsi nez perioda
    // obrazovky neceka na dalsi obnoveni (s GDI a DwmFlush ano: snimek 5,4 ms
    // na 199Hz panelu se stridave ukazal na 5 a 10 ms). G-Sync v okne musi byt
    // zapnuty v ovladaci (NVIDIA: "pro okno i celou obrazovku").
    //
    // Takt: se zapnutym vsync pocka na obrazovku uz Present v show; kdyz ne
    // (prvni snimek, selhani, zakryte okno), pocka waitForDisplay na
    // kompozitor - viz PresentPacing. Bez vsync se neceka a s podporou trhani
    // obrazu jde Present s DXGI_PRESENT_ALLOW_TEARING. Fronta snimku je dlouha
    // 1 (SetMaximumFrameLatency), aby vstup nezpozdoval obraz o vic snimku.
    //
    // Vlakna: vznik, show i zanik na render vlakne (hostitel ho tam stavi).
    // Okno patri jinemu vlaknu, ktere pumpuje zpravy - DXGI mu je pri vzniku
    // a zmene velikosti posila. Okno musi prezit prezenter.
    //
    // Selhani: pri vzniku std::runtime_error (chyba prostredi pri startu).
    // Za behu (zmena velikosti, Present, ztrata zarizeni) nic nehazi:
    // nahlasi prvni neuspech rady, na obrazovce zustane predchozi obraz;
    // ztracene zarizeni zkusi postavit znovu kazdy kRetryShows-ty obraz.
    // Obraz jineho rozmeru nez zadni buffer ho prestavi (zmena velikosti
    // okna). Sam za behu na halde nealokuje (mimo selhani); co si pri
    // UpdateSubresource alokuje runtime nebo ovladac, neni zmereno.
    class PresenterD3D11
    {
    public:

        static constexpr const char* kName = "D3D11";
        static constexpr uint32_t kRetryShows = 120;   // po ztrate zarizeni: dalsi pokus za tolik obrazu

        explicit PresenterD3D11(const WindowWin32& window)
            : window(&window)
        {
            const char* failed = create();
            if (failed)
            {
                throw std::runtime_error(std::string("prezenter D3D11: ") + failed);
            }
            Core::Log::info("prezenter D3D11: swap chain flip, trhani obrazu %s",
                            tearing ? "podporovano" : "nepodporovano");
        }
        explicit PresenterD3D11(const WindowWin32&&) = delete;   // okno musi prezit prezenter

        ~PresenterD3D11()
        {
            release();
        }

        PresenterD3D11(PresenterD3D11&&) noexcept = default;
        PresenterD3D11& operator=(PresenterD3D11&&) = delete;
        PresenterD3D11(const PresenterD3D11&) = delete;
        PresenterD3D11& operator=(const PresenterD3D11&) = delete;

        void show(const Render::PresentImage& image) noexcept
        {
            if (!image.pixels)
            {
                return;
            }
            if (!swapChain)
            {
                // zarizeni se ztratilo - novy pokus jen obcas, at se hlaseni a
                // stavba nedeje kazdy snimek
                ++showsSinceLoss;
                if (showsSinceLoss < kRetryShows)
                {
                    return;
                }
                showsSinceLoss = 0;
                if (const char* failed = create())
                {
                    report(failed, S_OK);
                    release();
                    return;
                }
                Core::Log::info("prezenter D3D11: zarizeni znovu postavene");
            }

            if (!backBuffer || image.width != bufferWidth || image.height != bufferHeight)
            {
                // bez zadniho bufferu nesmi zustat platny rozmer: jinak by se
                // pri navratu okna na puvodni rozmer kreslilo do nicoho
                backBuffer.Reset();
                bufferWidth = 0;
                bufferHeight = 0;
                const HRESULT hr = swapChain->ResizeBuffers(0, image.width, image.height,
                    DXGI_FORMAT_UNKNOWN, swapFlags);
                if (FAILED(hr))
                {
                    fail("zmena velikosti swap chainu selhala", hr);
                    return;
                }
                if (const char* failed = takeBackBuffer())
                {
                    fail(failed, S_OK);
                    return;
                }
                bufferWidth = image.width;
                bufferHeight = image.height;
            }

            context->UpdateSubresource(backBuffer.Get(), 0, nullptr, image.pixels, image.width * 4u, 0);
            const UINT flags = (pacing.mayTear() && tearing) ? DXGI_PRESENT_ALLOW_TEARING : 0u;
            const UINT syncInterval = pacing.syncInterval();
            const HRESULT hr = swapChain->Present(syncInterval, flags);
            if (FAILED(hr))
            {
                fail("Present selhalo", hr);
                return;
            }
            failing = false;
            // zakryte nebo zmensene okno: flip model na obrazovku neceka
            pacing.presented(syncInterval > 0 && hr != DXGI_STATUS_OCCLUDED);
        }

        double refreshHz() const noexcept
        {
            return compositorRefreshHz();
        }

        // Kdyz na obrazovku cekal uz Present, jen se vrati; jinak ceka na
        // kompozitor, takze se takt neztrati ani se ztracenym zarizenim.
        bool waitForDisplay(uint32_t count) noexcept
        {
            return pacing.alreadyWaited(count) || waitForCompositor(count);
        }

    private:

        // Postavi zarizeni, swap chain v rozmeru klientske plochy a zadni
        // buffer. nullptr = povedlo se, jinak co selhalo (staticky text).
        const char* create() noexcept
        {
            const HWND hwnd = window->getHwnd();
            if (!hwnd)
            {
                return "okno jeste neexistuje";
            }

            if (FAILED(createHardwareDeviceD3D11(&device, &context)))
            {
                return "D3D11CreateDevice selhalo";
            }

            Microsoft::WRL::ComPtr<IDXGIDevice1> dxgiDevice;
            Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
            Microsoft::WRL::ComPtr<IDXGIFactory2> factory;
            if (FAILED(device.As(&dxgiDevice)) || FAILED(dxgiDevice->GetAdapter(&adapter))
                || FAILED(adapter->GetParent(IID_PPV_ARGS(&factory))))
            {
                return "tovarna DXGI k zarizeni neni";
            }
            dxgiDevice->SetMaximumFrameLatency(1);

            // trhani obrazu (Present bez cekani, i s promennou frekvenci) umi az DXGI 1.5
            tearing = false;
            Microsoft::WRL::ComPtr<IDXGIFactory5> factory5;
            if (SUCCEEDED(factory.As(&factory5)))
            {
                BOOL allow = FALSE;
                const HRESULT asked = factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING,
                    &allow, sizeof(allow));
                tearing = SUCCEEDED(asked) && allow;
            }
            swapFlags = tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0u;

            const uint32_t width = window->getClientWidth();
            const uint32_t height = window->getClientHeight();
            DXGI_SWAP_CHAIN_DESC1 desc{};
            desc.Width = width ? width : 1;
            desc.Height = height ? height : 1;
            desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;          // = 0xAARRGGBB v pameti little-endian
            desc.SampleDesc.Count = 1;
            desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            desc.BufferCount = 2;
            desc.Scaling = DXGI_SCALING_NONE;                  // 1 : 1 od leveho horniho rohu, jako GDI
            desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
            desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
            desc.Flags = swapFlags;
            Microsoft::WRL::ComPtr<IDXGISwapChain1> chain;
            if (FAILED(factory->CreateSwapChainForHwnd(device.Get(), hwnd, &desc, nullptr, nullptr, &chain)))
            {
                return "CreateSwapChainForHwnd selhalo";
            }
            factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);   // Alt+Enter neni nase vec
            swapChain = chain;
            bufferWidth = desc.Width;
            bufferHeight = desc.Height;
            return takeBackBuffer();
        }

        // V D3D11 je u swap chainu flip pristupny jen buffer 0 a je to vzdy
        // aktualni zadni buffer - staci ho vzit jednou po vzniku a po zmene
        // velikosti (pred ni se musi pustit).
        const char* takeBackBuffer() noexcept
        {
            const HRESULT hr = swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
            return FAILED(hr) ? "zadni buffer swap chainu neni" : nullptr;
        }

        // Neuspech za behu: nahlasit prvni z rady; ztracene zarizeni pustit,
        // show ho pozdeji postavi znovu.
        void fail(const char* what, HRESULT hr) noexcept
        {
            const bool lost = hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET
                || (device && FAILED(device->GetDeviceRemovedReason()));
            report(lost ? "zarizeni ztraceno" : what, hr);
            if (lost)
            {
                release();
            }
        }

        void report(const char* what, HRESULT hr) noexcept
        {
            if (!failing)
            {
                Core::Log::error("prezenter D3D11: %s (HRESULT 0x%08lX); "
                                 "dalsi selhani se nehlasi, dokud se to nepovede",
                                 what, static_cast<unsigned long>(hr));
            }
            failing = true;
        }

        void release() noexcept
        {
            backBuffer.Reset();
            swapChain.Reset();
            if (context)
            {
                // D3D11 swap chain rusi odlozene; dokud existuje, jiny k tomuto oknu nevznikne
                context->ClearState();
                context->Flush();
            }
            context.Reset();
            device.Reset();
            bufferWidth = 0;
            bufferHeight = 0;
            showsSinceLoss = 0;
        }

        const WindowWin32* window;
        PresentPacing pacing;
        Microsoft::WRL::ComPtr<ID3D11Device> device;
        Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
        Microsoft::WRL::ComPtr<IDXGISwapChain1> swapChain;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
        uint32_t bufferWidth = 0;
        uint32_t bufferHeight = 0;
        UINT swapFlags = 0;
        bool tearing = false;
        bool failing = false;          // probiha rada neuspechu
        uint32_t showsSinceLoss = 0;   // obrazu od ztraty zarizeni
    };

    static_assert(Render::FramePresenter<PresenterD3D11>);

}
