#pragma once

// Spusteni hry na backendu vybranem pri startu (backlog Engine-15).
// Tady - a jen tady - engine vyjmenovava sve backendy: kazdy, ktery je
// v binarce prelozeny, ma vlastni instanci Host::run<Backend, Game, HostPlatformWin32>, a
// runWithBackend jednou na zacatku vybere, kterou zavolat. Vsechno pod tim
// zustava sablonove (zadna vtable, zadne rozhodovani za snimek).
// Novy backend = jeden #include, jedna vetev ve switchi nize a radek v
// probeBackends, kdyz se jeho dostupnost ma zjistit pred volbou (OpenGL a
// D3D12 ne: auto je nevybira a vyslovnou volbu overi az vznik backendu).

#include "BackendChoice.h"
#include "Host.h"
#include "HostPlatformWin32.h"
#include "Log.h"
#include "GuardedBackendD3D12.h"
#include "GuardedBackendDIB.h"
#include "GuardedBackendGL.h"

#if defined(GLIB_HAS_CUDA)
#include "GuardedBackendCUDA.h"
#include "RasterizerCUDA.h"   // cudaKernelsUsable
#endif

#include <stdexcept>
#include <string>

namespace GLibpp::Host {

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

    // Vybere backend podle request a toho, co stroj umi (chooseBackend), a
    // spusti na nem hru: Host::run<vybrany Backend, Game, HostPlatformWin32>(game, settings).
    // Vola se z hlavniho vlakna aplikace misto Host::run; vraci se az po
    // skonceni behu, vyjimky jako Host::run.
    //  - Vyslovne pozadovany backend, ktery nejde spustit: std::runtime_error
    //    s duvodem (selhani pri startu - nic jineho se misto nej nespusti).
    //  - Auto: titulek okna ukaze "[<backend> · auto]" a log (info) duvod
    //    volby; i vyslovna volba se zapise do logu.
    template <typename Game>
        requires Render::DrawListSource<Game> && GameLogic<Game>
    void runWithBackend(Game& game, Settings settings, BackendRequest request)
    {
        // kdo CUDA nechce, nepotrebuje o ni nic vedet - driver se ani nenacte
        const BackendChoice choice = chooseBackend(request,
            request == BackendRequest::CUDA || request == BackendRequest::Auto ? probeBackends() : BackendAvailability{});
        if (!choice.ok) throw std::runtime_error(choice.reason);

        Core::Log::info("vykreslovani: backend %s (%s)", backendName(choice.backend), choice.reason.c_str());
        settings.render.backendAutomatic = choice.automatic;

        switch (choice.backend)
        {
        case BackendKind::DIB:
            run<Render::GuardedBackendDIB, Game, HostPlatformWin32>(game, settings);
            return;
        case BackendKind::OpenGL:
            run<Render::GuardedBackendGL<HostPlatformWin32::GLContext>, Game, HostPlatformWin32>(game, settings);
            return;
        case BackendKind::D3D12:
            run<Render::GuardedBackendD3D12<HostPlatformWin32::D3D12Context>, Game, HostPlatformWin32>(game, settings);
            return;
        case BackendKind::CUDA:
#if defined(GLIB_HAS_CUDA)
            run<Render::GuardedBackendCUDA, Game, HostPlatformWin32>(game, settings);
            return;
#else
            break;   // chooseBackend CUDA bez prekladu nevybere
#endif
        }
        throw std::runtime_error(std::string("vykreslovani: backend ") + backendName(choice.backend)
                                 + " neni v teto binarce prelozeny");
    }

}
