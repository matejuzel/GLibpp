#pragma once

#include "BackendChoice.h"
#include "PresenterChoice.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace GLibpp::Host
{

    // Prepinace prikazove radky, ktere patri hostiteli a ktere proto kazdy
    // klient cte stejne: --backend auto|dib|cuda|opengl|d3d12 (Host::runWithBackend) a
    // --present auto|gdi|d3d11|d3d12 (Settings::presenter). Klient je ve sve smycce
    // pres argumenty zkusi jako prvni a zbytek zpracuje sam.
    inline constexpr std::string_view kHostOptionsHelp =
        "--backend auto|dib|cuda|opengl|d3d12, --present auto|gdi|d3d11|d3d12";

    // name = jmeno prepinace, value = hodnota za nim. true = prepinac patri
    // hostiteli a jeho hodnota je zapsana do backend / presenter; false =
    // nepatri (nic se nezmenilo). Neplatna hodnota: std::runtime_error se
    // jmenem prepinace a povolenymi hodnotami (chyba pri startu).
    inline bool applyHostOption(std::string_view name, std::string_view value,
                                BackendRequest& backend, PresenterRequest& presenter)
    {
        if (name == "--backend")
        {
            const auto parsed = parseBackendRequest(value);
            if (!parsed)
            {
                throw std::runtime_error("--backend: '" + std::string(value)
                    + "' neni auto, dib, cuda, opengl ani d3d12");
            }
            backend = *parsed;
            return true;
        }
        if (name == "--present")
        {
            const auto parsed = parsePresenterRequest(value);
            if (!parsed)
            {
                throw std::runtime_error("--present: '" + std::string(value) + "' neni auto, gdi, d3d11 ani d3d12");
            }
            presenter = *parsed;
            return true;
        }
        return false;
    }

}
