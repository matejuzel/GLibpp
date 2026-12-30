#pragma once

// Spusteni hry na backendu a s prezenterem vybranymi pri startu (backlog
// Engine-15, Present-2).
// Tady - a jen tady - engine vyjmenovava sve backendy: kazdy, ktery je
// v binarce prelozeny, ma s kazdym prezenterem, se kterym jde, vlastni instanci Host::run, a
// runWithBackend jednou na zacatku vybere, kterou zavolat. Vsechno pod tim
// zustava sablonove (zadna vtable, zadne rozhodovani za snimek).
// Novy backend = jeden #include, jedna vetev ve switchi nize a radek v
// probeBackends, kdyz se jeho dostupnost ma zjistit pred volbou (OpenGL a
// D3D12 ne: auto je nevybira a vyslovnou volbu overi az vznik backendu).

#include "BackendChoice.h"
#include "Host.h"
#include "HostOptions.h"
#include "HostPlatformWin32.h"
#include "Log.h"
#include "PresenterChoice.h"
#include "GuardedBackendD3D12.h"
#include "GuardedBackendDIB.h"
#include "GuardedBackendGL.h"

#if defined(GLIB_HAS_CUDA)
#include "GuardedBackendCUDA.h"
#include "RasterizerCUDA.h"   // cudaKernelsUsable
#endif

#include <stdexcept>
#include <string>

namespace GLibpp::Host
{

    // Co tahle binarka a stroj umi. CUDA: zarizeni musi existovat a kernely
    // teto binarky na nem musi jit spustit (cudaKernelsUsable - inicializuje
    // CUDA runtime a driver, proto se vola jen pro CUDA a auto).
    inline BackendAvailability probeBackends() noexcept
    {
        BackendAvailability available;
#if defined(GLIB_HAS_CUDA)
        available.cudaCompiled = true;
        available.cudaDevice = Render::cudaKernelsUsable(&available.cudaDeviceProblem);
#endif
        return available;
    }

    // Co stroj umi z prezenteru (GDI vzdy): D3D11 jen se zarizenim D3D11.
    inline PresenterAvailability probePresenters() noexcept
    {
        PresenterAvailability available;
        available.d3d11 = Platform::presenterD3D11Available(&available.d3d11Problem);
        return available;
    }

    // Host::run na danem backendu s platformou, ktera ma vybrany prezenter;
    // pro backendy, ktere vydavaji snimek v pameti (PresentImage::pixels).
    template <typename Backend, typename Game>
    void runWithPresenter(Game& game, const Settings& settings, PresenterKind presenter)
    {
        switch (presenter)
        {
        case PresenterKind::D3D11:
            run<Backend, Game, HostPlatformWin32D3D11>(game, settings);
            return;
        case PresenterKind::GDI:
            run<Backend, Game, HostPlatformWin32>(game, settings);
            return;
        case PresenterKind::D3D12:
            break;   // choosePresenter ho k takovemu backendu nevybere
        }
        throw std::runtime_error(std::string("vykreslovani: prezenter ") + presenterName(presenter)
                                 + " k backendu nepatri");
    }

    // Vybere backend podle request a toho, co stroj umi (chooseBackend),
    // prezenter podle settings.presenter (choosePresenter) a spusti hru
    // (Host::run s vybranym backendem a platformou).
    // Vola se z hlavniho vlakna aplikace misto Host::run; vraci se az po
    // skonceni behu, vyjimky jako Host::run.
    //  - Vyslovne pozadovany backend nebo prezenter, ktery nejde spustit:
    //    std::runtime_error s duvodem (selhani pri startu - nic jineho se
    //    misto nej nespusti).
    //  - Titulek okna ukaze "[<backend> · <prezenter>]", backend vybrany
    //    automaticky "[<backend> · auto · <prezenter>]"; log (info) duvod
    //    obou voleb.
    template <typename Game>
        requires Render::DrawListSource<Game> && GameLogic<Game>
    void runWithBackend(Game& game, Settings settings, BackendRequest request)
    {
        // kdo CUDA nechce, nepotrebuje o ni nic vedet - driver se ani nenacte
        const bool mayNeedCuda = request == BackendRequest::CUDA || request == BackendRequest::Auto;
        const BackendChoice choice = chooseBackend(request,
            mayNeedCuda ? probeBackends() : BackendAvailability{});
        if (!choice.ok)
        {
            throw std::runtime_error(choice.reason);
        }
        // GDI ani backend D3D12 nepotrebuji D3D11 - zkouska zarizeni se vynecha
        const bool mayNeedD3D11 = settings.presenter != PresenterRequest::GDI && choice.backend != BackendKind::D3D12;
        const PresenterChoice presenter = choosePresenter(settings.presenter, choice.backend,
            mayNeedD3D11 ? probePresenters() : PresenterAvailability{});
        if (!presenter.ok)
        {
            throw std::runtime_error(presenter.reason);
        }

        Core::Log::info("vykreslovani: backend %s (%s)", backendName(choice.backend), choice.reason.c_str());
        Core::Log::info("vykreslovani: prezenter %s (%s)", presenterName(presenter.kind), presenter.reason.c_str());
        settings.render.backendAutomatic = choice.automatic;

        switch (choice.backend)
        {
        case BackendKind::DIB:
            runWithPresenter<Render::GuardedBackendDIB>(game, settings, presenter.kind);
            return;
        case BackendKind::OpenGL:
            runWithPresenter<Render::GuardedBackendGL<HostPlatformWin32::GLContext>>(game, settings, presenter.kind);
            return;
        case BackendKind::D3D12:
            if (presenter.kind == PresenterKind::D3D12)
            {
                using D3D12Context = HostPlatformWin32::D3D12Context;
                using Backend = Render::GuardedBackendD3D12<D3D12Context, Render::FrameOutputD3D12::Card>;
                run<Backend, Game, HostPlatformWin32D3D12>(game, settings);
            }
            else
            {
                using Backend = Render::GuardedBackendD3D12<HostPlatformWin32::D3D12Context>;
                run<Backend, Game, HostPlatformWin32>(game, settings);
            }
            return;
        case BackendKind::CUDA:
#if defined(GLIB_HAS_CUDA)
            runWithPresenter<Render::GuardedBackendCUDA>(game, settings, presenter.kind);
            return;
#else
            break;   // chooseBackend CUDA bez prekladu nevybere
#endif
        }
        throw std::runtime_error(std::string("vykreslovani: backend ") + backendName(choice.backend)
                                 + " neni v teto binarce prelozeny");
    }

}
