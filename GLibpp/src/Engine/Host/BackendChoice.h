#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace GLibpp::Host
{

    // Render backendy, ktere engine zna. Ktere z nich jsou v dane binarce,
    // urcuje preklad (CUDA jen s CUDA Toolkitem); ktery pobezi, se vybere pri
    // startu (backlog Engine-15) a s konzoli jde vymenit za behu (Engine-33). Pod
    // volbou je vsechno sablonove (BackendSession) - za snimek se nerozhoduje nic.
    enum class BackendKind { DIB, CUDA, OpenGL, D3D12 };

    // co si aplikace preje (konfigurace, prikazova radka)
    enum class BackendRequest { Auto, DIB, CUDA, OpenGL, D3D12 };

    // co binarka a stroj umi; zjisti hostitel (HostBackends.h)
    struct BackendAvailability
    {
        bool cudaCompiled = false;   // CUDA backend je v teto binarce prelozeny
        // na stroji je CUDA zarizeni, na kterem kernely teto binarky pobezi
        // (zkouska jednim kernelem, ne jen pocet zarizeni - viz cudaKernelsUsable)
        bool cudaDevice = false;
        // proc cudaDevice == false (staticky text, napr. jmeno chyby CUDA); muze byt nullptr
        const char* cudaDeviceProblem = nullptr;
    };

    // Vysledek volby. ok == false: vyslovne pozadovany backend nejde spustit
    // a nic jineho se misto nej nespusti - reason rika proc (do chyby pri
    // startu). ok == true: backend, ktery pobezi; automatic = vybral ho Auto
    // (ukazuje se v titulku okna); reason = proc zrovna tenhle (do logu).
    struct BackendChoice
    {
        bool ok = false;
        BackendKind backend = BackendKind::DIB;
        bool automatic = false;
        std::string reason;
    };

    // jmeno backendu - totez, co Backend::kBackendName ("DIB", "CUDA", "OpenGL", "D3D12")
    inline const char* backendName(BackendKind kind) noexcept
    {
        switch (kind)
        {
        case BackendKind::CUDA:   return "CUDA";
        case BackendKind::OpenGL: return "OpenGL";
        case BackendKind::D3D12:  return "D3D12";
        default:              return "DIB";
        }
    }

    // "auto", "dib", "cuda", "opengl", "d3d12" bez ohledu na velikost pismen; jinak nic
    inline std::optional<BackendRequest> parseBackendRequest(std::string_view text)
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
            return BackendRequest::Auto;
        }
        if (lower == "dib")
        {
            return BackendRequest::DIB;
        }
        if (lower == "cuda")
        {
            return BackendRequest::CUDA;
        }
        if (lower == "opengl")
        {
            return BackendRequest::OpenGL;
        }
        if (lower == "d3d12")
        {
            return BackendRequest::D3D12;
        }
        return std::nullopt;
    }

    // vysledky, ktere chooseBackend vraci
    namespace detail
    {

        inline BackendChoice requestedBackend(BackendKind backend, std::string reason)
        {
            return BackendChoice{
                .ok = true,
                .backend = backend,
                .automatic = false,
                .reason = std::move(reason),
            };
        }

        inline BackendChoice automaticBackend(BackendKind backend, std::string reason)
        {
            return BackendChoice{
                .ok = true,
                .backend = backend,
                .automatic = true,
                .reason = std::move(reason),
            };
        }

        inline BackendChoice refusedBackend(BackendKind backend, std::string reason)
        {
            return BackendChoice{
                .ok = false,
                .backend = backend,
                .automatic = false,
                .reason = std::move(reason),
            };
        }

        // proc CUDA nejde spustit
        inline std::string cudaMissingReason(const BackendAvailability& available)
        {
            if (!available.cudaCompiled)
            {
                return "CUDA backend neni v teto binarce prelozeny (pri prekladu chybel CUDA Toolkit)";
            }
            std::string reason = "na stroji neni CUDA zarizeni, na kterem by kernely teto binarky bezely";
            if (available.cudaDeviceProblem)
            {
                reason += std::string(" (") + available.cudaDeviceProblem + ")";
            }
            return reason;
        }

    }

    // Vyber backendu - cista funkce, testovana (test_host.cpp).
    //  - DIB: vzdy (je v kazde binarce a nepotrebuje zadny hardware).
    //  - CUDA: jen kdyz je prelozena a stroj ma CUDA zarizeni; jinak ok ==
    //    false. Vyslovna volba NIKDY nepreskoci na jiny backend: mereni
    //    "CUDA", ktere by bylo ve skutecnosti DIB, je horsi nez chyba.
    //  - OpenGL a Direct3D 12: vzdy, kdyz jsou vyslovne pozadovane; jestli je
    //    stroj umi, se pozna az pri vzniku backendu (chyba pri startu). Auto je
    //    nevybira, dokud nejsou hotove (Funkce-4, Funkce-5).
    //  - Auto: nejlepsi dostupny - CUDA, kdyz jde, jinak DIB; automatic ==
    //    true a reason rika, proc. Rozhoduje se PRED vznikem backendu: kdyz
    //    vybrana CUDA projde zkouskou, ale backend CUDA pak pri vzniku
    //    selze, je to chyba pri startu - na DIB se uz nepreskakuje.
    inline BackendChoice chooseBackend(BackendRequest request, const BackendAvailability& available)
    {
        const bool cudaUsable = available.cudaCompiled && available.cudaDevice;
        switch (request)
        {
        case BackendRequest::DIB:
            return detail::requestedBackend(BackendKind::DIB, "pozadovan DIB");
        case BackendRequest::CUDA:
            if (cudaUsable)
            {
                return detail::requestedBackend(BackendKind::CUDA, "pozadovana CUDA");
            }
            return detail::refusedBackend(BackendKind::CUDA,
                "pozadovany backend CUDA nejde spustit: " + detail::cudaMissingReason(available));
        case BackendRequest::OpenGL:
            return detail::requestedBackend(BackendKind::OpenGL, "pozadovano OpenGL");
        case BackendRequest::D3D12:
            return detail::requestedBackend(BackendKind::D3D12, "pozadovano Direct3D 12");
        case BackendRequest::Auto:
        default:
            if (cudaUsable)
            {
                return detail::automaticBackend(BackendKind::CUDA, "auto: CUDA je prelozena i dostupna");
            }
            return detail::automaticBackend(BackendKind::DIB,
                "auto: DIB, protoze " + detail::cudaMissingReason(available));
        }
    }

}
