#pragma once

namespace GLibpp::Render {

    // Ambientni podlaha osvetleni (ShaderLambert, ShaderTexturedLit): plocha
    // odvracena od svetla ma tuto cast plne barvy. Hra ji muze zmenit druhym
    // parametrem DrawList::setLight (napr. podle denni doby).
    inline constexpr float kDefaultAmbient = 0.2f;

}
