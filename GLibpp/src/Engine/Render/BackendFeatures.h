#pragma once

#include <string_view>

namespace GLibpp::Render
{

    // Co vykreslovani umi nad zaklad, ktery maji vsechny backendy (Engine-35).
    // Dvoji pouziti: backend tu rika, co umi (BackendDefaults::kFeatures), a hra
    // dostava, co se s nim a s nastavenim opravdu kresli (FrameInfo::features,
    // LogicStep::rendering). Co je false, hra smi pouzit dal, jen neni videt.
    struct BackendFeatures
    {
        bool shadows = false;        // DrawList::castShadows
        bool pointLights = false;    // DrawList::addPointLight
        bool pointShadows = false;   // stiny bodovych svetel
        bool normalMaps = false;     // Assets::Material::normalMap
        bool parallax = false;       // Assets::Material::parallaxDepth
        bool displacement = false;   // Assets::Material::displacement
        bool specular = false;       // Assets::Material::specular
        bool softEdges = false;      // Assets::Material::softDistance
        bool nearFade = false;       // Assets::Material::nearFadeStart
        bool distortion = false;     // Assets::Material::distortion
        bool overlay = false;        // DrawList::drawRect, drawImage, drawText
        bool multisampling = false;  // vic vzorku na pixel (RenderSettings::samples)
    };

    // Vsechno, co backendy na karte umi; parallax a displacement jen Direct3D 12.
    inline constexpr BackendFeatures kAllBackendFeatures{
        .shadows = true,
        .pointLights = true,
        .pointShadows = true,
        .normalMaps = true,
        .parallax = true,
        .displacement = true,
        .specular = true,
        .softEdges = true,
        .nearFade = true,
        .distortion = true,
        .overlay = true,
        .multisampling = true,
    };

    // Cim se prave kresli, pro logiku hry (LogicStep::rendering). Meni se jen
    // vymenou backendu nebo nastaveni vykreslovani za behu, mezi dvema kroky.
    struct RenderingInfo
    {
        std::string_view backend;    // "DIB", "OpenGL", "D3D12", "CUDA"; prazdne = nekresli se
        BackendFeatures features;
    };

}
