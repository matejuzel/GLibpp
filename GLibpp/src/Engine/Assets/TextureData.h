#pragma once

#include <cstdint>
#include <vector>

namespace GLibpp::Assets
{

    // Kanonicka pixelova data textury: ARGB 0xAARRGGBB, radky shora dolu -
    // stejny layout jako framebuffer DIB backendu, takze residency upload je
    // proste kopie. Plni je platformovy image loader (Platform::ImageLoaderWin32),
    // vlastni je ResourceManager; backend residency (ShaderResource target,
    // budouci GL textura) je vec konkretniho Backend, klicovana handlem.
    struct TextureData
    {
        uint32_t width = 0;
        uint32_t height = 0;
        std::vector<uint32_t> pixels; // width * height texelu

        // Obsah se meni za behu (capture textury, render-to-texture): kanonicka
        // data jsou pak jen zakladatel residency a zustavaji zamerne stale.
        // Backend pro takovou texturu NESTAVI filtracni urovne (RIP-map) -
        // po prvnim framu by lhaly a prestavba kazdy frame je drahá.
        bool dynamic = false;

        // Lze z dat stavet texturu? Oba rozmery nenulove a pixels ma presne
        // width * height texelu. ResourceManager::textureRegister neplatna
        // data odmitne jako chybu programatora. O obsahu pixelu nic nerika.
        bool isValid() const noexcept
        {
            return width > 0 && height > 0
                && pixels.size() == size_t(width) * height;
        }
    };

}
