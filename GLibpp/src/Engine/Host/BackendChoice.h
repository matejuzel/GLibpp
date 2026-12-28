#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace GLibpp::Host {

    // Render backendy, ktere engine zna. Ktere z nich jsou v dane binarce,
    // urcuje preklad (CUDA jen s CUDA Toolkitem); ktery pobezi, se vybere pri
    // startu (backlog Engine-15). Pod volbou je vsechno sablonove jako drive
    // (Host::run<Device, Game, OS>) - rozhoduje se jednou, na zacatku.
    enum class Backend { DIB, CUDA };

    // co si aplikace preje (konfigurace, prikazova radka)
    enum class BackendRequest { Auto, DIB, CUDA };

    // co binarka a stroj umi; zjisti hostitel (HostBackends.h)
    struct BackendAvailability {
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
    struct BackendChoice {
        bool ok = false;
        Backend backend = Backend::DIB;
        bool automatic = false;
        std::string reason;
    };

    // jmeno backendu - totez, co Device::kBackendName ("DIB", "CUDA")
    inline const char* backendName(Backend backend) noexcept
    {
        return backend == Backend::CUDA ? "CUDA" : "DIB";
    }

    // "auto", "dib", "cuda" bez ohledu na velikost pismen; jinak nic
    inline std::optional<BackendRequest> parseBackendRequest(std::string_view text)
    {
        std::string lower(text);
        for (char& c : lower) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
        if (lower == "auto") return BackendRequest::Auto;
        if (lower == "dib")  return BackendRequest::DIB;
        if (lower == "cuda") return BackendRequest::CUDA;
        return std::nullopt;
    }

    // Vyber backendu - cista funkce, testovana (test_host.cpp).
    //  - DIB: vzdy (je v kazde binarce a nepotrebuje zadny hardware).
    //  - CUDA: jen kdyz je prelozena a stroj ma CUDA zarizeni; jinak ok ==
    //    false. Vyslovna volba NIKDY nepreskoci na jiny backend: mereni
    //    "CUDA", ktere by bylo ve skutecnosti DIB, je horsi nez chyba.
    //  - Auto: nejlepsi dostupny - CUDA, kdyz jde, jinak DIB; automatic ==
    //    true a reason rika, proc. Rozhoduje se PRED vznikem zarizeni: kdyz
    //    vybrana CUDA projde zkouskou, ale jeji zarizeni pak pri vzniku
    //    selze, je to chyba pri startu - na DIB se uz nepreskakuje.
    inline BackendChoice chooseBackend(BackendRequest request, const BackendAvailability& available)
    {
        const bool cudaUsable = available.cudaCompiled && available.cudaDevice;
        const std::string cudaMissing = !available.cudaCompiled
            ? std::string("CUDA backend neni v teto binarce prelozeny (pri prekladu chybel CUDA Toolkit)")
            : std::string("na stroji neni CUDA zarizeni, na kterem by kernely teto binarky bezely")
                + (available.cudaDeviceProblem ? std::string(" (") + available.cudaDeviceProblem + ")" : std::string());

        switch (request)
        {
        case BackendRequest::DIB:
            return { true, Backend::DIB, false, "pozadovan DIB" };
        case BackendRequest::CUDA:
            if (cudaUsable) return { true, Backend::CUDA, false, "pozadovana CUDA" };
            return { false, Backend::CUDA, false, "pozadovany backend CUDA nejde spustit: " + cudaMissing };
        case BackendRequest::Auto:
        default:
            if (cudaUsable) return { true, Backend::CUDA, true, "auto: CUDA je prelozena i dostupna" };
            return { true, Backend::DIB, true, "auto: DIB, protoze " + cudaMissing };
        }
    }

}
