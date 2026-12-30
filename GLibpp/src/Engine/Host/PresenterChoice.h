#pragma once

#include "BackendChoice.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace GLibpp::Host
{

    // Prezentery, ktere hostitel zna (backlog Present-2): cim se hotovy obraz
    // dostane do okna. GDI je v kazde binarce a jde vzdy; D3D11 potrebuje
    // hardwarovy adapter s Direct3D 11 a umi to, co GDI ne - swap chain
    // v rezimu flip, tedy promennou obnovovaci frekvenci (G-Sync / FreeSync).
    // D3D12 umi totez, ale jen s backendem Direct3D 12: snimek mu zustane na
    // karte. Ten zase nepotrebuje D3D11.
    // Vybira se jednou pri startu, stejne jako backend (BackendChoice.h); pod
    // volbou je vsechno sablonove (prezenter je soucast platformy, HostPlatform::Presenter).
    enum class PresenterKind { GDI, D3D11, D3D12 };

    // co si aplikace preje (konfigurace, prikazova radka)
    enum class PresenterRequest { Auto, GDI, D3D11, D3D12 };

    // co stroj umi; zjisti hostitel (HostBackends.h)
    struct PresenterAvailability
    {
        bool d3d11 = false;   // jde vytvorit zarizeni D3D11 pro prezenter
        // proc d3d11 == false (staticky text); muze byt nullptr
        const char* d3d11Problem = nullptr;
    };

    // Vysledek volby, stejny tvar jako BackendChoice. ok == false: vyslovne
    // pozadovany prezenter nejde spustit a jiny se misto nej nespusti -
    // reason rika proc (do chyby pri startu). ok == true: prezenter, ktery
    // pobezi; automatic = vybral ho Auto; reason = proc zrovna tenhle (do logu).
    struct PresenterChoice
    {
        bool ok = false;
        PresenterKind kind = PresenterKind::GDI;
        bool automatic = false;
        std::string reason;
    };

    // jmeno prezenteru - totez, co Presenter::kName ("GDI", "D3D11", "D3D12")
    inline const char* presenterName(PresenterKind kind) noexcept
    {
        switch (kind)
        {
        case PresenterKind::D3D11: return "D3D11";
        case PresenterKind::D3D12: return "D3D12";
        case PresenterKind::GDI:
        default:                   return "GDI";
        }
    }

    // "auto", "gdi", "d3d11", "d3d12" bez ohledu na velikost pismen; jinak nic
    inline std::optional<PresenterRequest> parsePresenterRequest(std::string_view text)
    {
        std::string lower(text);
        for (char& c : lower)
        {
            if (c >= 'A' && c <= 'Z')
            {
                c = char(c - 'A' + 'a');
            }
        }
        if (lower == "auto")
        {
            return PresenterRequest::Auto;
        }
        if (lower == "gdi")
        {
            return PresenterRequest::GDI;
        }
        if (lower == "d3d11")
        {
            return PresenterRequest::D3D11;
        }
        if (lower == "d3d12")
        {
            return PresenterRequest::D3D12;
        }
        return std::nullopt;
    }

    // vysledky, ktere choosePresenter vraci
    namespace detail
    {

        inline PresenterChoice requestedPresenter(PresenterKind kind, std::string reason)
        {
            return PresenterChoice{
                .ok = true,
                .kind = kind,
                .automatic = false,
                .reason = std::move(reason),
            };
        }

        inline PresenterChoice automaticPresenter(PresenterKind kind, std::string reason)
        {
            return PresenterChoice{
                .ok = true,
                .kind = kind,
                .automatic = true,
                .reason = std::move(reason),
            };
        }

        inline PresenterChoice refusedPresenter(PresenterKind kind, std::string reason)
        {
            return PresenterChoice{
                .ok = false,
                .kind = kind,
                .automatic = false,
                .reason = std::move(reason),
            };
        }

        // proc prezenter D3D11 nejde spustit
        inline std::string d3d11MissingReason(const PresenterAvailability& available)
        {
            std::string reason = "D3D11 na tomto stroji nejde";
            if (available.d3d11Problem)
            {
                reason += std::string(" (") + available.d3d11Problem + ")";
            }
            return reason;
        }

    }

    // Vyber prezenteru pro uz vybrany backend - cista funkce, testovana (test_host.cpp).
    //  - GDI: vzdy.
    //  - D3D11: jen kdyz ho stroj umi; jinak ok == false. Vyslovna volba
    //    NIKDY neprejde na GDI - mereni "D3D11", ktere by bylo ve
    //    skutecnosti GDI, je horsi nez chyba.
    //  - D3D12: prave s backendem D3D12, a ten zase nejde s D3D11; jinak
    //    ok == false. Kartu overuje az vznik backendu.
    //  - Auto: s backendem D3D12 prezenter D3D12; jinak D3D11, kdyz jde
    //    (swap chain v rezimu flip, promenna obnovovaci frekvence), jinak
    //    GDI; automatic == true a reason rika proc. Rozhoduje se PRED
    //    vznikem prezenteru: kdyz zkouska projde, ale prezenter pak pri
    //    vzniku selze, je to chyba pri startu.
    inline PresenterChoice choosePresenter(PresenterRequest request, BackendKind backend,
        const PresenterAvailability& available)
    {
        if (backend == BackendKind::D3D12 && request == PresenterRequest::Auto)
        {
            return detail::automaticPresenter(PresenterKind::D3D12, "auto: backend D3D12 ukazuje snimky primo z karty");
        }
        if (backend == BackendKind::D3D12 && request == PresenterRequest::D3D11)
        {
            return detail::refusedPresenter(PresenterKind::D3D11,
                "prezenter D3D11 s backendem D3D12 nejde, patri k nemu prezenter D3D12 (nebo GDI)");
        }
        if (backend != BackendKind::D3D12 && request == PresenterRequest::D3D12)
        {
            return detail::refusedPresenter(PresenterKind::D3D12,
                "prezenter D3D12 jde jen s backendem D3D12");
        }

        switch (request)
        {
        case PresenterRequest::D3D12:
            return detail::requestedPresenter(PresenterKind::D3D12, "pozadovano D3D12");
        case PresenterRequest::GDI:
            return detail::requestedPresenter(PresenterKind::GDI, "pozadovano GDI");
        case PresenterRequest::D3D11:
            if (available.d3d11)
            {
                return detail::requestedPresenter(PresenterKind::D3D11, "pozadovano D3D11");
            }
            return detail::refusedPresenter(PresenterKind::D3D11,
                "pozadovany prezenter D3D11 nejde spustit: " + detail::d3d11MissingReason(available));
        case PresenterRequest::Auto:
        default:
            if (available.d3d11)
            {
                return detail::automaticPresenter(PresenterKind::D3D11, "auto: D3D11 je dostupne");
            }
            return detail::automaticPresenter(PresenterKind::GDI,
                "auto: GDI, protoze " + detail::d3d11MissingReason(available));
        }
    }

}
