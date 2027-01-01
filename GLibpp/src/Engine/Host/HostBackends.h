#pragma once

// Spusteni hry na backendu a s prezenterem vybranymi pri startu (backlog
// Engine-15, Present-2).
// Tady - a jen tady - engine vyjmenovava sve backendy: kazdy, ktery je
// v binarce prelozeny, ma s kazdym prezenterem, se kterym jde, vlastni BackendSession, a
// SwitchableBackends vybere, kterou spustit - pri startu a pri vymene za behu
// (Engine-33). Kresleni pod tim zustava sablonove (zadne rozhodovani za snimek).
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

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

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

    // Backend a prezenter vybrane pri startu a za behu (prikaz konzole set backend).
    // Pravidla volby jsou v obou pripadech stejna: chooseBackend, choosePresenter
    // a settings.presenter.
    template <typename Game>
    class SwitchableBackends final : public RenderBackends<Game, HostPlatformWin32>
    {
        using Surroundings = RenderSurroundings<Game, HostPlatformWin32>;

        struct Pick
        {
            BackendKind backend = BackendKind::DIB;
            PresenterKind presenter = PresenterKind::GDI;
            bool automatic = false;

            bool sameRendering(const Pick& other) const noexcept
            {
                return backend == other.backend && presenter == other.presenter;
            }
        };

        PresenterRequest presenterRequest;
        Pick picked;
        Pick running;         // co naposledy spustil start
        Pick before;          // a co bezelo pred tim
        bool started = false;
        bool windowTakenByDirect3D = false;

        // Pravidla startu; reason = proc to nejde, jinak prazdny.
        Pick pick(BackendRequest request, std::string& reason) const
        {
            // kdo CUDA nechce, nepotrebuje o ni nic vedet - driver se ani nenacte
            const bool mayNeedCuda = request == BackendRequest::CUDA || request == BackendRequest::Auto;
            const BackendChoice choice = chooseBackend(request,
                mayNeedCuda ? probeBackends() : BackendAvailability{});
            if (!choice.ok)
            {
                reason = choice.reason;
                return {};
            }
            // GDI ani backend D3D12 nepotrebuji D3D11 - zkouska zarizeni se vynecha
            const bool mayNeedD3D11 = presenterRequest != PresenterRequest::GDI && choice.backend != BackendKind::D3D12;
            const PresenterChoice presenter = choosePresenter(presenterRequest, choice.backend,
                mayNeedD3D11 ? probePresenters() : PresenterAvailability{});
            if (!presenter.ok)
            {
                reason = presenter.reason;
                return {};
            }
            Core::Log::info("vykreslovani: backend %s (%s)", backendName(choice.backend), choice.reason.c_str());
            Core::Log::info("vykreslovani: prezenter %s (%s)", presenterName(presenter.kind), presenter.reason.c_str());
            return Pick{
                .backend = choice.backend,
                .presenter = presenter.kind,
                .automatic = choice.automatic,
            };
        }

        template <typename Backend, typename Presenter>
        std::unique_ptr<RenderSession> startWith(const Surroundings& surroundings) const
        {
            HostPlatformWin32& platform = surroundings.platform;
            return std::make_unique<BackendSession<Backend, Presenter, Game, HostPlatformWin32>>(
                surroundings, picked.automatic, [&platform]() { return platform.presenter<Presenter>(); });
        }

        // Pro backendy, ktere vydavaji snimek v pameti (PresentImage::pixels).
        template <typename Backend>
        std::unique_ptr<RenderSession> startWithPresenter(const Surroundings& surroundings) const
        {
            switch (picked.presenter)
            {
            case PresenterKind::D3D11:
                return startWith<Backend, Platform::PresenterD3D11>(surroundings);
            case PresenterKind::GDI:
                return startWith<Backend, Platform::PresenterGDI>(surroundings);
            case PresenterKind::D3D12:
                break;   // choosePresenter ho k takovemu backendu nevybere
            }
            throw std::runtime_error(std::string("vykreslovani: prezenter ") + presenterName(picked.presenter)
                                     + " k backendu nepatri");
        }

        std::unique_ptr<RenderSession> startPicked(const Surroundings& surroundings) const
        {
            using D3D12Context = HostPlatformWin32::D3D12Context;
            switch (picked.backend)
            {
            case BackendKind::DIB:
                return startWithPresenter<Render::GuardedBackendDIB>(surroundings);
            case BackendKind::OpenGL:
                return startWithPresenter<Render::GuardedBackendGL<HostPlatformWin32::GLContext>>(surroundings);
            case BackendKind::D3D12:
                if (surroundings.settings.gpuDiagnostics && !Render::recordDeviceLossD3D12())
                {
                    Core::Log::warning("vykreslovani: tyto Windows neumi zaznamenat, co karta delala pred zaseknutim");
                }
                if (picked.presenter == PresenterKind::D3D12)
                {
                    using Backend = Render::GuardedBackendD3D12<D3D12Context, Render::FrameOutputD3D12::Card>;
                    return startWith<Backend, Platform::PresenterD3D12>(surroundings);
                }
                return startWith<Render::GuardedBackendD3D12<D3D12Context>, Platform::PresenterGDI>(surroundings);
            case BackendKind::CUDA:
#if defined(GLIB_HAS_CUDA)
                return startWithPresenter<Render::GuardedBackendCUDA>(surroundings);
#else
                break;   // chooseBackend CUDA bez prekladu nevybere
#endif
            }
            throw std::runtime_error(std::string("vykreslovani: backend ") + backendName(picked.backend)
                                     + " neni v teto binarce prelozeny");
        }

    public:

        // Co nejde spustit, vyhodi (std::runtime_error s duvodem).
        SwitchableBackends(BackendRequest request, PresenterRequest presenterRequest)
            : presenterRequest(presenterRequest)
        {
            std::string reason;
            picked = pick(request, reason);
            if (!reason.empty())
            {
                throw std::runtime_error(reason);
            }
        }

        std::unique_ptr<RenderSession> start(const Surroundings& surroundings) override
        {
            before = started ? running : picked;
            running = picked;
            started = true;
            return startPicked(surroundings);
        }

        std::vector<std::string> names() const override
        {
            std::vector<std::string> names{ "auto", "dib", "opengl", "d3d12" };
#if defined(GLIB_HAS_CUDA)
            names.push_back("cuda");
#endif
            return names;
        }

        std::string currentName() const override
        {
            switch (picked.backend)
            {
            case BackendKind::DIB:
                return "dib";
            case BackendKind::OpenGL:
                return "opengl";
            case BackendKind::D3D12:
                return "d3d12";
            case BackendKind::CUDA:
                return "cuda";
            }
            return {};
        }

        std::string current() const override
        {
            return std::string(backendName(running.backend)) + ", obraz ukazuje " + presenterName(running.presenter);
        }

        std::string choose(const std::string& name) override
        {
            const std::optional<BackendRequest> request = parseBackendRequest(name);
            if (!request)
            {
                return "neznámý backend " + name;
            }
            std::string reason;
            const Pick wanted = pick(*request, reason);
            if (!reason.empty())
            {
                return reason;
            }
            if (started && wanted.sameRendering(running))
            {
                picked = running;
                return {};
            }
            windowTakenByDirect3D = windowTakenByDirect3D || (started && running.presenter != PresenterKind::GDI);
            if (windowTakenByDirect3D && wanted.presenter == PresenterKind::GDI)
            {
                // Windows do okna, ktere jednou ukazovalo snimky preklapenim, uz GDI nepusti
                return "okno převzalo Direct3D a obraz přes GDI už neukáže; spusť program s --present gdi";
            }
            picked = wanted;
            return {};
        }

        bool changeRequested() const noexcept override
        {
            return started && !picked.sameRendering(running);
        }

        void takeBack() noexcept override
        {
            picked = before;
        }
    };

    // Vybere backend podle settings.backend a toho, co stroj umi (chooseBackend),
    // prezenter podle settings.presenter (choosePresenter) a spusti hru
    // (runHost). S konzoli jde backend za behu vymenit prikazem set backend.
    // Vola se z hlavniho vlakna aplikace misto Host::run; vraci se az po
    // skonceni behu, vyjimky jako Host::run.
    //  - Vyslovne pozadovany backend nebo prezenter, ktery nejde spustit:
    //    std::runtime_error s duvodem (selhani pri startu - nic jineho se
    //    misto nej nespusti). Za behu se jen odmitne a kresli dosavadni.
    //  - Titulek okna ukaze "[<backend> · <prezenter>]", backend vybrany
    //    automaticky "[<backend> · auto · <prezenter>]"; log (info) duvod
    //    obou voleb.
    template <typename Game>
        requires Render::DrawListSource<Game> && GameLogic<Game>
    void runWithBackend(Game& game, const Settings& settings)
    {
        SwitchableBackends<Game> backends(settings.backend, settings.presenter);
        runHost<Game, HostPlatformWin32>(game, settings, backends);
    }

}
