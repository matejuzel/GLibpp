#pragma once

#include "Handle.h"

namespace GLibpp::Render
{

    // Znacka handlu render targetu. Jen deklarace - handle nenese typ targetu
    // zadneho backendu, takze DrawCommand, DrawList, DrawingState a
    // FrameInfo nemusi znat backend (backlog Engine-1).
    struct RenderTargetTag;

    // Odkaz na render target (barevny, hloubkovy nebo obraz textury)
    // v backendu. Vydava ho backend (targetCreate, textureTargetGet) a plati
    // jen v backendu, ktery ho vydal. Zmena velikosti targetu handle nemeni.
    using TargetHandle = Core::Handle<RenderTargetTag>;

    // zadny target (vychozi hodnota handlu)
    inline constexpr TargetHandle TARGET_INVALID{};

}
