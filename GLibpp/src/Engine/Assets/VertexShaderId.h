#pragma once

#include <cstdint>

namespace GLibpp::Assets {

    // Identita vertex shaderu - co se s vrcholem stane cestou na obrazovku.
    // Protejsek FragmentShaderId (tam je i duvod, proc vycet a ne handle);
    // kod shaderu maji backendy spolecny (Backend/Common/Shaders).
    enum class VertexShaderId : uint8_t {
        Transform,       // jen matice model, view a projekce (vychozi)
        EarthCurvature,  // navic pokles se vzdalenosti: zakriveni Zeme (DrawList::setEarthCurvature)
        Count            // pocet - neni to shader
    };

}
