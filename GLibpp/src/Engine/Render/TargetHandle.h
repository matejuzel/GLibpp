#pragma once

#include "Handle.h"

namespace GLibpp::Render {

    // Znacka handlu render targetu. Jen deklarace - handle nenese typ targetu
    // zadneho backendu, takze DrawCommand, DrawList, DeviceContext a
    // FrameInfo nemusi znat zarizeni (backlog Engine-1).
    struct RenderTargetTag;

    // Odkaz na render target (barevny, hloubkovy nebo obraz textury)
    // v zarizeni. Vydava ho zarizeni (targetCreate, textureTargetGet) a plati
    // jen v zarizeni, ktere ho vydalo. Zmena velikosti targetu handle nemeni.
    using TargetHandle = Core::Handle<RenderTargetTag>;

    // zadny target (vychozi hodnota handlu)
    inline constexpr TargetHandle TARGET_INVALID{};

}
